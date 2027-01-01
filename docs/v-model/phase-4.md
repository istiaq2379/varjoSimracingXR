# Phase 4: Advanced tracking and release

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 10: Button box, footwell and front end**

- [x] Button box detection over HID, with its mask lit on a press: a mask's `button` in rig.json; the launcher looks at the button through DirectInput and the layer shows that mask as the real world only while it is held (M17, IF-05, UT-15, UT-35, UT-37). Not run on the rig
- [x] Legs and pedals mask geometry: two boxes in the built-in rig, off until **Show legs and pedals** in the launcher (M17, UT-43). They don't follow the legs, since the XR-4 doesn't track them. Not run on the rig
- [x] ConfigEditor forms from the schemas, and the M5 HeadsetMenu grown to the same forms: **All settings** in the launcher and four lines in the headset menu, for all seven files (M18, UT-22). In the headset, texts and settings that aren't in the file yet can't be changed. Not run on the rig
- [x] Export and import of a wheel or button box, and undo of the last rim measurement (M18, UT-20, UT-43, UT-46). Not run on the rig
- [x] Desktop and headset save paths (M18); changes take effect as the Configuration table in [architecture.md](architecture.md) says
- [x] Tests: UT-22 and UT-46, on the Mac with a stand-in for GoogleTest
- [ ] Run IT-12 and IT-14

**Step 11: Release and acceptance**

- [ ] Run the remaining system tests, then the acceptance tests after full races
- [x] Checklists for the whole of G4, with each requirement beside its test: [G4-release.md](../../tests/integration/G4-release.md) (M19)
- [ ] Check every stakeholder requirement against its traceability row, when the tests have run
- [ ] Produce the CPU, GPU, memory and frame-timing report
- [x] List the licenses, and ship them with the installer: [THIRD-PARTY.md](../../THIRD-PARTY.md) (M19)
- [ ] Confirm the reuse rights for the Varjo example in the bench, a license of our own, and signing
- [ ] Archive the commit, Varjo Base version, CSV and evidence clips for every gate, and the PDBs for every release

**G4 gate**

- [ ] ST-01 to ST-10 and AT-01 to AT-13 pass
- [ ] Every release blocker and open issue is resolved
- [ ] The performance report is within budget, or a budget change is approved

## Tests for this phase

### Unit tests

| ID | Module | Check | Pass when | Status |
| --- | --- | --- | --- | --- |
| UT-22 | ConfigEditor | Build forms from every schema | Every schema field gets a control; a wrong value is named and not saved | Pass on the Mac (M18) |
| UT-46 | DeviceFile | Export a wheel or button box and read it back; restore it | The same device and measurement; nothing else changes; another file is refused with the reason | Pass on the Mac (M18) |
| UT-33 | CrashReporter | Real faults in our work, below it and unhandled; the record, the names, how many are kept; the layer after a fault | One record and dump; our fault becomes an exception and every later call passes through; a fault below us is left alone; the oldest crashes go | Portable part: pass on the Mac (M19). Windows part: see the Windows check |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-12 | IF-05 | Press each button on the button box | Its mask lights up | Not run |
| IT-14 | IF-08 | Change a mask size in the desktop editor, then in the headset menu | JSON saved; change visible in the game | Not run |

### System tests

| ID | Proves | Scenario | Pass when | Status |
| --- | --- | --- | --- | --- |
| ST-01 | SR-01, SR-05 | 30-min iRacing race with wheel, hand and button box masks | Passthrough only inside masks for the whole race | Not run |
| ST-02 | SR-02 | Touch marked points on the rim and compare with the mask edge | Error ≤ 10 mm | Not run |
| ST-03 | SR-03 | Slow and fast lock-to-lock sweeps | Angle error ≤ 2°, no visible lag | Not run |
| ST-04 | SR-04 | Lean, turn your head, recentre, take the headset off and on | Mask shift ≤ 5 mm | Not run |
| ST-07 | SR-11 | Cover the cameras, stop hand tracking mid-race | Game image never black or frozen | Not run |
| ST-08 | SR-06 | Full session with every feature in use | No Varjo Base license notification | Not run |
| ST-10 | SR-16 | Test build of the layer with a fault trigger: fault inside a hook in iRacing, then crash the bench, then repeat past the dump cap | One dump and record per crash; each dump symbolises against the release PDBs to the faulting function; after the hook fault the game keeps running with its frame passed through; the game's own crash handling is unchanged; dumps stay at the cap; nothing sent over the network | Not run |

### Acceptance tests

| ID | You confirm after a race | Status |
| --- | --- | --- |
| AT-01 | Hands visible on the wheel all race | Not run |
| AT-02 | Wheel rim visible and turning with you | Not run |
| AT-03 | One press of the centre key holds for the whole session | Not run |
| AT-04 | No license notification in normal use | Not run |
| AT-05 | iRacing feels as smooth as without the tool | Not run |
| AT-06 | Works in iRacing, LMU and ACE | Not run |
| AT-07 | One bench calibration serves every game | Not run |
| AT-08 | Button box visible when you look at it | Not run |
| AT-09 | SimHub and Crew Chief run as usual, no extra steps | Not run |
| AT-10 | Installer and per-game switch work | Not run |
| AT-11 | Legs and pedals visible in the footwell | Not run |
| AT-12 | Works in AC and RaceRoom | Not run |
| AT-13 | A change in a JSON file took effect without a rebuild | Not run |
| AT-15 | Pressing the menu key while driving opened SimRacingXR's menu in the headset, a change made there took effect, and the key closed it again | Not run |
