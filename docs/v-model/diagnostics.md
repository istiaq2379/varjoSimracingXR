# Diagnostics and performance budgets

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

## Diagnostics tiers

Diagnostics come in two tiers. Production diagnostics ship in the final product and are always on; they exist to leave crash data for later analysis. Development diagnostics are for development and rig tests; they show that each part runs as it should, and are off in the shipped defaults. The `mode` field in diagnostics.json picks the tier, so a Release build can be diagnosed on the rig without a rebuild.

Built so far: the log with a size cap, the run health summary, the one-second samples and the CSV (M11), crash dumps and records (M19), the counters and a time for each frame (M20), and Tracy in a profiling build (M20).

| Tier | On when | What it gives | Cost |
| --- | --- | --- | --- |
| Production (SR-16) | Always, in every build | Minidump and crash record on a crash in the layer or the bench; info, warn and error log with rotation and a size cap; core counters (frames seen, errors, pass-through fallbacks); the run health summary | Nothing on the per-frame path beyond the core counters |
| Development (SR-15) | `mode` is `development` in diagnostics.json | Everything above, plus all counters, a timestamp per frame and event, trace-level log, the one-second diagnostics CSV and, in a profiling build, Tracy zones | ≤ 0.05 ms CPU per frame at the default rate; one check of the mode when off |

The counters (`src/diagnostics/Counters`) are one table for the whole process. Frames seen, pass-through fallbacks and errors always count and are in the run health summary and in a crash record. In development mode every hooked call and every mask drawn counts too, and each sample writes them to the log as a `counters ...` line. The times go to `SimRacingXR_Times_<start>.csv` and not to the log, whose size is capped: `time_s` as in the other CSV, the frame's number, and the moment (`wait_frame_returned`, `mask_drawn`, `end_frame_entered`, `end_frame_submitted`, `mask_fallback`, `error`, `space_changed`). The file ends at `times_mb`. The frame path puts them in a ring of 8192 in fixed memory, which the sampling thread empties. That is about 20 seconds of frames, so a longer `sample_ms` loses some, and the log says how many.

Timestamps use the QueryPerformanceCounter clock, which is monotonic, and each log line also carries the wall-clock time, so a log lines up with a clip or a CSV. Tracy is built only into profiling builds, since its client listens on a network port; the shipped build has no Tracy code.

Production crash data follows these rules:

- The handler is a chained unhandled-exception filter, plus a guard around the layer's own work in each entry point. The guard is a translator (`_set_se_translator`, with `/EHa`) that turns a fault into a C++ exception, so the layer's locks are given back and its catch-alls pass the call on; a fault in the next layer or the runtime is left alone. A fault inside the layer writes the dump and record, turns the layer off, and lets the call pass through to the next layer (SR-11). A crash elsewhere in the game gets a crash record only, and the previous filter runs as if the layer weren't there. No dump is taken from a vectored handler, because games raise and catch first-chance exceptions in normal play.
- Everything the handler needs is set up at load: the dump folder and file name buffer, the record buffer and a writer thread that waits for the signal. The handler allocates nothing. A second fault writes nothing more, so the game never crashes twice because of the layer.
- The dump is small by default (threads, stacks, module list). Dumps with data are only written when the user sets that in diagnostics.json.
- The crash record is a text file beside the dump: product version and commit, game executable, OpenXR runtime name and version, layer state, exception code and faulting module with offset, and the last log lines from a fixed in-memory ring, which include the last numbers of the run.
- Each build keeps its PDBs with its commit (`simracingxr-symbols`), so every dump can be symbolised.
- Crash data stays on the PC, in `%LOCALAPPDATA%\SimRacingXR\logs`. Nothing is uploaded; the user sends files by hand if they choose. Old dumps beyond the configured count are deleted at the next start, never in the handler.

## CPU and GPU memory and performance

No memory or timing data exists yet. The layer logs its own numbers, and the table below holds the budget and the measured result for each metric. The budgets are proposals: 256 MB of VRAM is under 1% of the RTX 5090’s 32 GB and leaves room for a full-resolution mask target per eye.

| Metric | Budget | Measured | Run (commit, date) | Status |
| --- | --- | --- | --- | --- |
| CPU: private bytes added to the game | ≤ 100 MB |  |  | Not run |
| CPU: growth over 60 min after warm-up | ≤ 2 MB |  |  | Not run |
| CPU: hook time per frame, 99th percentile | ≤ 0.3 ms |  |  | Not run |
| GPU: dedicated VRAM added | ≤ 256 MB |  |  | Not run |
| GPU: VRAM growth over 60 min | 0 MB |  |  | Not run |
| GPU: mask draw per frame, both eyes, 99th percentile | ≤ 0.5 ms |  |  | Not run |
| Missed frames at 90 Hz | No more than with the layer off |  |  | Not run |

### How it is measured

1. CPU memory: the layer samples the game process’s private bytes and working set once a second with GetProcessMemoryInfo. Added memory = the run with masks minus the same run in the mode `passthrough`, where the layer only measures. `layer_on` is 1 and 0 for the two.
2. GPU memory: the layer reads the process’s dedicated VRAM once a second with IDXGIAdapter3::QueryVideoMemoryInfo. It also adds up every texture and buffer it creates itself. Task Manager’s dedicated GPU memory per process is the cross-check.
3. Time per frame: QueryPerformanceCounter around the xrEndFrame hook for CPU; D3D11 timestamp queries around the mask draw for GPU. `hook_cpu_ms` and `mask_gpu_ms` are the 99th percentile of the second.
4. Missed frames: the layer counts frames whose display time skips a 90 Hz interval.
5. Each run uses the same car, track and graphics settings: 5 min warm-up, then 20 min of samples. The soak test (ST-06) runs 60 min. `tools/perf/report.py` turns the two CSVs into the numbers of the table above.

Every run writes one row a second in this format, and each soak run’s memory over time gets charted from it:

```csv
time_s,commit,game,layer_on,cpu_private_mb,cpu_working_set_mb,gpu_dedicated_mb,gpu_layer_alloc_mb,hook_cpu_ms,mask_gpu_ms,missed_frames
```
