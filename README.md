# PrimoCSNam 2.0.0

Analog channel-strip plugin (VST3 + Standalone, Windows x64) built with JUCE 9.0.4:
NAM slots (Input / EQ / Drive / Tape), Filters, EQ + Carver, Dynamics with sidechain,
IR convolution, Output section with calibrated VU, Boss-style tuner, hardware insert
with signal-path position selector and Ping-detect latency measurement, and a
NAM/IR library (local folders + Tone3000 cloud).

Signal path: input gain/polarity/auto-gain → NAM Input → Filters / EQ / Carver →
NAM EQ → Dynamics → Drive/Amp + NAM Drive → IR → NAM Tape → hardware insert
(position selectable, see below) → Output level and meters. NAM/IR latencies,
resampling/oversampling and the hardware insert all report to host PDC.

## Build (Windows)

Requirements: Windows 10/11 x64, Visual Studio 2022/2026 (MSVC), CMake ≥ 3.22.
JUCE 9.0.4 (commit `3fb5cbc0340758596dac39f7c8de47d562b4896e`) is used either from a
local checkout in `./JUCE` (gitignored) or fetched once via CMake FetchContent at the
pinned commit above. Pinned dependency revisions: see `DEPENDENCIES.json`.

```powershell
cmake -S . -B out/release -A x64
cmake --build out/release --config Release --parallel 8
ctest --test-dir out/release -C Release --output-on-failure
```

On this machine the generator is `"Visual Studio 18 2026"`; add `-G "Visual Studio 18 2026"`
where needed. CMake presets `windows-full` / `windows-demo` (and macOS/Linux variants)
are also provided. Artefacts land in `out/release/PrimoCSNam_artefacts/Release/`
(`Standalone/PrimoCSNam.exe`, `VST3/PrimoCSNam.vst3`).

Validate the VST3 bundle with pluginval (strictness 5):

```powershell
pluginval --validate out/release/PrimoCSNam_artefacts/Release/VST3/PrimoCSNam.vst3 --strictness-level 5
```

## Tests

Six CTest suites: `processor` (incl. steady-DSP allocation probe), `rate_quality`,
`hardware_routing`, `dynamics_meter`, `ir_stage`, `modules`.

## Local JUCE patch

`Source/Host/JuceVst3Compatibility.cpp` is a vendored, locally patched copy of the
JUCE 9.0.4 VST3 client wrapper (main-only bus requests from wrappers such as
SSL 360 Link). Patch notes are at the top of that file. Re-apply on every JUCE
upgrade and run the `hardware_routing` tests before releasing.

## Layout

- `Source/` — processor, editor, panels, host routing, DSP glue
- `Resources/` — embedded graphics/audio assets (BinaryData)
- `Assets/` — GUI strips and textures used by the editor
- `NeuralAmpModelerCore/` — vendored NAM core (pinned, see DEPENDENCIES.json)
- `Tests/` — CTest suites
- `Reference/` — approved GUI reference previews
- `Installer/` — packaging scripts
- `Licenses/` — third-party licenses
- `Legacy/` — archived legacy headers, never compiled (see CMakeLists.txt)

## Known limits

- REAPER hardware routing is verified against simulated host APIs and the
  `hardware_routing` suite; a physical round-trip session and a full
  SSL 360 Link session were not available in the build environment.
- macOS/Linux presets exist but have not been built/verified here (Windows only).
- No code signing / notarization is configured.
- The ReaInsert reference MIDI rows are intentionally not implemented:
  the processor exposes no MIDI-channel parameters.
