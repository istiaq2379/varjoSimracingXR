# Phase 2: Build the trusted bench

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 4: Configuration and pipeline wiring**

- [ ] ConfigStore and ConfigLoader finished, with schema checks
- [ ] All six JSON files and their schemas
- [ ] C++ config structs generated from the schemas
- [x] Pipeline registry that builds only the components pipeline.json names

**Step 5: Wheel calibration and kinematics**

- [ ] WheelInput, WheelCalibration and RigKinematics, with the calibrated rotation range applied to the steering angle
- [ ] MaskGeometry inflation in rig space
- [ ] Calibration editing by keyboard, pinch and gizmo
- [ ] Tests: UT-04 to UT-10, UT-20

**Step 6: Anchoring and hand masks**

- [ ] Anchoring against stage space or a spatial anchor, with one-key recentring saved
- [ ] First HeadsetMenu, opened with Shift+Down in iRacing ([plan](../plan/m5-locked-to-the-rig-and-menu.md))
- [x] HandMask capsules from the hand joints, with the fallback wheel and hand volume
- [x] PoseFilter on hand poses
- [ ] Tests: UT-11 to UT-13, UT-21, UT-38, UT-39

**Step 7: Bench vertical slice**

- [ ] BenchHost runs the wheel, masks, anchoring and hands with the same subsystems and config as the layer
- [ ] Run IT-04 to IT-07 on the XR-4 rig, saving diagnostics for every run
- [ ] Run UT-01 to UT-12 and UT-18 to UT-21

**G2 gate**

- [ ] UT-01 to UT-12, UT-18 to UT-21 and IT-04 to IT-07 pass
- [ ] The bench produces the trusted rig pose and calibration.json

## Tests for this phase

### Unit tests

| ID | Module | Check | Pass when | Status |
| --- | --- | --- | --- | --- |
| UT-01 | RigConfig | Save, then load every primitive type in rig.json | Config identical | Not run |
| UT-02 | ConfigLoader | Load a file that isn’t valid JSON | Error logged, last good config kept | Pass (7f543f9) |
| UT-03 | ConfigStore | Resolve the config folder from two working directories | Same absolute path | Not run |
| UT-04 | RigKinematics | Derive the hub axis from a rim tilted −0.35 rad | Axis within 0.1° of the rim normal | Pass (044a7bd) |
| UT-05 | RigKinematics | Move the rim 50 mm | Hub centre moves 50 mm with it | Pass (044a7bd) |
| UT-06 | RigKinematics | Steering −1, 0, 1 with a 900° range | −450°, 0°, 450° about the hub axis | Pass (044a7bd) |
| UT-07 | WheelInput | Raw axis at min, centre, max and out of range | −1, 0, 1, clamped | Pass (044a7bd) |
| UT-08 | MaskGeometry | Inflate a box and a cylinder by 10 mm | Closed mesh, sizes grow 20 mm, no gaps at edges | Not run |
| UT-09 | Calibration | Pinch a rim point with the wheel turned 90°; move, turn and resize by keys, handles and both hands | Rim is grabbed; a turning mask is grabbed where it is drawn; a handle changes one direction only; rig.json is saved by itself and a change made elsewhere is kept | Not run |
| UT-10 | Calibration | Check the key map in input.json | No key bound to two actions; a file that does is refused with both actions named | Not run |
| UT-43 | RigProfiles | Add, copy, rename, swap and remove rigs, wheels, button boxes and own masks | Every result is a rig.json the layer accepts; a change that can't be made leaves it as it was; a copied wheel keeps its rim measurement | Not run |
| UT-37 | ButtonMapping | Press, hold and release mapped keys and buttons with fake devices; map one input twice, or a key already in use; unplug a controller; learn a button | One action per press, none for a held or already pressed input; a repeated input is refused by name; keys count only with a game in front; a changed mapping works at once | Not run |
| UT-44 | LaunchProfile | Start a fake game with a rig, wheel, button box and masks named by id, name or last word; name ones that aren't there; damage rig.json; a dry run | The choice is saved and the game starts; an unknown or ambiguous name, a damaged file or a dry run writes nothing | Not run |
| UT-11 | Anchoring | Shift local space the way a recentre does | Rig world pose unchanged | Pass |
| UT-12 | Anchoring | Press the centre key, save, reload | Same rig pose within 0.1 mm; a damaged file is refused | Pass |
| UT-13 | HandMask | 26 valid joints, then all joints invalid | Capsules, then the fallback volume | Not run |
| UT-18 | ConfigLoader | Load a file that breaks its schema | Refused; the error names the field | Not run |
| UT-19 | Pipeline | pipeline.json with one known and one unknown component | Known one built; load fails naming the unknown one | Not run |
| UT-20 | WheelCalibration | Fit 12 rim points with 1 mm noise | Centre within 1 mm, axis within 0.2° | Pass (044a7bd) |
| UT-48 | PartDetector and its training tools (M7b) | Give it a fake model's output, no model and a failing one on made-up pictures; read the settings; put a size into the masks; prepare labelled pictures | Each part once at its place, the outline search when the model gives nothing, sizes changed and places kept, every picture in one half and each part in both | Pass on the Mac |
| UT-21 | PoseFilter | Still pose with jitter, then a fast move | Jitter cut at rest; lag under 1 frame at speed | Not run |
| UT-38 | HeadsetPanel | Open, update and close the menu, then stop the launcher, keep the texture busy, and have the runtime refuse the frame | Quad added only while open; the game's frame always goes down; masks unaffected | Pass |
| UT-45 | DesktopPanel | Read good and refused `desktopPanel` sections; switch the desktop on and off, with the menu over it, a lost capture and a texture that fails; every kind of mouse pointer | Drawn at its pace, only when it changed, and never an old desktop; each failure named; off captures nothing | Passed on a Mac stand-in; Windows CI pending |
| UT-39 | HeadsetMenu | Read good and refused `headsetMenu` sections; press each key with the menu open and closed | A key without Ctrl, Alt or Win accepted here only; the Down of Shift+Down doesn't move the selection; keys other than the menu key do nothing while it is closed; each press does one thing | Pass |
| UT-42 | WheelReader | Choose a wheel, turn it lock to lock, unplug it and plug it in again; save the settings, also over a broken file | The layer gets the angle, and the last one while the wheel is gone; a broken file is never written over | Pass (044a7bd) |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-04 | IF-03 | Bench, wheel turned lock to lock | Mask rim stays on the real rim | Not run |
| IT-05 | IF-04 | Centre key pressed, then recentre in Varjo Base | Mask doesn’t move | Not run |
| IT-06 | IF-02 | Hands on and off the wheel, on the bench and in iRacing | Capsules follow the hands; fallback volume when tracking drops | Not run |
| IT-07 | IF-06 | Calibrate on the bench, then start iRacing | Same mask placement in the game | Not run |
| IT-18 | IF-12 | In an iRacing test session, open the menu with Shift+Down, switch a mask, recenter, move one mask and then all of them, then close it; type in chat; check that the menu key does nothing in the game; close the launcher with the menu open | Each action shows in the headset; the other masks stay put when one is moved; the game doesn't react to the menu key; frame budget held; the game carries on when the launcher stops | Not run |
