cmake_minimum_required(VERSION 3.25.0)

project(frecklesgamma
    VERSION 1.0.0
    DESCRIPTION "Freckles Gamma - sixteen-lane filtered delay field VST3 effect"
    LANGUAGES C CXX
)

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES ON CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT ON CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_MODULE_INFO ON CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)

add_subdirectory(external/vst3sdk)

set(core_sources
    source/parameters.h
    source/parameters.cpp
    source/sky_physics.h
    source/dsp/adsr.h
    source/dsp/delay_line.h
    source/dsp/ladder_filter.h
    source/dsp/reverb.h
    source/dsp/engine.h
    source/dsp/engine.cpp
)

set(plugin_sources
    ${core_sources}
    source/state.h
    source/plugin/pluginids.h
    source/plugin/meter_protocol.h
    source/plugin/processor.h
    source/plugin/processor.cpp
    source/plugin/controller.h
    source/plugin/controller.cpp
    source/editor.h
    source/editor.cpp
    source/entry.cpp
    external/vst3sdk/public.sdk/source/main/moduleinit.cpp
)

if(SMTG_WIN)
    list(APPEND plugin_sources external/vst3sdk/public.sdk/source/main/dllmain.cpp)
elseif(SMTG_MAC)
    list(APPEND plugin_sources external/vst3sdk/public.sdk/source/main/macmain.cpp)
elseif(SMTG_LINUX)
    list(APPEND plugin_sources external/vst3sdk/public.sdk/source/main/linuxmain.cpp)
endif()

smtg_add_vst3plugin(frecklesgamma PACKAGE_NAME "Freckles Gamma" SOURCES_LIST ${plugin_sources})
smtg_target_configure_version_file(frecklesgamma)

target_compile_features(frecklesgamma PRIVATE cxx_std_17)
target_include_directories(frecklesgamma PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/source")
target_link_libraries(frecklesgamma PRIVATE sdk vstgui_support)

if(MSVC)
    target_compile_options(frecklesgamma PRIVATE /utf-8)
endif()

if(SMTG_WIN)
    target_compile_definitions(frecklesgamma PRIVATE NOMINMAX _USE_MATH_DEFINES)
endif()

# Standalone DSP verification executable (no VST3 SDK dependency)
add_executable(frecklesgamma_tests
    tests/engine_tests.cpp
    source/parameters.cpp
    source/dsp/engine.cpp
)
target_compile_features(frecklesgamma_tests PRIVATE cxx_std_17)
target_include_directories(frecklesgamma_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/source" "${CMAKE_CURRENT_SOURCE_DIR}/external/vst3sdk")
if(MSVC)
    target_compile_options(frecklesgamma_tests PRIVATE /utf-8)
endif()
if(WIN32)
    target_compile_definitions(frecklesgamma_tests PRIVATE NOMINMAX _USE_MATH_DEFINES)
endif()
