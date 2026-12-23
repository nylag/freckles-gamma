// Minimal minidump analyzer: exception address, module resolution, symbolization
// via DbgHelp PDBs, and a heuristic stack scan of the faulting thread.
//
// usage: dumpinfo <dump.dmp> [symbolPath...]

#include <windows.h>
#include <dbghelp.h>

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

void* g_dump = nullptr;

const void* rvaToPtr(ULONG32 rva) {
    return static_cast<const BYTE*>(g_dump) + rva;
}

struct Module {
    ULONG64 base = 0;
    ULONG64 size = 0;
    std::wstring name;
    std::wstring shortName;
};

struct MemRange {
    ULONG64 start = 0;
    ULONG64 size = 0;
    ULONG64 fileOffset = 0;
};

std::vector<Module> g_modules;
std::vector<MemRange> g_ranges;
HANDLE g_proc = GetCurrentProcess();

const Module* moduleAt(ULONG64 addr) {
    for (const auto& m : g_modules) {
        if (addr >= m.base && addr < m.base + m.size) return &m;
    }
    return nullptr;
}

bool readMem(ULONG64 addr, void* dst, size_t len) {
    auto it = std::upper_bound(g_ranges.begin(), g_ranges.end(), addr,
                              [](ULONG64 a, const MemRange& r) { return a < r.start; });
    if (it == g_ranges.begin()) return false;
    --it;
    if (addr >= it->start + it->size) return false;
    const ULONG64 off = addr - it->start;
    const size_t avail = static_cast<size_t>(it->size - off);
    if (avail < len) len = avail;
    if (!len) return false;
    std::memcpy(dst, static_cast<const BYTE*>(g_dump) + it->fileOffset + off, len);
    return true;
}

