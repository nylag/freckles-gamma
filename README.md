<img width="1320" height="910" alt="Freckles Gamma" src="https://github.com/user-attachments/assets/96e36901-d9ff-40d4-b1b6-2d515d52826d" />
# Freckles Gamma

Freckles Gamma is a Windows x64 VST3 audio effect built with the Steinberg VST3 SDK
3.8.1 and VSTGUI. It is a sixteen-lane filtered delay field: sixteen independent
stereo delay/filter voices ("Freckles") run in parallel, an active-count control
decides how many are lit, global Delay and Feedback macros move every lane together,
an optional Scatter knob cross-modulates active lanes, and the summed result runs
through a dedicated stereo reverb and post-fader output section.

It is a fork of Freckulator Beta with its own plugin identity (name, bundle and VST3
class IDs), so it can be installed alongside the original.

## Features

- **16 independent Freckle lanes** (`Freckle 01` ... `Freckle 16`), each with:
  - stereo fractional delay (1 ms to 2 s) with feedback up to 95%
  - its own 24 dB/oct four-pole ladder low-pass filter with resonance and saturation
  - filter ADSR with Env Amount in octaves, modulating cutoff
  - post-volume level (default -10 dB) and a bipolar Pan knob
- **Parallel bank**: every active lane receives the input; active lanes are summed
  (with 1/sqrt(N) wet compensation) and blended with the dry signal.
- **Freckles active-count knob**: large top knob selecting lanes 1..N (1-16, default 4).
  Lanes above the count fade out over ~10 ms and their state/buffers are cleared;
  reactivating them starts clean.
- **Global macros**: large Delay knob (0.25x-4x, two octaves either way) moves every
  lane's delay at once - continuous in ms mode, shifting the note division in sync
  mode - and a Feedback knob (0x-2x) moves every lane's feedback together, clamped to
  the 95% stability ceiling.
- **Master Sync switch**: one toggle puts every Freckle in host-tempo sync (note
  divisions) or back to milliseconds. Host tempo is read from the process context
  with a 120 BPM fallback.
- **Random Ping-Pong switch**: one toggle for all Freckles. Each active lane randomly
  lands left or right and its feedback crosses channels, so repeats bounce L<->R.
  Assignments re-roll when the switch is toggled or a lane activates.
- **X FRECKS X knob**: ping-pong cross-modulation depth. While Ping-Pong is on, each
  active lane's pan is reflected against its neighbour's stereo side - strongest when
  the two stereo fields cross - so the freckles mirror each other and each pan keeps
  bouncing the other direction. 0% is bit-exact to the unmodulated path.
- **RANDOMIZE FILTERS button**: re-rolls cutoff, resonance, env amount and the ADSR of
  every active Freckle and re-scatters the Sky; hold it to keep re-rolling live (the
  layout is only reset on the initial click). Every change is sent through the host as
  an undoable parameter edit.
- **Audio and MIDI gate**: the ADSRs are triggered by an audio-input gate with an
  adjustable threshold (or Off) OR'ed with MIDI note-on/off events.
- **Scatter**: large knob (0-100%, default 0) cross-modulates delay time (up to
  +/-1.5 ms) and ladder cutoff (up to +/-2 octaves) of each active lane from the
  post-volume output of the previous active lane in a cycle, moving forward one sample
  to break the algebraic loop. At 0% the lane path is independent, and with one active
  lane Scatter has no effect.
- **Output-stage reverb**: stereo 8-line FDN with Mix, Size, Damping and Pre-Delay
  (0-200 ms).
- **VU meter and output fader**: dual-needle L/R VU meter after the fader
  (0 VU = -18 dBFS, scale -20 to +3 VU) with a clip hold LED; vertical output fader
  from -60 to +12 dB with a gentle 0 dB detent.
- **Freckle Sky**: display strip with 16 scattered stars, one per lane. Brightness,
  size and halo follow each lane's live post-volume output, and each star's horizontal
  position tracks its lane's live stereo balance (left to right across the strip).
  Stars drift toward louder freckles and fall into slow orbits as they cluster; when
  Ping-Pong is on they bounce off each other elastically, harder as Scatter rises, with
  a brief impact flash. Inactive lanes are unlit, and active silent lanes keep a
  subtle idle shimmer. Colors run from deep blue at rest to ice-blue/cyan sparkle as
  they pulse. Star positions are re-randomized every time the editor opens and when
  the field is double-clicked; they are intentionally not saved with the session.
- **Hover linking**: hovering a star shows `FRECKLE 07  -14.2 dB` (or `SILENT`) and
  highlights its card; hovering a card highlights its star.
