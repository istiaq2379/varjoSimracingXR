# IT-06: hands on and off the wheel (milestone M9)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| IT-06 (IF-02) | "Hands on and off the wheel, on the bench and in iRacing. Pass when: capsules follow the hands; fallback volume when tracking drops" |
| Also checks | SR-05, SR-07 (frame time), SR-11 (the game starts and goes on without hand tracking) |
| Status | Not run |
| Checklist | integration-tester, written 2027-01-01 against branch `model-algorithm-dev/m9-hands` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 30 minutes |

The steps for the driver are in [the test guide](../../docs/test-guide.md), M9. The bench doesn't draw hand masks: it has its own hand tracking for the rim and the handles, so this runs in iRacing only.

| # | Step | Pass when | Result |
| --- | --- | --- | --- |
| 1 | Start iRacing in mode mask | It starts; the log says `Hands: tracking both` | |
| 2 | Both hands in front of you, off the wheel | Both show whole, with the forearm cut at the wrist | |
| 3 | Hold still, then reach fast for the shifter | No shaking at rest; the real hand stays inside its hole | |
| 4 | One hand behind your back for 2 s, then back | It stays for about 0.3 s, then the wider ring around the rim; the hand comes back without a flicker | |
| 5 | Drive 5 minutes | `hands left` and `right` are near the frame count in the log | |
| 6 | The same lap with **Show my hands** off | Frame times with and without hands: | |
| 7 | Hand tracking off in Varjo Base, start iRacing | The game starts as before; the wider ring shows | |
| 8 | Mode `off` in the launcher, start iRacing | The game starts; no hands | |

Write down from the log: `hands ... cpu ms mean` and `max`, and `gpu ms mean` with and without hands. Budget: 0.3 ms CPU and 0.5 ms GPU for everything the layer does (SR-07).
