# Changelog

## [Unreleased]

## [2.0.1] - 2026-12-21

- NAM chunk pipeline: the four NAM slots now render through a dataflow
  pipeline over 64-sample chunks — one dedicated worker thread per slot runs
  that slot's stage for chunk _c_ while the audio thread advances chunk
  _c+1_ through the stages it owns (PRE gain/blends, filters, EQ, dynamics,
  drive, IR). Stage dependencies (previous stage, previous chunk, plus
  explicit cross-chunk edges for the smoother/blend state) preserve the
  sequential semantics exactly: output is bit-identical to the sequential
  renderer (covered by a dedicated equivalence test in `processor`).
  Activation is per block and conservative: at least two NAM models loaded,
  at least four chunks, four hardware threads available, and no preview,
  ping, section-order transition or parallel-route warmup in progress;
  otherwise rendering stays sequential. Workers and scratch are created in
  `prepareToPlay` (never on the audio thread) and steady-state DSP remains
  allocation-free. Set `PRIMOCSNAM_DISABLE_NAM_PIPELINE=1` to force the
  sequential renderer.
- Tone3000 sign-in now works out of the box in distributed builds: the
  *public* OAuth client ID is embedded at build time via the
  `PRIMO_TONE3000_CLIENT_ID` CMake cache variable (a `t3k_cs_...` secret is
  rejected at configure time), and the `PRIMOCSNAM_TONE3000_CLIENT_ID`
  environment variable still overrides it at runtime. Resolution logic
  (`primo::tone::resolveClientId`) is unit-tested. Device-flow login
  verified live against the Tone3000 API: device code issued by the
  embedded public client ID, token exchanged (1 h validity), and the
  favorited/created/downloaded collections respond 200.
- Standalone renderer selection is now platform-aware: Direct2D on Windows,
  CoreGraphics on macOS (JUCE 9 exposes no Metal peer engine; CoreGraphics
  is the accelerated path), editor OpenGL context on Linux. CI gains a
  `workflow_dispatch` trigger and explicit pinned JUCE checkouts plus
  `libxext-dev` on the Linux/macOS jobs.
- Removed the dead Standalone I/O dialog plumbing (`openStandaloneIO` was
  never invoked since the INSERT panel replaced the I/O button) and the
  stale I/O pair in the `--check-window` diagnostic, whose dialog
  verification now runs on a later message-loop turn instead of racing
  asynchronous dialog creation.
- REAPER headless verification: Lua-driven project load of the release VST3
  and `-peaktest` offline render (output peak reported, clean exit).
- Windows Authenticode signing script (`Installer/sign-windows.ps1`), locally
  tested with a self-signed certificate (signature + timestamp verified,
  chain untrusted by design); macOS signing/notarization script
  (`Installer/notarize-macos.sh`, syntax-checked).
- GitHub Actions: Linux and macOS build/test/pluginval jobs.

## [2.0.0] - 2026-12-19

Production editor based on the 1.x faceplate, with the approved section changes only:

- Single gecko logo plaque; photographic Skin3D knob sprites; PRE polarity/auto
  hardware push-buttons.
- Gold recolour applied to the existing faceplate bevels (no overlay frame),
  including the NAM/IR Library window.
- Tuner remodelled as a Boss-style panel: LED arc with in-tune centre, CHECK lamp,
  7-segment note display, STREAM/CENT toggle, CHECK mute toggle, PITCH ±1 Hz
  against the A4 reference, and a close button.
- INSERT remodelled to the approved window: Send/Return faders with 0 dB reference
  lines and LED meters, Hardware Sends/Returns groups, functional automatic
  device-latency checkbox (`hw_auto_latency`) with reported latency, additional
  delay compensation field and Ping detect. Legacy routing commands (mode,
  refresh, apply button, HW INSERT toggle, bus mode, confirm, ping probe,
  route crossfade, ms unit) removed; channel selection applies immediately and
  a successful Ping (or manual delay) enables the insert.
- Hardware position (signal-path) selector with 19 entries: Before Output,
  Before/After/Replace × PRE, Filters, EQ, Dynamics, Drive/Amp, IR/Tape.
- Send/Return RMS meters feed the INSERT LED strips; main output meter labels
  follow the output mode (Stereo L/R, Mono M, NAM M/S M/S).
- English UI strings ("Full Screen", template texts, library and status messages).
- Real-time parameter cache using `string_view` keys (zero allocation in the
  audio thread; covered by the steady-DSP allocation probe).
- Project and targets renamed `PrimoPreNam_*` → `PrimoCSNam_*`.
- Local JUCE VST3 wrapper patches documented in
  `Source/Host/JuceVst3Compatibility.cpp`.

Verification: full Release build (Standalone + VST3), CTest 6/6 suites passing,
pluginval strictness level 5: SUCCESS (all suites; the validator process was
terminated after printing SUCCESS in the local environment).
