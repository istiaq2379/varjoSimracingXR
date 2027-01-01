# ST-10: crash reports (milestone M19, SR-16)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| ST-10 | "One dump and record per crash; each dump symbolises against the release PDBs to the faulting function; after the hook fault the game keeps running with its frame passed through; the game's own crash handling is unchanged; dumps stay at the cap; nothing sent over the network" |
| Status | Not run. UT-33 makes real faults in a test program on Windows |
| Checklist | integration-tester, written 2027-01-01 against branch `diagnostics-dev/m19-release` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4). Not in an online race |
| Needs | `simracingxr-crash-test` and `simracingxr-symbols` from the same run as the installed version |
| Time | About 30 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M19. The files are in `%LOCALAPPDATA%\SimRacingXR\logs`.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | `SimRacingXR.exe --crash-test` in the `bench` folder | The bench closes; one `SimRacingXR_Crash_<time>_bench.txt` and one `.dmp` | |
| 2 | The crash test layer in iRacing, alone on track in mode `mask`: make the empty file `config\crash-test` | The masks go; the game goes on without a black or frozen picture. One record and one dump; `fault_in=SimRacingXR` | |
| 3 | The layer's log and the launcher after step 2 | The log says that it has switched itself off; the launcher says that the headset menu is off and why | |
| 4 | Drive on for 5 minutes, then close iRacing | No crash, no second dump; `SimRacingXR_Health.txt` has `crash=yes` and `result=FAIL` | |
| 5 | Both dumps opened with the symbols beside them | The stack names `crashOnPurpose` and `FrameHookLayer::crashIfAsked` | |
| 6 | `keep` at 2 in `diagnostics.json`, and step 1 four times | Two crashes are left, the newest | |
| 7 | The installed layer again, with the file `config\crash-test` there | Nothing happens: the released layer doesn't look for it | |
| 8 | Delete the file `config\crash-test`; an ordinary race | No new crash files; `crash=no` | |
