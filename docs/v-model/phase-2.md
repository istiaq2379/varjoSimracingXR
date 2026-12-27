# Phase 2: Build the trusted bench

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 4: Configuration and pipeline wiring**

- [ ] ConfigStore and ConfigLoader finished, with schema checks
- [ ] All six JSON files and their schemas
- [ ] C++ config structs generated from the schemas
- [ ] Pipeline registry that builds only the components pipeline.json names

**Step 5: Wheel calibration and kinematics**

- [ ] WheelInput, WheelCalibration and RigKinematics, with the calibrated rotation range applied to the steering angle
- [ ] MaskGeometry inflation in rig space
- [ ] Calibration editing by keyboard, pinch and gizmo
- [ ] Tests: UT-04 to UT-10, UT-20

**Step 6: Anchoring and hand masks**

- [ ] Anchoring against a Varjo marker, spatial anchor or stage space, with one-key recentring saved
- [ ] HandMask capsules from the hand joints, with the fallback wheel and hand volume
- [ ] PoseFilter on marker and hand poses
- [ ] Tests: UT-11 to UT-13, UT-21

**Milestone M7b: wheel and button box found from a picture (after step 5; doesn't block G2)**

Risk: nothing here has been tried. Varjo lists the camera stream as a Varjo Base Pro feature.

- [ ] First, on the rig: check that the native SDK gives the camera picture under the Legacy license (SR-06), and that it is sharp enough to place a mask
- [ ] Choose how to find the part. No model for a wheel or button box exists yet: the repo has none, and the only models tried so far (in a trial outside git) outline a person. Compare on the same recorded pictures, on the PC only, before writing OutlineFinder:
  - No model: match the loaded picture's outline and features to the camera picture with OpenCV. Weak spots to test: a plain black rim, and a picture from another angle
  - [OWLv2](https://huggingface.co/google/owlv2-base-patch16) (Apache 2.0): takes an example picture and gives a box around the part, so the outline still has to be fitted inside it
  - [SAM 3](https://github.com/facebookresearch/sam3) (Meta's own SAM License, to read first): gives an outline from words, points or a box
  - Speed matters little, since it runs once in setup. The code and the model both need a license that allows shipping
- [ ] OutlineFinder: outline from the loaded picture, then the same part found in the camera picture; the person's pictures stay on the PC, never in the repo
- [ ] Save the result as a static mask; line up by hand on the bench when it isn't found or is off
- [ ] Tests: UT-40
- [ ] Run IT-19, then AT-16

**Milestone M8b: the setup phase (after M5, M7b and M8)**

One guided setup in the desktop app, run once per rig and again only when something changes (UR-17, SR-21). It adds no new way to place a mask: it leads through the parts other milestones build, and saves after each step.

| Setup step | Built in | Saved in |
| --- | --- | --- |
| 1. Pick or name the rig, the wheel and the button box | M4, M8b | rig.json |
| 2. Sit as you drive and press the centre key | M5 | rig-anchor.json, written by the layer |
| 3. Calibrate the rim and the steering range | M6, M7 | calibration.json |
| 4. Place the wheel and button box masks from a picture, or by hand | M7b, M8 | rig.json |
| 5. Check every mask against the real part in the headset | M6 outline view | nothing |
| 6. Pick the games, and switch masking on | M8d | games.json, and the layer's mode |

What exists on the M4 and M5 branches, checked on Dec 27, 2026: rig.json already holds each mask's position (metres), rotation (degrees) and size, measured from the rig centre, and the layer loads it at game start. The mask switches and the layer's mode are saved too. Missing:

- [ ] The centre isn't saved across game starts yet. M5 adds it; whether the room position survives a PC or headset restart is unproven (IT-05). If it doesn't, one press of the centre key per session stays necessary, and SR-21 isn't met until that is solved
- [ ] SetupGuide: the steps above, and a check that says for each saved part: ready, missing, refused or not trusted
- [ ] The layer's mode moves from test-mask.cfg, a test file, to a setting the setup writes
- [ ] The layer loads the last used rig, wheel and button box with no question; with a part missing, the others still work and one message names it
- [ ] Tests: UT-41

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
| UT-02 | ConfigLoader | Load a file that isn’t valid JSON | Error logged, last good config kept | Not run |
| UT-03 | ConfigStore | Resolve the config folder from two working directories | Same absolute path | Not run |
| UT-04 | RigKinematics | Derive the hub axis from a rim tilted −0.35 rad | Axis within 0.1° of the rim normal | Not run |
| UT-05 | RigKinematics | Move the rim 50 mm | Hub centre moves 50 mm with it | Not run |
| UT-06 | RigKinematics | Steering −1, 0, 1 with a 900° range | −450°, 0°, 450° about the hub axis | Not run |
| UT-07 | WheelInput | Raw axis at min, centre, max and out of range | −1, 0, 1, clamped | Not run |
| UT-08 | MaskGeometry | Inflate a box and a cylinder by 10 mm | Closed mesh, sizes grow 20 mm, no gaps at edges | Not run |
| UT-09 | Calibration | Pinch a rim point with the wheel turned 90° | Rim is grabbed | Not run |
| UT-10 | Calibration | Check the key map in input.json | No key bound to two actions | Not run |
| UT-11 | Anchoring | Shift local space the way a recentre does | Rig world pose unchanged | Not run |
| UT-12 | Anchoring | Press the centre key, save, reload | Same rig pose within 0.1 mm | Not run |
| UT-13 | HandMask | 26 valid joints, then all joints invalid | Capsules, then the fallback volume | Not run |
| UT-18 | ConfigLoader | Load a file that breaks its schema | Refused; the error names the field | Not run |
| UT-19 | Pipeline | pipeline.json with one known and one unknown component | Known one built; load fails naming the unknown one | Not run |
| UT-20 | WheelCalibration | Fit 12 rim points with 1 mm noise | Centre within 1 mm, axis within 0.2° | Not run |
| UT-21 | PoseFilter | Still pose with jitter, then a fast move | Jitter cut at rest; lag under 1 frame at speed | Not run |
| UT-40 | OutlineFinder | Take the outline from a test picture, find it in made-up camera pictures at known positions, then in one without the part | Placed within 10 mm of the known position; the picture without the part is reported as not found | Not run |
| UT-41 | SetupGuide | Check a complete set of saved files, then the same set with each file missing, damaged or without its active wheel | Complete set: ready, with nothing to ask; otherwise only the affected part is named and the rest stays ready | Not run |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-04 | IF-03 | Bench, wheel turned lock to lock | Mask rim stays on the real rim | Not run |
| IT-05 | IF-04 | Marker on the rig, centre key pressed, then recentre in Varjo Base | Mask doesn’t move | Not run |
| IT-06 | IF-02 | Hands on and off the wheel, on the bench and in iRacing | Capsules follow the hands; fallback volume when tracking drops | Not run |
| IT-07 | IF-06 | Calibrate on the bench, then start iRacing | Same mask placement in the game | Not run |
| IT-19 | IF-13 | On the bench, load a picture of the wheel, then of the button box, and let the app find each one; then start iRacing | Each mask edge within 10 mm of the real part; the saved masks load in iRacing with the camera stream closed | Not run |
