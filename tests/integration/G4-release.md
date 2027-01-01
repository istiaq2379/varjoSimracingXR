# G4: the release (milestone M19)

**Nothing on the rig has been run yet.** One list of everything that gate G4 asks for, and where its steps are. Written by integration-tester on 2027-01-01 against branch `diagnostics-dev/m19-release`. Run all of it with one installed version, and write its commit here: ____

## System tests

| ID | Requirement | Steps in | Pass when | Result |
| --- | --- | --- | --- | --- |
| ST-01 | SR-01, SR-05 | [Full race](IT-08-ST-07-full-race.md) | The real world shows only inside the masks for 30 minutes | |
| ST-02 | SR-02 | Test guide, M19 | The mask's edge is within 10 mm of the rim at 8 points | |
| ST-03 | SR-03 | Test guide, M19 | The mask's angle is within 2° of the wheel's, and it doesn't trail in a fast turn | |
| ST-04 | SR-04 | Test guide, M19 | The masks move by 5 mm or less | |
| ST-05 | SR-07 | [Numbers](IT-09-numbers.md) | CPU ≤ 0.3 ms, GPU ≤ 0.5 ms, no more missed frames than without masks | |
| ST-06 | SR-08 | [Numbers](IT-09-numbers.md) | Memory within budget, and flat for 60 minutes | |
| ST-07 | SR-11 | [Full race](IT-08-ST-07-full-race.md) | Never a black or frozen picture | |
| ST-08 | SR-06 | Test guide, M19 | No licence message from Varjo Base in a full session with everything on | |
| ST-09 | SR-09 | [Installer and games](AT-10-ST-09-installer.md) | The masks work in each game | |
| ST-10 | SR-16 | [Crash reports](ST-10-crash-reports.md) | Its eight checks pass | |

## Acceptance tests

The driver decides these, after the system tests.

| ID | The driver agrees that | Result |
| --- | --- | --- |
| AT-01 | My hands are visible on the wheel for the whole race | |
| AT-02 | The rim is visible and turns with me | |
| AT-03 | One press of the centre key holds for the whole session | |
| AT-04 | No licence message came up | |
| AT-05 | iRacing is as smooth as without SimRacingXR | |
| AT-06 | It works in iRacing, Le Mans Ultimate and Assetto Corsa EVO | |
| AT-07 | One calibration on the bench serves every game | |
| AT-08 | The button box is visible when I look at it | |
| AT-09 | SimHub and Crew Chief run as usual | |
| AT-10 | The installer and the switch for each game work | |
| AT-11 | My legs and the pedals are visible | |
| AT-12 | It works in Assetto Corsa and RaceRoom | |
| AT-13 | A change in a JSON file took effect without a new build | |
| AT-15 | The menu key opened the menu in the headset while driving, a change took effect, and the key closed it | |

## Is every requirement in this list?

Every requirement in [requirements.md](../../docs/v-model/requirements.md) has a test above, except these four, which integration tests prove:

| Requirement | Proved by | Result |
| --- | --- | --- |
| SR-10 | [IT-07](IT-04-IT-07-wheel-rim-and-steering.md) | |
| SR-13 | [IT-08](IT-08-ST-07-full-race.md) | |
| SR-14, SR-19 | [IT-13](IT-13-pipeline.md), [IT-14](IT-14-m18-every-setting.md), [IT-18](IT-05-IT-18-rig-centre-and-headset-menu.md) | |

## Still open before a release

| What | Who |
| --- | --- |
| SR-15 asks for counters for each hooked function (UT-32), a time for each frame and Tracy. None of them is built; IT-16 can only test the log, the CSV and the switch | Build it, or take it out of the requirement |
| The installer isn't signed, so Windows warns about it. Signing needs a certificate | The driver decides |
| The Varjo licence of the example that the bench is built on: whether the bench may go to other people under it | The driver decides; [the list](../../THIRD-PARTY.md) |
| SimRacingXR has no licence of its own | The driver decides |
| Main's newest commits aren't in these branches, and no branch has been reviewed or merged | The driver |
| A Varjo Base version, the CSVs and clips of every gate, and `simracingxr-symbols` of the released build, kept together | integration-tester, after the runs |
