# Detection (model-algorithm-dev)

Rig models for SimRacingXR: where the wheel, the hands, the button box and the footwell are, and the mask volumes the integration layer draws (IF-02 to IF-05). Everything here is plain C++17 with no OpenXR, Varjo, D3D or third-party headers, so CI unit-tests it without a headset. Poses come in through IF-02.

Today this folder holds the modules below.

| Module | What it does | Plan IDs |
| --- | --- | --- |
| `Math/RigMath.h` | `Vec3`, `Quat`, `Pose` and the few operations on them (rotate, compose, inverse, axis-angle). Header only. Later modules reuse it | IF-02 |
| `MaskGeometry/` | Box, cylinder and torus primitives; `inflate`; closed meshes for them in a caller-owned `Mesh`; checks (`isClosed`, `signedVolume`, `bounds`) | SR-01, SR-02, IF-02, UT-08; milestones M3, M4, M6 |
| `Anchoring/` | `RigAnchor`: the rig pose held in a room-fixed space, set by the centre key; its text form for rig-anchor.json | SR-04, IF-04, UT-11, UT-12; milestone M5 |
| `HandMask/` | `HandMask`: a capsule along each bone of both hands, a soft edge, and the rim's tube made thicker while a hand isn't tracked. `update` allocates nothing and runs every frame | SR-05, IF-02, UT-13; milestone M9 |
| `GameLight/` | `GameLight`: from the mean colour of the game's picture to the shade over what shows through the masks: how much of each colour stays, smoothed over time, and the one see-through layer that comes closest | SR-23, UT-49; milestone M21 |
| `PoseFilter/` | `PointFilter`: the One Euro filter on a point, steady at rest and quick when it moves | SR-05, UT-21; milestone M9 |
| `WheelCalibration/` | `fitRim`: the rim's centre, axis and radius from points on it, by least squares; `rimPose` for the torus mask; `RimSampler`: points from a tracked hand that holds still on the rim | SR-02, IF-02, UT-20; milestone M6 |
| `RigKinematics/` | The wheel's hub from its rim, the steering angle from the axis and the range, and the turn about the hub. Header only | SR-03, UT-04, UT-05, UT-06; milestone M7 |
| `OutlineFinder/` | A part's outline from a picture of it, where the part is in both eyes' camera pictures, and the box or ring mask for it. Setup only; says so when it isn't found or isn't sure | SR-20, IF-13, UT-40; milestone M7b |
| `WheelInput/` | `WheelAxis`: a raw axis value as -1 to 1. Header only; the launcher reads the device | SR-03, IF-03, UT-07; milestone M7 |

## Build

```
cmake -S src/detection -B build/detection
cmake --build build/detection --config Release
```

It also builds through `add_subdirectory(src/detection)`. Target: `srxr_detection`, a static library. Its public include folders are `Anchoring/`, `Math/`, `MaskGeometry/`, `OutlineFinder/`, `RigKinematics/`, `WheelInput/` and `WheelCalibration/`, so callers write `#include "MaskGeometry.h"`.

## Conventions

- Metres and radians. Right-handed, OpenXR axes: +X right, +Y up, −Z forward.
- `Quat` is stored x, y, z, w and `Pose` is orientation then position, the same order as `XrQuaternionf` and `XrPosef`. A pose maps local to parent: `p = R·local + t`.
- `compose(a, b)` is "b, then a". A primitive's world pose is `compose(rigPose, primitive.pose)`.
- Floats: mesh positions go straight into a vertex buffer.

## MaskGeometry

### Primitives

They match RigConfig's primitives in rig.json.

| Primitive | Fields | Shape in its local space |
| --- | --- | --- |
| `Box` | `pose`, `halfExtents` | Centred, edges along X, Y, Z |
| `Cylinder` | `pose`, `radius`, `halfHeight` | Axis along Y, from −halfHeight to +halfHeight |
| `Torus` | `pose`, `majorRadius`, `minorRadius` | Axis along Y, tube centre circle in the XZ plane (the wheel rim) |

A primitive is valid when its pose is finite with a non-zero quaternion, every size is finite and above 0, and for a torus `minorRadius < majorRadius`.

### Growing a mask

