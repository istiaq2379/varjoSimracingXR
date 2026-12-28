# Phase 4: Advanced tracking and release

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 10: Button box, footwell and front end**

- [ ] Button box detection over HID, with its mask lit on a press
- [ ] Legs and pedals mask geometry
- [ ] ConfigEditor forms from the schemas, and HeadsetMenu on a quad layer with the same forms
- [ ] Desktop and headset save paths; changes take effect as the Configuration table in [architecture.md](architecture.md) says
- [ ] Tests: UT-22
- [ ] Run IT-12 and IT-14

**Step 11: Release and acceptance**

- [ ] Run the remaining system tests, then the acceptance tests after full races
- [ ] Check every stakeholder requirement against its traceability row
- [ ] Produce the CPU, GPU, memory and frame-timing report
- [ ] Confirm licenses and reuse rights, the installer, signing and uninstall
- [ ] Archive the commit, Varjo Base version, CSV and evidence clips for every gate, and the PDBs for every release

**Milestone M8c: map buttons to actions (doesn't block G4)**

This is M8c in the [milestone plan](https://claude.ai/artifact/VWuCcufkxmBvi7HsaJHzMb), which sets when it runs.

Builds on the recenter key made for use in the game (Ctrl+Alt+Home, heard by the launcher and set in launcher.json).

- [ ] ButtonMapping: a list of named actions (recenter, all masks, each mask on or off, peek, next wheel profile, and take a screenshot), kept separate from the inputs that trigger them
- [ ] Keyboard keys first, with the recenter key moved from launcher.json to input.json and old files still loading; then wheel buttons (DirectInput) and button box buttons (HID)
- [ ] Mapping page in ConfigEditor: press an input to assign it, with a warning when it is already used
- [ ] Actions reach the layer the way the recenter key does; nothing reads inputs inside the game process
- [ ] Screenshot action: first check on the rig which route shows the game and the camera picture together (open question in [testing.md](testing.md)), then build that one
- [ ] Tests: UT-37
- [ ] Run IT-17, then AT-14

**G4 gate**

- [ ] ST-01 to ST-10, AT-01 to AT-11, AT-13 and AT-17 pass (AT-12 comes with RaceRoom in M15, and later AC)
- [ ] Every release blocker and open issue is resolved
- [ ] The performance report is within budget, or a budget change is approved

## Tests for this phase

### Unit tests

| ID | Module | Check | Pass when | Status |
| --- | --- | --- | --- | --- |
| UT-22 | ConfigEditor | Build forms from every schema | Every schema field gets a control | Not run |
| UT-37 | ButtonMapping | Later: map a key, a wheel button and a button box button to actions, then feed in presses, an input used twice and an unknown action | Each press triggers its action once; the duplicate and the unknown action are refused with the field named | Not run |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-12 | IF-05 | Press each button on the button box | Its mask lights up | Not run |
| IT-14 | IF-08 | Change a mask size in the desktop editor, then in the headset menu | JSON saved; change visible in the game | Not run |
| IT-17 | IF-11 | Later: map recenter and a mask switch to a key, a wheel button and a button box button, then press each while driving in iRacing; do the same with the screenshot action | Each action happens once; the screenshot is saved on the PC and shows the real hands inside the masks; the game still gets the input; a mapping changed in the editor works without a restart | Not run |

### System tests

| ID | Proves | Scenario | Pass when | Status |
| --- | --- | --- | --- | --- |
| ST-01 | SR-01, SR-05 | 30-min iRacing race with wheel, hand and button box masks | Passthrough only inside masks for the whole race | Not run |
| ST-02 | SR-02 | Touch marked points on the rim and compare with the mask edge | Error ≤ 10 mm | Not run |
| ST-03 | SR-03 | Slow and fast lock-to-lock sweeps | Angle error ≤ 2°, no visible lag | Not run |
| ST-04 | SR-04 | Lean, turn your head, recentre, take the headset off and on | Mask shift ≤ 5 mm | Not run |
| ST-07 | SR-11 | Cover the cameras, hide the marker, stop hand tracking mid-race | Game image never black or frozen | Not run |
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
| AT-06 | Works in iRacing, LMU, ACE and WRC | Not run |
| AT-07 | One bench calibration serves every game | Not run |
| AT-08 | Button box visible when you look at it | Not run |
| AT-09 | SimHub and Crew Chief run as usual, no extra steps | Not run |
| AT-10 | Installer and per-game switch work | Not run |
| AT-11 | Legs and pedals visible in the footwell | Not run |
| AT-12 | Works in RaceRoom with DXVK (M15); later in AC | Not run |
| AT-13 | A change in a JSON file took effect without a rebuild | Not run |
| AT-14 | Later: my own choice of keys and buttons triggers recenter, the mask switches and a screenshot while racing | Not run |
| AT-16 | I loaded a picture of my wheel and of my button box, and each mask landed on the real one | Not run |
| AT-17 | I set up my rig once; on later days I only started the game, and the masks were right without setting anything up | Not run |
