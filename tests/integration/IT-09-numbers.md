# IT-09, IT-16, ST-05 and ST-06: the numbers of a run (milestone M11)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| IT-09 (IF-09) | "iRacing session with diagnostics on. Pass when: CSV row every second, no gaps; Tracy connects" |
| IT-16 (IF-06, IF-09) | Production, development and production again, switched in diagnostics.json while iRacing runs |
| ST-05, ST-06 (SR-07, SR-08) | Time per frame and missed frames; memory over 60 minutes |
| Status | Not run. Tracy needs the separate profiling layer (`simracingxr-profiling`); the steps are under M20 in the test guide |
| Checklist | integration-tester, written 2027-01-01 against branch `diagnostics-dev/m11-numbers` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 60 minutes, and 60 more for the long run |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M11. The report is made from the two CSVs:

```
python3 tools/perf/report.py --on <masks csv> --off <passthrough csv>
```

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | IT-09: the CSV of the run with masks | `SimRacingXR_Health.txt` has `csv_rows` with `gaps=0 PASS` | |
| 2 | ST-05: the report | Hook CPU p99 ≤ 0.3 ms, mask GPU p99 ≤ 0.5 ms, missed frames no more than without masks | |
| 3 | SR-08: the report | CPU memory added ≤ 100 MB, VRAM added ≤ 256 MB | |
| 4 | ST-06: a 60 minute run, and its report | CPU memory growth ≤ 2 MB/h, VRAM growth 0 MB | |
| 5 | IT-16: `mode` to `production` and back while driving | The log says the CSV is closed, then a new CSV starts; no stutter | |
| 6 | Task Manager's dedicated GPU memory of iRacing, once | Within a few MB of `gpu_dedicated_mb` at that moment | |
