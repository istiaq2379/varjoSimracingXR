# IT-11 in RaceRoom (milestone M15, with AT-12)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| Interface | IF-01, IF-10: the layer in RaceRoom, with and without DXVK (SR-01, SR-09) |
| Pass when | The masks are right both ways, within the budgets |
| Checklist | integration-tester, written 2027-01-01 against branch `openxr-integration-dev/m15-raceroom` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 45 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M15. Steps 1 and 2 come first, because they decide the rest: the layer masks D3D11 and D3D12. If the log says Vulkan with DXVK, step 3 can't pass there, and a Vulkan renderer is a new piece of work (the plan splits M15 then).

| # | Check | Pass when | Without DXVK | With DXVK |
| --- | --- | --- | --- | --- |
| 1 | File name in Task Manager | As in games.json; else: | | |
| 2 | `passthrough`, one lap | The log line `Session: the game gives OpenXR` says: | | |
| 3 | `mask`, 10 minutes | Masks as in iRacing | | |
| 4 | Diagnostics | `result=PASS`; frame times and memory: | | |
