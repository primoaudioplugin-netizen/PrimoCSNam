# PrimoCSNam 2.0.1

Analog channel-strip plugin (VST3 + Standalone, Windows x64) built with JUCE 9.0.4:
NAM slots (Input / EQ / Drive / Tape), Filters, EQ + Carver, Dynamics with sidechain,
IR convolution, Output section with calibrated VU, Boss-style tuner, hardware insert
with signal-path position selector and Ping-detect latency measurement, and a
NAM/IR library (local folders + Tone3000 cloud).

Signal path: input gain/polarity/auto-gain → NAM Input → Filters / EQ / Carver →
NAM EQ → Dynamics → Drive/Amp + NAM Drive → IR → NAM Tape → hardware insert
(position selectable, see below) → Output level and meters. NAM/IR latencies,
resampling/oversampling and the hardware insert all report to host PDC.

When at least two NAM models are loaded and blocks span at least four
64-sample chunks, the four NAM slots render through a chunk pipeline (one
worker thread per slot, dataflow-scheduled against the audio thread's stages)
with output bit-identical to sequential rendering; previews, ping and
section-order transitions always use the sequential path. Set
`PRIMOCSNAM_DISABLE_NAM_PIPELINE=1` to force sequential rendering. Tone3000
sign-in uses a public OAuth client ID embedded at build time
(`PRIMO_TONE3000_CLIENT_ID` CMake variable, defaulting to the PrimoCSNam
public ID); `PRIMOCSNAM_TONE3000_CLIENT_ID` overrides it at runtime.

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

- REAPER hosting verified headlessly in this environment (Lua script loads the
  release VST3; `-peaktest` offline render reports output peak, clean exit).
  A physical hardware round-trip still requires the user's interface and
  cabling; a full SSL 360 Link session requires SSL software/hardware.
  Main-only bus behaviour is covered by the `hardware_routing` suite and the
  pluginval bus tests.
- Linux/macOS builds are covered by GitHub Actions jobs (build + tests +
  pluginval in `.github/workflows/build.yml`, also runnable manually via
  `workflow_dispatch`); they have not run yet because no remote is
  configured. WSL is not installed on the development machine, so there is
  no local Linux build yet. The Standalone selects Direct2D (Windows) /
  CoreGraphics (macOS) peer renderers and the editor attaches an OpenGL
  context on Linux; JUCE 9 exposes no Metal peer engine on macOS.
- Tone3000: the public client ID is embedded by default (see above). The
  device-flow login has been verified live against the Tone3000 API
  (device code issued, token exchanged, favorited/created/downloaded
  collections respond 200); model download paths are covered by simulated
  tests.
- Code signing: the Windows pipeline (`Installer/sign-windows.ps1`) is tested
  locally with a self-signed certificate (signature + timestamp OK, chain
  untrusted by design); trusted distribution needs an OV/EV certificate.
  macOS signing/notarization is scripted (`Installer/notarize-macos.sh`,
  syntax-checked) and needs a Developer ID.
- The ReaInsert reference MIDI rows are intentionally not implemented:
  the processor exposes no MIDI-channel parameters.
