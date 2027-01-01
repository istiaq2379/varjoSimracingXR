# IT-14 every setting on the desktop and in the headset (milestone M18)

**Nothing here has been run yet.** Every result below is empty until the driver sends one. The M4 part of IT-14 is in [IT-14-m4-masks-from-rig-json.md](IT-14-m4-masks-from-rig-json.md).

| | |
| --- | --- |
| Interface | IF-08: the front end writes JSON, the layer picks it up (SR-14, SR-19, UR-08) |
| Pass when | A setting changed on the desktop or in the headset shows in the game without a restart, and the other one shows the same value |
| Checklist | integration-tester, written 2027-01-01 against branch `frontend-dev/m18-editor` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 40 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M18.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | Change a mask's size under All settings and save | It changes in the game within a second | |
| 2 | Change the same value in the headset menu | It changes in the game; the window shows the new value | |
| 3 | Fit another wheel in the menu, and switch a mask off and on in both places | The masks follow; both places agree | |
| 4 | Type a negative size | The field is named and Save stays grey | |
| 5 | Export the wheel, delete it, import it | The same mask, and the same rim measurement | |
| 6 | Measure the rim badly on the bench, then undo | The old mask and measurement are back; pressed again, the bad one is | |
| 7 | 10 minutes of driving with the menu opened a few times | No stutter; `result=PASS` | |
