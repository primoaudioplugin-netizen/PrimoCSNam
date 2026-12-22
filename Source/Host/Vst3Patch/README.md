# VST3 wrapper patch (JUCE 9.0.4, pinned `3fb5cbc0340758596dac39f7c8de47d562b4896e`)

PrimoCSNam needs three behaviour changes in JUCE's VST3 plugin-client
translation unit that upstream exposes no hook for
(`VST3ClientExtensions` offers only component-handler/host-application
callbacks — there is no bus-arrangement or process() interception point):

1. **Early host notification** — `setIHostApplication()` is called in
   `initialize()` *before* `preparePlugin`/bus negotiation, so the
   processor can apply main-only bus layouts for wrappers such as
   SSL 360 Link (`configureHostBuses` in `PluginProcessor.cpp`).
2. **Main-only bus padding** — `setBusArrangements()` pads host-submitted
   bus arrays with `AudioChannelSet::disabled()` up to the declared bus
   counts (mirroring upstream `activateBus`).
3. **Sample-accurate automation forwarding** — output-gain and Carver
   parameter queues are forwarded into `processBlock` (interface in
   `../OutputGainAutomation.h`).

## How it is applied (build isolation)

- The upstream JUCE tree is **never modified**: CI checks it out pinned
  and a guard step fails if `modules/juce_audio_plugin_client/` differs.
- `CMakeLists.txt` marks the upstream TU `HEADER_FILE_ONLY` for the
  `PrimoCSNam_VST3` target and compiles the vendored copy
  `../JuceVst3Compatibility.cpp` (4134 lines) into that target only.
  AU/Standalone use the stock JUCE wrappers.
- A standalone JUCE *module* cannot replace this TU: the VST3 client is a
  monolithic unity TU that defines the plugin factory symbols itself, so
  linking a module copy alongside it would duplicate them. The vendored
  copy **is** the wrapper module; this directory is its patch record.

## Regenerating on a JUCE upgrade

1. Take the new pinned upstream
   `modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp`.
2. Re-apply the three hunks from `juce_9.0.4_vst3_primo.patch`
   (today: +76/−7 lines against 9.0.4) onto a copy named
   `JuceVst3Compatibility.cpp`, and refresh the `.patch` file
   (`diff` upstream vs copy, `a/`/`b/` labels on the bare filename).
3. Update the pinned commit in `CMakeLists.txt`, this README and
   `.github/workflows/build.yml` together, then run `PrimoRoutingTests`
   (hardware routing) and pluginval strictness 5 before release.

Do not sync the vendored file blindly: every line that is not in the
patch is upstream JUCE code and must track the pinned commit exactly.
