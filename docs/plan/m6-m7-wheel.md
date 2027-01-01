# Plan: M6 wheel rim, M7 wheel follows steering, M7b mask from a picture

Base: the M5 branch. M6 is on `varjo-xr4-integration-dev/m6-wheel-rim`, M7 on top of it. Nothing here has run on the rig: every step ends in unit tests, and the headset steps are collected in `tests/integration/`.

Serves SR-01, SR-02, SR-03, SR-07, SR-10, SR-11, SR-14, SR-20; IF-02, IF-03, IF-06, IF-08, IF-13; UT-01, UT-04 to UT-08, UT-14, UT-15, UT-18, UT-20, UT-40; IT-04, IT-07, IT-19.

## Decisions

- **One place for the rim.** The layer draws the rim from `rig.json` (a torus of the active wheel), as it does since M4. The calibration writes its result there, so the M5 menu can still move it. `calibration.json` keeps what was measured and how well it fitted.
- **The hub follows the rim.** Its centre and axis come from the active wheel's first torus mask, switched on or off. The axis is the torus's local +Y, flipped if needed so it points away from the driver (rig z < 0). A positive steering angle is right-handed about it: clockwise as the driver sees it, steering right.
- **The same rig space on the bench and in the game.** The bench uses the centre in `rig-anchor.json` (STAGE, M5). Without one, or without STAGE, rim calibration doesn't start and the bench says to press the centre key in iRacing first.
- **The wheel is read outside the game.** The launcher reads DirectInput and shares the angle; no input code runs in the game process. If the launcher stops, the masks keep the last angle.
- **No Eigen.** The fits are 3x3 and 6x6; a small solver in `src/detection` avoids a dependency.

## M6

### D1. Rim fit (model-algorithm-dev, `src/detection/WheelCalibration/`, UT-20)

`WheelCalibration.h`, namespace `srxr::detection`, double inside, never throws:

```cpp
struct RimFitLimits { std::size_t minPoints; double maxRmsM; double minRadiusM; double maxRadiusM; double minArcDeg; };
struct RimFit { Vec3 center; Vec3 axis; float radiusM; double rmsM; double maxErrorM; std::size_t points; double arcDeg; };
// axis: unit, away from the driver (z < 0). nullopt with the cause in error.
std::optional<RimFit> fitRim(const std::vector<Vec3>& pointsInRig, const RimFitLimits&, std::string& error);
// The torus pose: +Y along -axis (towards the driver), local +X as level as possible.
Pose rimPose(const RimFit&);

struct RimSamplerSettings { float holdSeconds; float holdRadiusM; float minSpacingM; std::size_t maxPoints; };
class RimSampler {  // turns a tracked fingertip position into rim points
  // One tracked position per frame, nullopt while untracked. True when a point was added:
  // the hand was still for holdSeconds within holdRadiusM, and the mean of that time is at
  // least minSpacingM from every earlier point.
  bool update(std::optional<Vec3> positionInRig, double timeSeconds);
  bool addNow();   // adds the latest tracked position whatever the hold time
  bool undo(); void clear();
  const std::vector<Vec3>& points() const;
};
```

Plane fit, circle fit, then least-squares refinement of centre, axis and radius on the 3D distance to the circle.

### D2. Files (frontend-dev, `src/config`, `schemas`, `config`; UT-01, UT-18)

`calibration.json`, with schema and built-in default, through ConfigLoader:

```json
{ "version": 1,
  "capture": { "hold_s": 0.6, "hold_radius_m": 0.006, "min_spacing_m": 0.04, "max_points": 48,
               "min_points": 8, "max_rms_m": 0.006, "min_radius_m": 0.1, "max_radius_m": 0.25, "min_arc_deg": 200 },
  "wheels": [ { "rig": "rig_a", "wheel": "wheel_1", "mask": "rim", "hub_center_m": [0,0,0], "hub_axis": [0,0,-1],
                "rim_radius_m": 0.15, "rms_m": 0.002, "max_error_m": 0.004, "points": 12 } ] }
```

One entry per rig and wheel; the default has none. New `src/config/RimCalibration/RimCalibration.h`, namespace `srxr::config`: the structs, `loadCalibration(ConfigLoader&)`, `calibrationToJson`, and

```cpp
// Puts the fit into the active wheel's first torus mask (made, id "rim", when it has none)
// and switches that mask on; grip thickness, margin and segments stay. Replaces that
// wheel's entry in calibration. False with the cause (no active wheel, or the result
// breaks rig.json's checks), both unchanged.
bool applyRimFit(RigConfig& rig, CalibrationConfig& calibration, const detection::RimFit& fit, std::string& error);
```

