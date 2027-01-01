# IT-02 and IT-15 in Le Mans Ultimate (milestone M13)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| Interface | IF-01, IF-10: the layer in a second game, and games.json (SR-09) |
| Pass when | Le Mans Ultimate accepts the layer, its masks are right with iRacing's rig file, and unlisted programs are left alone |
| Checklist | integration-tester, written 2027-01-01 against branch `openxr-integration-dev/m13-games` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 60 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M13. If the anti-cheat refuses the layer, stop: it is never worked around.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | The exe's name in Task Manager, and the launch option that starts OpenXR | As in games.json and launcher.json; else: | |
| 2 | Layer mode `passthrough`, one lap | The game starts and the log says `Game: Le Mans Ultimate` | |
| 3 | Layer mode `mask`, 10 minutes | Masks as in iRacing, with the same rig file | |
| 4 | Recenter and headset menu | Both work | |
| 5 | Switched off under Games, then on | No masks, then masks | |
| 6 | Manifest without `enable_environment`, game started from Steam | Masks, and no complaint from the anti-cheat | |
| 7 | An unlisted OpenXR program with that manifest | No masks; the layer's log is unchanged | |
| 8 | IT-15: the Khronos validation layer after ours | No error from SimRacingXR; the layer order is: | |
