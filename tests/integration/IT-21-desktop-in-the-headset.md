# IT-21: the desktop in the headset (milestone M12b)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| Interface | IF-12: the launcher's panel in the layer, with the desktop in it (SR-19, SR-07) |
| Pass when | The desktop shows and hides with one button, can be read and used, and costs no missed frames |
| Checklist | integration-tester, written 2027-01-01 against branch `varjo-xr4-integration-dev/m12b-desktop-panel` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 15 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M12b. No automatic test captures a real desktop, so steps 1 to 3 are its first run.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | Press the button in iRacing | The main monitor shows, upright, with its own colours | |
| 2 | Move the mouse over text and windows | The pointer shows everywhere, also as a text cursor, and is where it clicks | |
| 3 | Read a web page | Normal text can be read | |
| 4 | Menu over the desktop | The menu shows alone; the desktop comes back | |
| 5 | Lock Windows and unlock it with the panel open | The panel comes back by itself; iRacing goes on | |
| 6 | 5 minutes with and without it | Missed frames and graphics time in the CSV: | |
| 7 | End iRacing with it open | It is off at the next start | |
