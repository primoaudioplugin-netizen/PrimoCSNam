# Changelog

## [Unreleased]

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
