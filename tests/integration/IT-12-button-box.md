# IT-12 button box and footwell (milestone M17, with AT-08 and AT-11)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| Interface | IF-05: a press lights the button's mask (UR-08); legs and pedals masks (UR-11, SR-01) |
| Pass when | Each button lights its own mask and no other, the game still gets the press, and the footwell shows |
| Checklist | integration-tester, written 2027-01-01 against branch `model-algorithm-dev/m17-button-box` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 45 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M17. A lit mask shows only the real world; it has no colour of its own, so it needs a real world blend below 100 % the rest of the time.

| # | Check | Pass when | Result |
| --- | --- | --- | --- |
| 1 | Learn a button in the launcher | Its name and number show; rig.json has the mask's `button` | |
| 2 | Press each button in iRacing | Only its own mask turns clear; the game gets the press | |
| 3 | Hold for 5 s, then a quick tap | Clear until released; the tap is seen | |
| 4 | Close the launcher while holding | Back to normal within about 2 s; the game runs on | |
| 5 | Legs and pedals masks | Feet and pedals show; the masks go off and on | |
| 6 | Second button box, if there is one | Its own masks are used | |
| 7 | 10 minutes of driving with many presses | No stutter; `result=PASS`; frame times and memory: | |
