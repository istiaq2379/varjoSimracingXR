# Phase 3: Integrate the games

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 8: Game profiles and coexistence**

- [~] GameProfiles entries for iRacing, LMU, ACE, AC and RaceRoom, with the per-game switch (the switch and iRacing, LMU, ACE, EA Sports WRC and RaceRoom are in games.json, all but iRacing with unchecked exe names; WRC is off; AC needs OpenComposite)
- [ ] iRacing first, then LMU and ACE, then AC and RaceRoom through OpenComposite
- [x] One installer (M16: `installer/setup`, checked by CI; not run on the rig, not signed)
- [x] Tests: UT-17
- [ ] Run IT-02, IT-08, IT-11, IT-13 and IT-15

**Step 9: Diagnostics and performance**

- [ ] The `mode` field in diagnostics.json and its schema, shipped set to `production`
- [x] Logger, one-second CSV Sampler, and optional Tracy zones for processor time in profiling builds. Graphics time comes from our own timer as a plot, since Tracy's D3D11 zones would put more queries into the game's context. Tracy on the rig is IT-09
- [x] Counters: core counters always on; all counters and per-frame and per-event timestamps in development mode (M20; not run on the rig)
- [ ] Run health summary at session end, in the format in [proof.md](proof.md)
- [x] CrashReporter: writer thread, buffers and dump path set up at load; chained unhandled-exception filter; one dump per process
- [x] CrashReporter guard around each layer entry point in LayerDispatch (with varjo-xr4-integration-dev, IF-09), and CrashReporter in the bench
- [x] Crash record beside each dump: commit, game, runtime, layer state, faulting module and last log lines (M19). The counters are still to come
- [x] Dump retention cap applied at start; small dumps by default
- [x] Release builds produce PDBs, and the build keeps them with the commit
- [x] CPU and GPU memory sampling, frame timing and missed-frame counting, as in "How it is measured" in [diagnostics.md](diagnostics.md)
- [ ] Tests: UT-16, UT-32, UT-33
- [ ] Run IT-09 and IT-16, and record the ST-05 and ST-06 data

**G3 gate**

- [ ] IT-02, IT-08, IT-11, IT-13 and IT-15 pass
- [ ] ST-09 passes in all five games
- [ ] Diagnostics are complete, with no missing CSV rows
- [ ] The layer is within the performance budget

## Tests for this phase

### Unit tests

| ID | Module | Check | Pass when | Status |
| --- | --- | --- | --- | --- |
| UT-16 | Sampler, Logger | Write 10 samples and 10 log lines, then end the session | Fixed CSV header and columns; all lines in the log; a health summary whose values match the samples | Not run |
| UT-17 | GameProfiles, GameQuirks | iRacingSim64DX11.exe listed in games.json with its quirks, unknown.exe not | Only listed games enabled; the listed game's quirks come back as written | Pass on the Mac stand-in, M13 |
| UT-32 | Counters | Count in production, then in development mode, from several threads; fill the ring of times past its end; run the Recorder in both modes | Only the core counts in production; no count or time lost; the newest times kept and the rest reported; the log, the summary and the times file agree | Pass on the Mac (M20) |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-02 | IF-01, IF-10 | Layer registered, iRacing started, empty mask | Layer loads; game image unchanged | Not run |
| IT-08 | IF-01 | iRacing with SimHub and Crew Chief running | No crash or lost input over 30 min | Not run |
| IT-09 | IF-09 | iRacing session with diagnostics on | CSV row every second, no gaps; Tracy connects | Not run |
| IT-11 | IF-01 | Assetto Corsa and RaceRoom through OpenComposite | Layer loads; mask works | Not run |
| IT-13 | IF-06, IF-07 | Switch the angle source or render route in pipeline.json, restart iRacing | The new pipeline runs, no rebuild | Not run |
| IT-15 | IF-01, IF-10 | Each game with the Khronos core validation layer after SimRacingXR in the chain | No validation error from SimRacingXR; the API layer order is recorded | Not run |
| IT-16 | IF-06, IF-09 | Fixed iRacing run in production mode, then development mode, then production again, switched in diagnostics.json | Production: info log, core counters and summary only, no CSV, hook time within noise of the plain layer; development: counters and timestamps in the log and summary, a CSV row every second, added cost ≤ 0.05 ms per frame; each switch takes effect on save | Not run |

### System tests

| ID | Proves | Scenario | Pass when | Status |
| --- | --- | --- | --- | --- |
| ST-05 | SR-07 | Fixed iRacing run, layer off, then on | Overhead within budget; 90 FPS held | Not run |
| ST-06 | SR-08 | 60-min soak in iRacing | Memory within budget and flat | Not run |
| ST-09 | SR-09 | Start iRacing, LMU, ACE, AC and RaceRoom | Mask works in each game | Not run |
