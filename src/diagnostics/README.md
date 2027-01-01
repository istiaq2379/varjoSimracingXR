# Diagnostics (diagnostics-dev)

Logs, timing and run evidence for SimRacingXR (IF-09). `src/diagnostics/memory/` belongs to memory-management-dev.

Profiler (Tracy) is not built yet.

| Module | What it does | Plan IDs |
| --- | --- | --- |
| `RunHealth/` | Parses the layer's log, judges the run against the budgets, writes the run log with the run health summary at the end | IF-09, SR-07, "Proof of a working change" |
| `Recorder/` | Inside the game, once a second on its own thread: memory, GPU time and missed frames to the log, and in development mode to a CSV; the run health summary in `SimRacingXR_Health.txt` | IF-09, SR-07, SR-08, SR-15, UT-16 |
| `memory/` | `MemoryProbe`: the process's private bytes and working set, and its dedicated memory on the game's graphics card | SR-08, IF-09 |
| `CrashReporter/` | A dump and a record of a crash in the layer or the bench; after a fault the layer switches itself off and the game goes on. At most one a process, the oldest removed at the next start, nothing sent | SR-16, SR-11, UT-33, ST-10 |
| `SystemStatus/` | Five status lines for the GUI: Varjo Base, OpenXR runtime, Headset, Bench app, SimRacingXR layer | IF-09 |

## Build

```
cmake -S src/diagnostics -B build/diagnostics
cmake --build build/diagnostics --config Release
```

It also builds through `add_subdirectory(src/diagnostics)`. Targets:

- `srxr_recorder`: Recorder, MemoryProbe and the summary's own part of RunHealth. The layer links it.
- `srxr_crash`: CrashReporter. The layer and the bench link it; code that it guards needs `/EHa`.
- `srxr_diagnostics`: a static library in portable C++17 (RunHealth and the SystemStatus logic). It uses no platform headers, so unit tests run anywhere.
- `srxr_diagnostics_win`: Windows only. The real `SystemProbe`: the process list, the registry, file versions and VarjoLib.
- `srxr_runlog`: the console tool. Turn it off with `-DSRXR_DIAGNOSTICS_BUILD_TOOLS=OFF`.

## srxr_runlog: the run log for a pull request

Run the bench with the layer, close it, then:

```
srxr_runlog --console bench-console.txt ^
            --out tests\results\runs\varjo-xr4-integration-dev-m1-layer-in-bench.log ^
            --commit <short sha> --branch varjo-xr4-integration-dev/m1-layer-in-bench --target bench
```

| Option | Default |
| --- | --- |
| `--layer-log <path>` | `%LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log` (the temp folder when LOCALAPPDATA is unset, as the layer does) |
| `--console <path>` | none: the run log says `(none)` |
| `--out <path>` | required |
| `--commit`, `--branch` | `unknown` |
| `--target` | `bench` |
| `--varjo-base <version>` | read from the Varjo Base install on Windows (see below), else `n/a` |
| `--warmup-s <s>` | 5: summary windows stamped earlier are skipped |
| `--baseline-log <path>` | none: the layer log of the same run with the mode `passthrough`, for missed frames and memory. The layer keeps the log of the run before as `SimRacingXR_Layer.previous.log` |
| `--baseline-missed <n>` | none: without this or a baseline log, `missed_frames` gets the verdict `n/a` |
| `--hook-budget-ms <ms>` | 0.30 (plan budget, SR-07) |

The warm-up and the budgets (`warmupS`, `hookBudgetMs`, `maskGpuBudgetMs` and the memory growth budgets in `RunHealthInput`, `RunHealth.h`) are inputs, not constants. They hold the plan's defaults; `--warmup-s` and `--hook-budget-ms` override two of them. In the layer, `diagnostics.json` gives the warm-up and the two time budgets.

It prints the summary block. The exit code is 0 on `result=PASS`, 1 on `result=FAIL` (the reasons go to stderr and the run log header) and 2 on bad input. The run log holds a header, `--- Bench console ---`, `--- Layer log ---`, then the summary last, as the `proof` check expects.

How each indicator is computed from the layer log:

- `layer_loaded`: the layer start line was seen. `state`: `masking` when a frame was masked, `passthrough` when the xrEndFrame hook is on and timing windows were seen, `loaded` when not, `off` when the layer didn't load.
- `duration_s`: the last time stamp in the log, in seconds since the layer started.
- `errors`: caught exceptions. The count is the larger of the exception lines and the summary's running total. They are not added, because the first exception at each entry point is in both.
- `clean_shutdown`: `OpenXR instance destroyed (ok)` was seen.
- `hook_cpu_ms_p99`: the highest per-window p99 of the layer's own time per frame after the warm-up. The log keeps only per-window statistics. The highest window p99 is never below the p99 of the whole run, so this is conservative.
- `missed_frames`: the sum of per-window missed frames after the warm-up, compared against the baseline.
- `mask_gpu_ms_p99`: the highest window p99 of the mask draw, both eyes, after the warm-up.
- `cpu_private_growth_mb_per_h`, `gpu_dedicated_growth_mb`: the slope of a straight line through the samples after the warm-up, which needs a minute of them. The numbers are the whole game's, and a game's own memory moves, so they get a verdict only against a baseline run without masks. The same goes for `cpu_private_added_mb` and `gpu_dedicated_added_mb`. Memory is judged in whole MB.
- `csv_rows`: only in the layer's own summary; a run log has no CSV.
- These stay `n/a` until their sources exist: passthrough_fallbacks, crash and openxr_validation_errors.

