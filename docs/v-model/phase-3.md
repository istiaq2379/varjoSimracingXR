# Phase 3: Integrate the games

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 8: Game profiles and coexistence**

- [ ] Before any other work on LMU, ACE or WRC: start each with the pass-through layer and its anti-cheat running, and record the open facts in the games table in [testing.md](testing.md). WRC is the main risk. If a game's anti-cheat blocks the layer, don't work around it: record it and decide with the person whether the game stays
- [ ] GameProfiles entries for iRacing, LMU, ACE and WRC, with the per-game switch
- [ ] iRacing first, then LMU (D3D11, like the route spike), then ACE and WRC
- [ ] D3D12 path in MaskRenderer for ACE and WRC (varjo-xr4-integration-dev, SR-17), with UT-14 run again on a WARP D3D12 device
- [ ] One installer
- [ ] Tests: UT-17
- [ ] Run IT-02, IT-08, IT-13 and IT-15

**Milestone M8d: start the game as usual (iRacing first, before the rest of step 8)**

Today the layer loads only in a game that srxr starts, because its manifest needs an `enable_environment` variable. A game started from Steam or its own shortcut runs without masks. For UR-17:

- [ ] First, for iRacing: a desktop shortcut that runs srxr with the saved setup, so one click replaces the usual shortcut
- [ ] Then: the GameProfiles entry for iRacing brought forward from step 8, and a manifest without the enable variable, so the layer loads however the game is started and steps aside at once in every game not in games.json (IF-10)
- [ ] Before that manifest is used: the DLL then enters every OpenXR game on the PC, also games with an anti-cheat. Check LMU and WRC with it first; if either refuses it, keep the shortcut route
- [ ] The masks must not need the launcher. The recenter key, the mask switches and the headset menu do, so offer to start it minimised with Windows, off until the person switches it on
- [ ] Run IT-20, then AT-17

**Milestone M15: RaceRoom with DXVK (after the four games; doesn't block G3 or G4)**

RaceRoom renders with D3D9, and its DXVK launch option swaps in a `d3d9.dll` that translates D3D9 to Vulkan. That doesn't decide what our layer sees. The installed game (Steam build 27532808, files read on Dec 27, 2026, not run) names only `XR_KHR_D3D11_enable` as a graphics extension for OpenXR, and starts the same RRRE64.exe with and without DXVK. So the layer most likely gets a D3D11 session both times and the existing D3D11 renderer fits.

- [ ] First, on the rig: start RaceRoom without and with DXVK, each with the pass-through layer, and record the graphics binding from xrCreateSession, the swapchain format, the view count and whether its anti-cheat accepts the layer
- [ ] If both are D3D11: GameProfiles and GameQuirks entries, and the D3D11 renderer as it is
- [ ] If DXVK gives a Vulkan binding after all: write the Vulkan renderer class first (SR-17)
- [ ] Measure the mask's cost with DXVK on: D3D9, Vulkan and D3D11 then share the GPU
- [ ] Run the RaceRoom part of IT-11

**Later, no milestone order yet (doesn't block G3 or G4)**

- [ ] AC through OpenComposite, with its GameProfiles entry, then the AC part of IT-11 and AT-12
- [ ] Vulkan renderer class, when a game's session needs it

**Step 9: Diagnostics and performance**

- [ ] The `mode` field in diagnostics.json and its schema, shipped set to `production`
- [ ] Logger, one-second CSV Sampler and optional Tracy CPU and GPU zones in profiling builds
- [ ] Counters: core counters always on; all counters and per-frame and per-event timestamps in development mode
- [ ] Run health summary at session end, in the format in [proof.md](proof.md)
- [ ] CrashReporter: writer thread, buffers and dump path set up at load; chained unhandled-exception filter; one dump per process
- [ ] CrashReporter guard around each layer entry point in LayerDispatch (with varjo-xr4-integration-dev, IF-09), and CrashReporter in the bench
- [ ] Crash record beside each dump: versions, game, runtime, layer state, faulting module, last log lines and counters
- [ ] Dump retention cap applied at start; small dumps by default
- [ ] Release builds produce PDBs, and the build keeps them with the commit
- [ ] CPU and GPU memory sampling, frame timing and missed-frame counting, as in "How it is measured" in [diagnostics.md](diagnostics.md)
- [ ] Tests: UT-16, UT-32, UT-33
- [ ] Run IT-09 and IT-16, and record the ST-05 and ST-06 data

**G3 gate**

- [ ] IT-02, IT-08, IT-13, IT-15 and IT-20 pass
- [ ] ST-09 passes in iRacing, LMU, ACE and WRC
- [ ] Diagnostics are complete, with no missing CSV rows
- [ ] The layer is within the performance budget

## Tests for this phase

### Unit tests

| ID | Module | Check | Pass when | Status |
| --- | --- | --- | --- | --- |
| UT-16 | Sampler, Logger | Write 10 samples and 10 log lines, then end the session | Fixed CSV header and columns; all lines in the log; a health summary whose values match the samples | Not run |
| UT-17 | GameProfiles, GameQuirks | iRacingSim64DX11.exe listed in games.json with its quirks, unknown.exe not | Only listed games enabled; the listed game's quirks come back as written | Not run |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-02 | IF-01, IF-10 | Layer registered, iRacing started, empty mask | Layer loads; game image unchanged | Not run |
| IT-08 | IF-01 | iRacing with SimHub and Crew Chief running | No crash or lost input over 30 min | Not run |
| IT-09 | IF-09 | iRacing session with diagnostics on | CSV row every second, no gaps; Tracy connects | Not run |
| IT-11 | IF-01 | RaceRoom without and with DXVK (M15); later Assetto Corsa through OpenComposite | Layer loads; the log names the graphics binding; mask works | Not run |
| IT-13 | IF-06, IF-07 | Switch the angle source or render route in pipeline.json, restart iRacing | The new pipeline runs, no rebuild | Not run |
| IT-15 | IF-01, IF-10 | Each game with the Khronos core validation layer after SimRacingXR in the chain | No validation error from SimRacingXR; the API layer order is recorded | Not run |
| IT-16 | IF-06, IF-09 | Fixed iRacing run in production mode, then development mode, then production again, switched in diagnostics.json | Production: info log, core counters and summary only, no CSV, hook time within noise of the plain layer; development: counters and timestamps in the log and summary, a CSV row every second, added cost ≤ 0.05 ms per frame; each switch takes effect on save | Not run |
| IT-20 | IF-06, IF-10 | Run the setup once, restart the PC and the headset, then start iRacing the usual way, three times; then once with rig-anchor.json removed, and start an OpenXR app that isn't in games.json | Each start: masks on the real wheel and button box with no key pressed and no window opened; with the file removed, one message asks for the centre key and the rest works; the other app runs with no masks | Not run |

### System tests

| ID | Proves | Scenario | Pass when | Status |
| --- | --- | --- | --- | --- |
| ST-05 | SR-07 | Fixed iRacing run, layer off, then on | Overhead within budget; 90 FPS held | Not run |
| ST-06 | SR-08 | 60-min soak in iRacing | Memory within budget and flat | Not run |
| ST-09 | SR-09, SR-17 | Start iRacing, LMU, ACE and WRC, each with its anti-cheat running | Mask works in each game | Not run |