- **Editor interaction**: drag knobs vertically (Shift = fine), mouse wheel steps,
  right-click or double-click resets a control to its default, click the MASTER SYNC
  or PING-PONG pills to toggle them, and drag the output fader (double-click resets to
  0 dB).

## Project layout

```
CMakeLists.txt
source/
  parameters.h/.cpp          206 VST3 parameters (14 global + 16 x 12 lane)
  state.h                    binary state writer/reader (magic "FREC", version 2,
                             migrates version 1 payloads)
  sky_physics.h              pure-C++ star collision / stereo placement helpers
  editor.h/.cpp              VSTGUI editor and full custom view
  entry.cpp                  VST3 factory entry
  dsp/
    delay_line.h             interpolated stereo delay line
    ladder_filter.h          zero-delay-feedback four-pole ladder low-pass
    adsr.h                   exponential ADSR envelope
    reverb.h                 stereo 8-line FDN reverb with pre-delay
    engine.h/.cpp            sample-accurate DSP engine (smoothed parameters)
  plugin/
    pluginids.h              processor/controller UIDs, bundle name, category
    meter_protocol.h         processor -> controller meter message payload
    processor.h/.cpp         VST3 AudioEffect
    controller.h/.cpp        VST3 EditController (parameters, units, formatting)
tests/
  engine_tests.cpp           standalone engine/parameter/state/sky physics tests
tools/
  dumpinfo.cpp               minidump analyzer used for crash investigation
external/
  vst3sdk/                   VST3 SDK 3.8.1 (including VSTGUI 4)
```

## Build (Windows x64)

Requirements: Visual Studio 2022 Build Tools (MSVC v143) and CMake 3.25 or newer.
The VST3 SDK 3.8.1 must be present at `external/vst3sdk` (it is not tracked by this
repository). From the repository root:

```powershell
& 'C:\Program Files\CMake\bin\cmake.exe' -S . -B build -G 'Visual Studio 17 2022' -A x64
& 'C:\Program Files\CMake\bin\cmake.exe' --build build --config Release --target frecklesgamma frecklesgamma_tests --parallel
```

Outputs:

- VST3 bundle: `build\VST3\Release\Freckles Gamma.vst3`
- DSP test executable: `build\Release\frecklesgamma_tests.exe`

To install for a DAW, copy the bundle into your VST3 folder, for example:

```powershell
Copy-Item -Recurse 'build\VST3\Release\Freckles Gamma.vst3' "$env:CommonProgramFiles\VST3\"
```

The per-user location `%LOCALAPPDATA%\Programs\Common\VST3` is scanned by Cubase as
well and does not need administrator rights.

## Verification

Run the standalone checks:

```powershell
.\build\Release\frecklesgamma_tests.exe
```

The suite covers parameter tapers/formatting/parsing, state round trips and version 1
migration, delay timing, master sync, delay/feedback macros, active-count gating and
clean reactivation, feedback stability, ladder slope/resonance and ADSR behavior,
audio/MIDI gate logic, Scatter cycle mapping and the 0%/single-lane invariants, lane
pan law, random ping-pong routing and stereo side metering, X FRECKS X cross-modulation,
reverb decay/damping/bounds, VU calibration and output gain range, lane meters, sky
collision and stereo-placement physics, block-size and sample-rate invariance, and a
worst-case 16-lane throughput check.

Run the VST3 validator against the bundle:

```powershell
build\bin\Release\validator.exe "build\VST3\Release\Freckles Gamma.vst3"
```

To smoke-test the editor without a DAW, build and run the SDK editor host:

```powershell
& 'C:\Program Files\CMake\bin\cmake.exe' --build build --config Release --target editorhost --parallel
.\build\bin\Release\editorhost.exe "build\VST3\Release\Freckles Gamma.vst3"
```

## Notes

- Audio I/O is stereo only; mono bus arrangements are rejected. MIDI note-on/off is
  accepted on the event input and any positive velocity opens the MIDI gate.
- All parameters are automatable; the 206 normalized values are stored as little-endian
  doubles after a 16-byte header (`magic = 0x46524543`, `version = 2`, `count = 206`).
  Version 1 files (201 values, per-lane sync) load and migrate automatically: lane
  values map by kind, Pan centers, and Master Sync turns on if any lane was synced.
- No bypass parameter is registered, so hosts may show a validator warning about a
  missing bypass parameter.
- The editor runs its animation at 30 fps and caches the 16-card board in an
  offscreen bitmap, re-rendering it only when a parameter, the active count or the
  hover state changes. This keeps the editor at roughly 3% of one core instead of the
  ~85% a full 60 fps vector repaint used, leaving headroom for the audio thread.
- A real DAW listening/editor session (and testing in the target host) still needs to
  be performed manually; the automated suite verifies the DSP engine and the validator
  verifies the VST3 component behavior.