Also in `rig.json`: an optional `outline` per rig, `{ "width_m": 0.004, "color": [0.1, 1.0, 0.4] }`; `ActiveMasks` carries it (the built-in values when it is missing).

### D3. Outline view (varjo-xr4-integration-dev, `src/varjo`; UT-14, UT-15)

`mask-switches.cfg` gets `outline = on | off`, off when missing. On: each mask gets a coloured line of `width_m` around its edge, to check the fit. The mesh gets one more shell per mask, inflated by `width_m`, as the last index section (`lineIndexCount`). The renderer draws it first, colour and alpha 1, and then cuts the cores as now, so only the band outside each mask stays coloured. Soft rings are left out while it is on. Off costs nothing per frame.

### D4. Outline switch (frontend-dev, launcher and headset menu; UT-39)

A "Show outlines" line in the headset menu after the three mask switches, and a checkbox in the launcher. Both write the key above; every writer keeps the other keys.

### D5. Rim calibration on the bench (varjo-xr4-integration-dev, `varjo-openxr`)

Needs `--use-hands`. `o` starts or cancels; hold the rim between thumb and index finger and keep still: the middle between the two tips becomes a point (`p` adds one at once, `u` takes the last back, Enter fits and saves). Points and the fitted ring are drawn over passthrough. The console shows points, arc, RMS and the largest error. Saving writes `rig.json` and `calibration.json` in the config folder, each replaced in one step; a refused fit writes nothing.

## M7

### E1. Kinematics and axis (model-algorithm-dev, UT-04 to UT-07)

`RigKinematics/`: `hubFromRim(const Torus&)` to centre and axis, `steeringAngle(normalised, rangeDeg, sign)`, `wheelTurn(hub, angleRad)`: the rigid transform in rig space that turns about the hub. `WheelInput/WheelAxis`: raw value to -1..1 from min, centre and max, clamped.

### E2. Files (frontend-dev, UT-01, UT-18)

`rig.json`: optional `turns_with_wheel` on a wheel's mask (missing: false); refused on other masks; `ActiveMasks` carries it per mask and the hub. `calibration.json`: `default_rotation_range_deg` (900) and an optional `rotation_range_deg` per wheel. `input.json`: `wheel: { "device": null, "axis": "x", "invert": false, "poll_ms": 2 }`; null takes the first wheel found.

### E3. Sharing the angle (varjo-xr4-integration-dev, `src/varjo/WheelShare/`, UT-15)

A versioned block of shared memory for this user, as IF-12's. The angle in radians and the time it was read are one 64-bit number, so neither side needs a lock or waits. The reader treats it as untrusted (finite, within +-20 rad) and keeps the last good angle.

### E4. Turning masks (varjo-xr4-integration-dev, UT-14, UT-15)

The turning masks' vertices are the last of the mesh, and the vertex shader picks between two matrices by the vertex number, so no further vertex data is needed. The angle is read once per frame, where the rig centre is latched. No mesh upload while steering.

### E5. Reading the wheel (frontend-dev, launcher)

DirectInput 8, background and non-exclusive, so iRacing keeps the wheel and its force feedback. A panel shows the device, the live angle and the steering range. The range must match the one set for the wheel.

## M7b

The camera picture needs the rig first: whether the Legacy license covers Varjo's camera stream, and whether it is sharp enough. Until then only the parts that take pictures as input can be built, and they are tested on made-up pictures.

### F1. OutlineFinder (model-algorithm-dev, `src/detection/OutlineFinder/`, UT-40)

Of the ways listed in phase 2 this is the one without a trained model, so there is nothing to license or ship. It is our own code, without OpenCV.

- `outlineFromPicture`: the part's outer edge from a cut-out picture or one on a plain background, at its real width, which the person measures.
- `findPart`: tries every place around where the mask is now, in both eyes' pictures at once, and moves the best ones onto the nearest edges. Reports "not found" when too little of the outline lies on an edge, and "not sure" when it fits in two places.
- `boxMask`, `ringMask`: the box or ring for the found part, refused when its edge is more than 10 mm off the outline. A GT wheel that isn't round fits neither well, so it may need a mask shape of its own. Decide that after the rig check.

### F2. Saving it (frontend-dev, `applyFoundRing`, `applyFoundBox`, UT-01)

Into the fitted wheel's or button box's mask in rig.json, switched on.

### F3. After the rig check

The camera stream (IF-13), loading a picture, the search settings in a schema, and the button that starts it on the bench. Compare the finder on recorded pictures first. If it isn't good enough there, try the models listed in phase 2.
