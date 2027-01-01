# IT-13: another pipeline without a rebuild (milestone M10)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| IT-13 (IF-06, IF-07) | "Switch the angle source or render route in pipeline.json, restart iRacing. Pass when: the new pipeline runs, no rebuild" |
| Status | Not run. The render route has one name so far, so only the angle source, the mask sources and the filter can be switched |
| Checklist | integration-tester, written 2027-01-01 against branch `frontend-dev/m10-pipeline` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 15 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M10.

| # | Change in pipeline.json | Pass when | Result |
| --- | --- | --- | --- |
| 1 | `angle_source` `iracing`, launcher restarted | The launcher shows iRacing's telemetry; the angle matches the wheel, positive to the right | |
| 2 | `angle_source` `simhub` | The launcher names `/angle_source`; the wheel is read as before | |
| 3 | `angle_source` `none` | The masks don't turn; the launcher says why | |
| 4 | `mask_sources` without `hands`, game restarted | No hands; the log has no `Hands: tracking` line | |
| 5 | `filters.hands` `none` | The hands shake a little at rest, which shows what the filter does | |
| 6 | No file | As before this test | |
