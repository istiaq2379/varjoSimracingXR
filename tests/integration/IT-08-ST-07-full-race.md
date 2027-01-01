# IT-08, ST-07 and ST-01: a full race (milestone M12)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| IT-08 (IF-01) | "iRacing with SimHub and Crew Chief running. Pass when: no crash or lost input over 30 min" |
| ST-07 (SR-11) | "Cover the cameras, hide the marker, stop hand tracking mid-race. Pass when: game image never black or frozen". There is no marker: the rig centre is used instead |
| ST-01 (SR-01, SR-05) | "30-min iRacing race with wheel, hand and button box masks. Pass when: passthrough only inside masks for the whole race" |
| Status | Not run. Without a headset, `UT15_ARaceWithFailuresNeverLosesAFrame` runs 27,000 frames with random failures |
| Checklist | integration-tester, written 2027-01-01 against branch `varjo-xr4-integration-dev/m12-full-race` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 60 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M12.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | Stand still, then drive off | The hand masks widen and go back; the log's `wider hands` counts frames only while still | |
| 2 | Drive through the pit lane | Wide from the entry to the exit | |
| 3 | IT-08: 30 minutes with SimHub and Crew Chief | No crash, no lost input | |
| 4 | ST-07: cover the cameras for 5 s | The game goes on; the masks are back by themselves | |
| 5 | ST-07: both hands away for 5 s | The same | |
| 6 | ST-07: headset off for 10 s | The same | |
| 7 | ST-01: the whole race | The real world shows only inside the masks | |
| 8 | `SimRacingXR_Health.txt` | `errors=0`, `result=PASS` | |
