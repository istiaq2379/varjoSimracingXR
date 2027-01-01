# AT-10 and ST-09: the installer, and Assetto Corsa (milestone M16)

**Nothing here has been run on the rig yet.** Every result below is empty until the driver sends one. CI installs and uninstalls each build on a clean Windows machine without a headset.

| | |
| --- | --- |
| Requirements | SR-12, SR-09, SR-10 |
| Pass when | One installer puts everything in place, the games work, and uninstalling leaves only the settings |
| Checklist | integration-tester, written 2027-01-01 against branch `openxr-integration-dev/m16-installer` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 60 minutes, and 30 more for Assetto Corsa |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M16.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | Install | No admin prompt; Start menu entry; layer light green | |
| 2 | Settings | Rigs, wheels and masks as before | |
| 3 | Install again | Nothing changes; one entry in the installed apps | |
| 4 | ST-09: iRacing, LMU, AC EVO (and WRC if the driver allows it), 10 minutes each with SimHub and Crew Chief | Masks as before, no conflict | |
| 5 | Install or uninstall while a game runs | Refused with a clear message | |
| 6 | Uninstall | Games start without masks or errors; only the settings folder is left | |
| 7 | IT-11: Assetto Corsa through OpenComposite, 10 minutes | The log says `Game: Assetto Corsa`; masks as in iRacing | |
