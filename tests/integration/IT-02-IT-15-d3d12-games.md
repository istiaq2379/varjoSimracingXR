# IT-02 and IT-15 in Assetto Corsa EVO and EA Sports WRC (milestone M14)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| Interface | IF-01, IF-10: the layer in D3D12 games (SR-01, SR-09) |
| Pass when | Each game accepts the layer, and its masks and menu are as in iRacing, within the budgets |
| Checklist | integration-tester, written 2027-01-01 against branch `varjo-xr4-integration-dev/m14-d3d12` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 90 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M14. EA Sports WRC ships switched off, because players report that its anti-cheat closes the game with another OpenXR layer loaded. It is only tried if the driver decides to, and a refusal is never worked around.

| # | Check | Pass when | AC EVO | WRC |
| --- | --- | --- | --- | --- |
| 1 | File name in Task Manager | As in games.json; else: | | |
| 2 | `passthrough`, one lap | The game starts and the log names it | | |
| 3 | `mask`, 10 minutes | The log says `Masking armed: D3D12 session`; masks as in iRacing | | |
| 4 | Edges, both eyes | No flicker, no shift | | |
| 5 | Recenter and headset menu | Both work | | |
| 6 | Diagnostics, 10 minutes each way | `result=PASS`; memory and frame times beside `passthrough`: | | |
| 7 | IT-15: the Khronos validation layer after ours | No error from SimRacingXR | | |