`inflate(primitive, marginM)` grows sizes and radii, never pushes faces out (the plan's design rule):

| Primitive | What grows | Effect of a 10 mm margin |
| --- | --- | --- |
| Box | every half extent + margin | each full size + 20 mm |
| Cylinder | radius + margin, halfHeight + margin | diameter and height + 20 mm |
| Torus | minorRadius + margin | outer diameter + 20 mm, inner diameter − 20 mm, majorRadius unchanged |

A negative margin shrinks. A result that would not be valid is **rejected** (`std::nullopt`), not clamped: a size at or below 0, a torus tube reaching its axis, a non-finite margin, or an invalid input. Clamping would need a floor size, which would be a tunable number in code.

### Meshes

1. At warm-up, sum `boxMeshSize()`, `cylinderMeshSize(n)` and `torusMeshSize(m, k)` for every mask and call `reserve(mesh, total)`.
2. Each frame, `mesh.clear()`, then `appendBox`, `appendCylinder` and `appendTorus` for each mask, with the rig pose as the last argument when the masks live in rig space.

`clear` keeps the capacity and `append*` only push into it, so the per-frame path does not allocate (plan rule; memory-management-dev checks it). Several primitives go into one mesh; each one's indices are offset to its own vertices.

Every mesh is closed and watertight: vertices are shared, each edge belongs to exactly two triangles, once in each direction, and triangles are counter-clockwise seen from outside, so `(b − a) × (c − a)` points out.

| Primitive | Vertices | Indices |
| --- | --- | --- |
| Box | 8 | 36 |
| Cylinder, `n` radial segments | 2n + 2 | 12n |
| Torus, `m` around the axis, `k` around the tube | m·k | 6·m·k |

Segment counts are arguments, at least 3 (`kMinSegments`). The values will come from configuration. Vertices lie on the true surface, starting at local +X (and, for the torus tube, at the outer equator turning towards +Y). With a segment count that is a multiple of 4, an untransformed mesh's bounds match the primitive exactly. The flat facets lie inside the curve by up to `chordSag(radius, n) = radius·(1 − cos(π/n))`. Pick the segment count, or add that to the margin, when the mask has to cover the whole real part.

An invalid primitive or rig pose, too few segments, or more than 2³² vertices in total makes `append*` return false and leave the mesh unchanged. Quaternions are normalised before use.

### Checks

These are for tests and the bench. They allocate, so they don't belong on the per-frame path.

- `isClosed(mesh)`: every directed edge appears exactly once, and so does its reverse. Indices are in range and no triangle repeats a vertex. A hole, a flipped triangle or a seam of duplicated vertices fails it.
- `signedVolume(mesh)`: positive for an outward-wound closed mesh, negative when it is inside out.
- `bounds(mesh)`: the axis-aligned bounds of the vertices.

### Where the inputs come from

For now callers fill the primitives by hand. M3 uses one hard-coded box around the hands. M4 has RigConfig (frontend-dev, `src/config`) read them from rig.json, with margins from the same file and segment counts from configuration. M6 uses the wheel rim torus, posed by RigKinematics. The MaskRenderer in `src/varjo` (varjo-xr4-integration-dev) draws the mesh across IF-02 (SR-01).

## Anchoring

`RigAnchor` keeps the rig where it is in the room when the game's space jumps on a recentre (SR-04). It works with two spaces: anchor space, which is fixed to the room (OpenXR STAGE), and game space, which is whatever the game draws in. The anchor is a pose in anchor space, and each frame:

`rig in game space = anchor space in game space · anchor`

| Call | When | Result |
| --- | --- | --- |
| `recenter(headInGame, anchorSpaceInGame)` | Centre key | The anchor becomes the level head pose: position kept, yaw only, level to the room. False and the old anchor kept when a pose is invalid |
| `set(pose)`, `anchor()`, `isSet()` | Load and save | The anchor in anchor space |
| `rigPoseInGame(anchorSpaceInGame)` | Every frame, with `std::nullopt` when anchor space isn't located | The rig pose, or nothing while no anchor is set or anchor space was never located |
| `forgetHeldPose()` | The runtime reports that game space moved | No rig pose until anchor space is located again; the anchor stays |

Use one instance from one thread. The members don't allocate, lock or throw.

### When tracking is lost

The last located anchor space is used again, so the rig pose holds. That is right for a short loss, because game space didn't move. If a recentre happens during the loss, the held pose is wrong by the size of the jump until anchor space is located again; the first located frame is right again. `RigAnchor` can't see the jump, so the integration layer calls `forgetHeldPose()` when the runtime reports one. The rig is then not drawn for those frames, instead of being drawn in the wrong place.

### Text form

`anchorToText` and `anchorFromText` convert the content of rig-anchor.json:

```json
{"version": 1, "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1]}
```

- Saving and loading gives back the same floats, bit for bit, in any locale.
- The parser refuses everything it doesn't fully understand and says which field is wrong. It never throws. The rules are listed in `RigAnchor.h`.
- Quaternions within 0.001 of unit length are accepted and normalised, so a hand-edited value rounded to four decimals works.
- Reading and writing the file is the caller's job.