`result=PASS` needs all of these: the layer loaded, at least one window after the warm-up, and every indicator that has a value passes.

## Recorder: the numbers of a run

The layer makes one Recorder for the game's OpenXR instance, in the modes `passthrough` and `mask`. Once a second the frame path hands it that second's numbers (no allocation, no waiting). The Recorder's own thread takes the memory, writes a `memory ...` line to the log and, in development mode, a row to `SimRacingXR_Run_<date>-<time>.csv`. `SimRacingXR_Health.txt` is written once a minute with `clean_shutdown=no` and again when the game ends, so a game that stops without ending OpenXR leaves the last minute's. All of them are in `%LOCALAPPDATA%\SimRacingXR\logs`.

`config/diagnostics.json` has the mode, the time between samples, how many CSV files to keep, the warm-up and the time budgets. Without a copy in `%LOCALAPPDATA%\SimRacingXR\config` the built-in one is used (production). A saved change takes effect at the next sample.

`tools/perf/report.py` makes the performance report from the CSVs of a run with and without masks.

## SystemStatus: is the XR-4 running, is our app running

```cpp
auto probe = srxr::diagnostics::makeWindowsSystemProbe();   // SystemStatusWin.h
srxr::diagnostics::SystemStatusInput input;                 // benchExeName "SimRacingXR.exe"
input.layerLogFile = srxr::diagnostics::defaultLayerLogFile();
for (const auto& line : srxr::diagnostics::querySystemStatus(*probe, input).lines())
    draw(line.level /* Green, Amber, Red */, line.name, line.state, line.sentence);
```

`defaultLayerLogFile()` (`SystemStatus.cpp`) copies where the layer writes its log. The source is `src/varjo/FrameHook/FrameHookSettings.cpp` (`bootstrapFrameHookSettings`: `%LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log`, the temp folder when LOCALAPPDATA is unset). If one of them changes, change the other in the same change. Otherwise srxr_runlog and the status lines read a log that the layer no longer writes.

| Line | Green | Amber | Red |
| --- | --- | --- | --- |
| Varjo Base | `Running`: a process in `kVarjoProcessNames` runs. The sentence gives the version | `Unknown`: the process list can't be read | `NotRunning` |
| OpenXR runtime | `Varjo`: `HKLM\SOFTWARE\Khronos\OpenXR\1\ActiveRuntime` (64-bit view) is Varjo's | `Other`: another runtime is active | `NotSet` |
| Headset | `Connected`: `varjo_IsAvailable()` returned true | `Unknown`: no VarjoLib.dll was found or it can't be loaded | `NotFound`: `varjo_IsAvailable()` returned false |
| Bench app | `Running`: a process named `benchExeName` runs | `Unknown` | `NotRunning` |
| SimRacingXR layer | `Active`: a timing window is in the log, the log was written in the last `activeWindowS` (3 s) and the instance wasn't destroyed. The sentence gives fps, wait p99, layer p99 and missed frames | `Idle`: the log exists but has no recent window | `NotSeen`: no log, or no layer start line |

`fps` is (frames - 1) / display span. The span runs from the first frame's predicted display time to the last frame's.

- **Varjo Base version.** It comes first from the uninstall entry whose DisplayName contains "Varjo Base" (DisplayVersion, under `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall`, in the 64-bit and 32-bit views). If there is no such entry, it is the product version in the file version resource of a running Varjo process. Otherwise it is `unknown`.
- **VarjoLib.dll.** It is looked for in the active runtime's library folder, then in the folders of the running Varjo processes. No install path is hard-coded. The probe loads the DLL and looks up `varjo_IsAvailable` once per path, then reuses both on each poll. It loads again only when the path changes. A DLL stays loaded once it has been loaded.
- **No OpenXR session is opened.** Varjo runs one OpenXR app at a time.
- **Process names.** The names in `kVarjoProcessNames` (`SystemStatus.h`) have not been checked against a source or the rig yet. Confirm them in Task Manager on gunner2379.

Tests use a fake `SystemProbe`. All the decisions are in the portable `gatherSystemFacts` and `evaluateSystemStatus`.

## Layer log lines parsed

From `src/varjo/FrameHook` (`LayerLog.cpp` prefixes every line with `[%10.3f] `, seconds since the log started; the file is truncated at each xrCreateInstance):

```
SimRacingXR layer <name> in "<app>" (engine "<engine>"), OpenXR <major>.<minor> requested
Hooks: xrWaitFrame <on|off (...)>, xrEndFrame <on|off (...)>, xrDestroyInstance <on|off (...)>; every other call passes straight through
frames <n> in <span> ms | wait ms mean <> p99 <> max <> | end ms mean <> p99 <> max <> | layer ms per frame mean <> p99 <> max <> | missed <n> | dropped <n>, lock misses <total>, log lines <total>, exceptions <total>
Caught an exception in <entry point>; the downstream result stands, later ones are counted in the summary line
Another OpenXR instance was created; it is passed through without timing
OpenXR instance destroyed (<ok|the runtime returned an error>); layer idle
```

Any other line is counted as unparsed, and the count is shown in the run log header. When the layer changes one of these lines, `RunHealth/LayerLogParser.cpp` has to change with it.