std::wstring resolve(ULONG64 addr) {
    std::wstring out;
    wchar_t buffer[sizeof(SYMBOL_INFOW) + 256 * sizeof(wchar_t)] = {};
    auto* si = reinterpret_cast<SYMBOL_INFOW*>(buffer);
    si->SizeOfStruct = sizeof(SYMBOL_INFOW);
    si->MaxNameLen = 256;
    DWORD64 disp = 0;
    if (SymFromAddrW(g_proc, addr, &disp, si)) {
        out = si->Name;
        wchar_t d[48];
        swprintf(d, 48, L"+0x%llx", static_cast<unsigned long long>(disp));
        out += d;
    }
    IMAGEHLP_LINEW64 line{};
    line.SizeOfStruct = sizeof(line);
    DWORD lineDisp = 0;
    if (SymGetLineFromAddrW64(g_proc, addr, &lineDisp, &line)) {
        wchar_t d[512];
        swprintf(d, 512, L"  (%s:%lu)", line.FileName, line.LineNumber);
        out += d;
    }
    return out;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    setlocale(LC_ALL, ".UTF8");
    if (argc < 2) {
        std::printf("usage: dumpinfo <dump.dmp> [symbolPath...]\n");
        return 1;
    }
    HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        std::printf("cannot open dump\n");
        return 1;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    g_dump = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    if (!g_dump) {
        std::printf("cannot map dump\n");
        return 1;
    }

    auto* header = static_cast<PMINIDUMP_HEADER>(g_dump);
    if (header->Signature != MINIDUMP_SIGNATURE) {
        std::printf("not a minidump\n");
        return 1;
    }

    PMINIDUMP_MODULE_LIST moduleList = nullptr;
    PMINIDUMP_EXCEPTION_STREAM exception = nullptr;
    PMINIDUMP_MEMORY64_LIST memoryList = nullptr;
    PMINIDUMP_MEMORY_LIST memoryList32 = nullptr;

    PMINIDUMP_DIRECTORY dir;
    void* stream = nullptr;
    ULONG streamSize = 0;
    if (MiniDumpReadDumpStream(g_dump, ModuleListStream, &dir, &stream, &streamSize)) {
        moduleList = static_cast<PMINIDUMP_MODULE_LIST>(stream);
    }
    if (MiniDumpReadDumpStream(g_dump, ExceptionStream, &dir, &stream, &streamSize)) {
        exception = static_cast<PMINIDUMP_EXCEPTION_STREAM>(stream);
    }
    if (MiniDumpReadDumpStream(g_dump, Memory64ListStream, &dir, &stream, &streamSize)) {
        memoryList = static_cast<PMINIDUMP_MEMORY64_LIST>(stream);
    }
    if (MiniDumpReadDumpStream(g_dump, MemoryListStream, &dir, &stream, &streamSize)) {
        memoryList32 = static_cast<PMINIDUMP_MEMORY_LIST>(stream);
    }

    if (moduleList) {
        for (ULONG i = 0; i < moduleList->NumberOfModules; ++i) {
            const auto& m = moduleList->Modules[i];
            auto* str = static_cast<const MINIDUMP_STRING*>(rvaToPtr(m.ModuleNameRva));
            Module mod;
            mod.base = m.BaseOfImage;
            mod.size = m.SizeOfImage;
            mod.name.assign(str->Buffer, str->Length / sizeof(WCHAR));
            const size_t slash = mod.name.find_last_of(L"\\/");
            mod.shortName = slash == std::wstring::npos ? mod.name : mod.name.substr(slash + 1);
            g_modules.push_back(mod);
        }
    }
    if (memoryList) {
        ULONG64 fileOffset = memoryList->BaseRva;
        for (ULONG64 i = 0; i < memoryList->NumberOfMemoryRanges; ++i) {
            const auto& r = memoryList->MemoryRanges[i];
            g_ranges.push_back({r.StartOfMemoryRange, r.DataSize, fileOffset});
            fileOffset += r.DataSize;
        }
    }
    if (memoryList32) {
        for (ULONG i = 0; i < memoryList32->NumberOfMemoryRanges; ++i) {
            const auto& r = memoryList32->MemoryRanges[i];
            g_ranges.push_back({r.StartOfMemoryRange, r.Memory.DataSize, r.Memory.Rva});
        }
    }
    std::sort(g_ranges.begin(), g_ranges.end(),
              [](const MemRange& a, const MemRange& b) { return a.start < b.start; });

    ULONG64 fault = 0;
    if (exception) {
        const auto& rec = exception->ExceptionRecord;
        fault = static_cast<ULONG64>(rec.ExceptionAddress);
        std::printf("exception code 0x%08lx  address 0x%016llx  thread %lu\n",
                    rec.ExceptionCode, static_cast<unsigned long long>(fault),
                    exception->ThreadId);
        std::printf("exception flags 0x%08lx  parameters %lu:",
                    rec.ExceptionFlags, rec.NumberParameters);
        for (DWORD i = 0; i < rec.NumberParameters && i < EXCEPTION_MAXIMUM_PARAMETERS; ++i) {
            std::printf(" 0x%llx", static_cast<unsigned long long>(rec.ExceptionInformation[i]));
        }
        std::printf("\n");
    }

    std::vector<std::wstring> symbolPaths;
    for (int i = 2; i < argc; ++i) symbolPaths.emplace_back(argv[i]);
    std::wstring symbolPath;
    for (const auto& p : symbolPaths) {
        if (!symbolPath.empty()) symbolPath += L";";
        symbolPath += p;
    }

    DWORD options = SymGetOptions();
    SymSetOptions(options | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitializeW(g_proc, symbolPath.empty() ? nullptr : symbolPath.c_str(), FALSE);
    for (const auto& m : g_modules) {
        SymLoadModuleExW(g_proc, nullptr, m.name.c_str(), nullptr, m.base,
                         static_cast<DWORD>(m.size), nullptr, 0);
    }

    if (exception) {
        const Module* m = moduleAt(fault);
        if (m) {
            std::printf("fault module: %ls + 0x%llx\n", m->shortName.c_str(),
                        static_cast<unsigned long long>(fault - m->base));
        }
        std::printf("fault symbol: %ls\n", resolve(fault).c_str());
    }

    if (!exception) return 0;

    CONTEXT ctx{};
    bool haveContext = false;
    if (exception->ThreadContext.DataSize >= sizeof(CONTEXT)) {
        std::memcpy(&ctx, rvaToPtr(exception->ThreadContext.Rva), sizeof(ctx));
        haveContext = true;
    }
    if (!haveContext) return 0;

    std::printf("\nregisters: RIP 0x%016llx  RSP 0x%016llx  RBP 0x%016llx\n",
                static_cast<unsigned long long>(ctx.Rip),
                static_cast<unsigned long long>(ctx.Rsp),
                static_cast<unsigned long long>(ctx.Rbp));
    std::printf("RAX %016llx  RBX %016llx  RCX %016llx  RDX %016llx\n"
                "RSI %016llx  RDI %016llx  R8  %016llx  R9  %016llx\n"
                "R10 %016llx  R11 %016llx  R12 %016llx  R13 %016llx\n"
                "R14 %016llx  R15 %016llx\n",
                static_cast<unsigned long long>(ctx.Rax),
                static_cast<unsigned long long>(ctx.Rbx),
                static_cast<unsigned long long>(ctx.Rcx),
                static_cast<unsigned long long>(ctx.Rdx),
                static_cast<unsigned long long>(ctx.Rsi),
                static_cast<unsigned long long>(ctx.Rdi),
                static_cast<unsigned long long>(ctx.R8),
                static_cast<unsigned long long>(ctx.R9),
                static_cast<unsigned long long>(ctx.R10),
                static_cast<unsigned long long>(ctx.R11),
                static_cast<unsigned long long>(ctx.R12),
                static_cast<unsigned long long>(ctx.R13),
                static_cast<unsigned long long>(ctx.R14),
                static_cast<unsigned long long>(ctx.R15));
    std::printf("RIP symbol: %ls\n", resolve(ctx.Rip).c_str());

    auto printFrame = [&](ULONG64 addr, const char* tag) {
        const Module* m = moduleAt(addr);
        if (!m) return;
        std::printf("  %s 0x%016llx  %-24ls %ls\n", tag,
                    static_cast<unsigned long long>(addr), m->shortName.c_str(),
                    resolve(addr).c_str());
    };

    std::printf("\nRBP chain:\n");
    ULONG64 rbp = ctx.Rbp;
    for (int depth = 0; depth < 64; ++depth) {
        ULONG64 frame[2] = {};
        if (!readMem(rbp, frame, sizeof(frame))) break;
        printFrame(frame[1], "ret");
        if (frame[0] <= rbp || frame[0] - rbp > 0x100000) break;
        rbp = frame[0];
    }

    std::printf("\nstack scan (stack memory contains stale data; verify):\n");
    constexpr size_t kSlots = 4096;
    ULONG64 last = 0;
    int printed = 0;
    for (size_t i = 0; i < kSlots; ++i) {
        ULONG64 value = 0;
        if (!readMem(ctx.Rsp + i * 8, &value, sizeof(value))) break;
        const Module* m = moduleAt(value);
        if (!m) continue;
        if (value == last) continue;
        last = value;
        std::printf("  #%04zu 0x%016llx  %-24ls %ls\n", i,
                    static_cast<unsigned long long>(value), m->shortName.c_str(),
                    resolve(value).c_str());
        if (++printed >= 80) break;
    }

    SymCleanup(g_proc);
    return 0;
}
