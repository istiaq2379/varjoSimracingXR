# Varjo integration (src/varjo)

Owner: varjo-xr4-integration-dev. Design, IDs and rules are in the [V-model plan](../../docs/SimRacingXR%20V-model%20development%20plan.md).

## FrameHook: the OpenXR API layer

`FrameHook/` and `MaskRenderer/` build `SimRacingXR_Layer.dll` and its manifest `SimRacingXR_Layer.json`, side by side in the build output. By default (mode passthrough) the layer passes the game's own calls through unchanged; the launcher's menu, when it is open, is added to the frame (see [HeadsetPanel](HeadsetPanel/README.md)). Mode mask cuts the masks from rig.json, live (see M4 below), or the M3 test box when there is no config folder (see M3). It times the game's `xrWaitFrame` and `xrEndFrame` and writes one summary line a second to `%LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log`.

Build on Windows (Visual Studio 2022, x64):

```
cmake -S src/varjo -B build/varjo -A x64
cmake --build build/varjo --config Release
```

Registration is openxr-integration-dev's (IF-10). For build step 3 the manifest carries `"enable_environment": "ENABLE_XR_APILAYER_SIMRACINGXR_FRAMEHOOK"`, so even when registered the layer loads only in a process started with that variable set, and `DISABLE_XR_APILAYER_SIMRACINGXR_FRAMEHOOK` skips it. Configure with `-DSRXR_LAYER_REQUIRE_ENABLE_ENV=OFF` for a manifest without the enable variable.

If the layer's setup fails, it hooks nothing for that run and every call goes straight through. It does this when it can't open its log (normally `%LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log`), when the next layer or runtime has no `xrDestroyInstance`, or when its setup throws. The cause and the log path go to the debugger output, which DebugView shows. An exception caught in any call is reported once in the log (and in the debugger output, except from xrWaitFrame and xrEndFrame, where that could stall a frame), then counted in the log's summary line; the game always gets the downstream result.

## M4: masks from rig.json, live

In mode mask the masks come from `%LOCALAPPDATA%\SimRacingXR\config\rig.json` (SR-01, SR-14; IF-06, IF-08; UT-14, UT-15). Its format, defaults and checks are frontend-dev's ([src/config/README.md](../config/README.md)); the layer reads it through srxr_config (`FrameHook/RigMasks.h`):

- **At game start** (when the game creates its OpenXR instance) the layer resolves the config folder, loads rig.json through ConfigLoader (schema and extra checks; a bad file is refused with the field named, a missing file means the built-in default, which is the M3 test box with a hard edge (`soft_m` 0), as in M3), and turns the active rig's enabled masks, then the active wheel's and button box's, into the mask list. activeMasks has already inflated each primitive by its `margin_m`, so the layer sets `marginM` to 0 and nothing is inflated twice. The log names the folder, ConfigLoader's lines, each mask (or why it was refused) and the mesh totals.
- **test-mask.cfg** still sets `mode`, `box_anchor` (the space rig space is in, until Anchoring), `near_m`, `far_m`, `force_alpha_one`, `pose_match_*` and `live_reload_ms`. Its `box_center_m`, `box_size_m` and `box_rotation_deg` are ignored while rig.json holds the masks, and one log line says so: the launcher's Test mask sliders don't move rig.json's masks.
- **No config folder** (no usable LOCALAPPDATA): the log says so and the layer uses the M3 test box and its live box, as in M3.

**Live.** Every `live_reload_ms` (default 250 ms; 0 turns it off) a watcher thread stats rig.json. While the headset menu is shown it does so every 100 ms (`menuRigCheckMs`, unless `live_reload_ms` is shorter), so a mask follows a held key. xrEndFrame only stores a flag for that; the watcher looks at it at least every 100 ms, also with the menu closed. When it changed and its stamp holds still across the read, the watcher loads it through the same ConfigLoader. An accepted file becomes the new mask list: the watcher builds the mesh and its alphas in its own storage and hands it over through a `MaskMeshStore` (`LayerMasks.h`): two slots behind a mutex, each sized once at the cap (about 2.6 MB), one for the newest mesh and one for a mesh still being uploaded. `publish` checks the whole mesh there, on the watcher thread (every alpha in 0..1, every index below the vertex count), so the render thread never loops over it. The release hook, at the first draw of each frame, tries that lock; when a newer mesh is there it uploads it in steps into the renderer's second set of GPU buffers (both sets made at session start at the cap), at most `maskUploadBytesPerFrame` bytes a frame (256 KiB by default, `FrameHookSettings.cpp`), one step per frame under the lock. The draws keep the mesh in use until the last step is in, then switch at the first draw of that frame. So a change shows within a few frames (the largest mesh the cap allows, about 2.6 MB, in about ten), both eyes of a frame always use the same mesh, no frame pays for more than one step, and nothing is allocated or waited for on the frame path. When the watcher holds the lock, that frame does no step and the next frame tries again; a mesh published while an upload is under way waits until that upload is done, and only the newest one waiting is kept. So changes that come faster than an upload takes can't hold the masks still: a mesh near the cap needs ten frames and then shows about every ten frames. A file that can't be read (locked by the editor, say) is read again at the next check, and the cause is logged once. A refused file (bad JSON, a schema error, a duplicate id) is logged once per distinct error with the field named, and the masks in use stay; so they do when the file is empty or goes away. Applied changes are logged at most once a second (ConfigLoader's line, a line per mask, then `Rig masks now (live): ...`), plus the settled state once it holds still for that long.

**No masks.** A rig.json whose masks are all off (or all refused) is allowed: the mesh is empty, nothing is drawn, and frames go down as the game sent them, with `no_masks` in the summary's `unmasked because`. Turning a mask back on masks again from the next frame. At session start with the test box (no config folder) an empty mesh still falls back to pass-through for the session.

### Masks that turn with the steering wheel (M7)

A wheel's mask with `turns_with_wheel` turns about the hub, which is the middle and axis of that wheel's first torus (SR-03, UT-14, UT-15, UT-35). The launcher reads the wheel and shares the angle through a small block of shared memory ([WheelShare/WheelShare.h](WheelShare/WheelShare.h), IF-14), `Local\SimRacingXR.Wheel.<user SID>`; no input code runs in the game.

A mask with a `button` shows only the real world while that button is held (IF-05, UR-08, UT-15, UT-35). The launcher puts the held buttons in the same block, and the rig.json watcher looks at them every 20 ms while a mask in use has a button; a change is a new mesh like any other, so the frame path does nothing for it. Buttons older than two seconds count as released, so nothing stays lit when the launcher is gone.

- The layer maps the block read-only, looks for it once a second while there is none, and never waits. It accepts a finite angle within ±20 rad and keeps the last good one, so a launcher that stops leaves the masks where they were. Without a launcher they are straight.
- The angle is read once per frame, at the first eye's draw, for both eyes. Nothing is uploaded: the turning masks are the last vertices of the mesh, and the vertex shader uses a second matrix for them.
- Once a second the log says `wheel angle in N of M frames, age ms max X`: how old the angle was when a frame used it, which is what the steering adds to the lag.

### The mask list

M4 draws a list of masks instead of one box (SR-01, SR-07, SR-11, SR-14; IF-02; UT-14, UT-15). Each mask is a `LayerMask` (`FrameHook/LayerMasks.h`): a MaskGeometry box, cylinder or torus with its pose, in the mask anchor's space, plus:

| Field | Meaning |
| --- | --- |
| `marginM` | Grows the mask on every side, metres (negative shrinks). MaskGeometry inflates sizes and radii; faces are never pushed out |
| `realWorld` | 0..1, how much of the real world shows inside: the layer writes alpha `1 - realWorld` there. 1 is M3's hole (alpha 0), 0 draws nothing |
| `softM`, `softSteps` | A soft edge: alpha rises from `1 - realWorld` at the surface towards 1 over `softM` metres outward, in `softSteps` rings |
| `radialSegments`; `majorSegments`, `minorSegments` | Mesh segments for a cylinder; for a torus |

From rig.json, `softM` is the mask's `soft_m` (else the rig's `edges.soft_m`), `softSteps` the rig's `edges.steps`, `realWorld` the mask's `real_world` (else the rig's). Without a config folder the list is the M3 test box from the settings above (`layerMasksFromSettings`: margin 0, no soft edge, `realWorld` 1), so the layer behaves exactly as M3.

**How a soft edge is drawn.** `buildMaskMesh` (at instance creation and on each rig.json change) turns the list into one mesh with one alpha per vertex. For each mask it appends the core shell (the primitive inflated by `marginM`) with alpha `a0 = 1 - realWorld`, then for ring i = 1 .. `softSteps` the same primitive inflated by `marginM + softM * i / softSteps` with alpha `a0 + (1 - a0) * i / (softSteps + 1)`. The renderer writes alpha with blend op MIN (source and destination factor ONE, colour not written), with no depth test. At each pixel the smallest alpha of every shell in front of or behind it wins, so overlapping shells and overlapping masks combine without any draw order, and beyond the last ring the game's alpha (1 after the force-alpha-one pass) stands. The mesh's indices hold every core shell first, then every ring (`coreIndexCount`), and the renderer draws them as two ranges. Core shells: no culling, so if you sit inside a mask's core it covers your whole view, as the M3 box did. Rings: back faces culled. From outside a closed shell its front faces cover exactly its silhouette, so for an eye outside the mask culling changes nothing (it would not either if the winding were the other way round: the back faces cover the same silhouette). From inside a ring, the faces around you are back faces and drop out, so a head within `softM` of a mask no longer tints the whole view with that ring's alpha; the inner rings and the core are drawn as usual.

**`force_alpha_one` and MIN.** The force-alpha-one pass still runs first and writes alpha 1 in the eye's rectangle with no blending, so MIN starts from 1. With `force_alpha_one = false` the mask still only lowers alpha: a game pixel whose alpha is already below the mask's keeps the game's value, and outside the masks the game's own alpha stands.

**Skipped.** A mask with `real_world` 0 would write alpha 1 everywhere it covers, which the MIN blend ignores, so it is left out with a log line (`skipped: real_world is 0`) and counted in the totals line as skipped, not refused.

**Refusals.** A mask is refused on its own, with a log line saying why, when a value is bad (`realWorld` outside 0..1, `softM` below 0, a soft edge with 0 steps, a segment count below 3, an invalid primitive), when MaskGeometry refuses to inflate its core or a ring (a size would reach 0, or a torus tube its axis), or when it would take the mesh past the cap. The other masks are still drawn. If none is left, frames go unmasked with `no_masks` (rig.json; see above), or, with the test box, masking falls back to pass-through for the session with `no mask could be drawn` as the cause in every summary line.

**Mesh cap.** The combined mesh holds at most 65536 vertices and 393216 indices (`kMaxMaskVertices`, `kMaxMaskIndices` in `LayerMasks.h`). `kMaxMaskVertices` is rig.json's own cap, `config::kMaxMaskMeshVertices` (`RigConfig.h`), which checkRigDocument and the launcher hold to, so the two can't drift apart. It is a fixed safety limit on the GPU buffers and the draw (SR-07's 0.5 ms), not a tuning value. Masks are taken in list order, and one that would pass the cap is refused. Sizes per shell: a box 8 vertices and 36 indices, a cylinder `2N + 2` and `12N`, a torus `M * N` and `6 * M * N`; a mask with k rings needs k + 1 shells.

**Renderer.** `MaskSessionDesc::alphas` carries one float per vertex (0..1). `nullptr` means alpha 0 everywhere, which is M3's call. D3D11MaskRenderer puts the alphas in a second vertex buffer (input slot 1, `MASKALPHA`), passes them through the vertex shader, and its pixel shader writes `float4(0, 0, 0, alpha)` through the MIN blend state. A mesh that fails `checkMaskMesh` (an alpha outside 0..1 or NaN, an index not below the vertex count, a missing array, an index count not a multiple of 3) fails `startSession`. It still targets feature level 10_0 with vs_4_0 and ps_4_0, so UT-14 runs on WARP.

`MaskSessionDesc::vertexCapacity` and `indexCapacity` give room for later meshes: two sets of the three mesh buffers (positions, alphas, indices) are made `D3D11_USAGE_DEFAULT` at that size at session start, the first with the initial mesh at the front and zeros after it (0, the default, means exactly the initial mesh, as M3 called it). A capacity need not be a multiple of 3. With capacities the initial mesh may be empty. A new mesh goes in with `beginMeshUpload` (counts and arrays checked against the capacities only: the contents were checked when the mesh was published), `stepMeshUpload(byteBudget)` (copies up to the budget into the set the draws don't use with `UpdateSubresource`, inside its own GPU timestamp queries, reported apart as the upload's GPU time) and, once a step returns Ready, `finishMeshUpload` (the draws switch sets). `updateMesh(MaskMeshData)` does all three at once after the full check (UT-14 calls it directly). None allocates or waits. With rig.json the layer passes the cap as the capacities (twice about 2.6 MB of GPU buffers); with the test box it passes none. A failed upload turns masking off for the session (SR-11).

**Log.** At instance creation, one line per mask (shape, sizes and position, margin, soft width and rings, `real_world` and its alpha, vertex and index counts, or why it was refused or skipped) and a totals line (`Rig masks: ...` or `Test box mask: ...`); at session start `Masking armed` with where the masks come from, the masks drawn and refused, the shells, the mesh's vertex and index totals and the room for later meshes. On each applied rig.json change the same per-mask lines and `Rig masks now (live): ...`. In a summary window where a mesh was uploading, the mask line adds `| mesh upload steps N cpu ms mean ... max ... gpu ms mean ... max ... (n)`: the steps' CPU time comes on top of `draw cpu ms` in those frames (SR-07 counts both), and the GPU time is the copies' own.

## M3: the first hole (mode mask)

Since M4 the test box below is used only when the layer has no config folder for rig.json (see M4); its `box_*` keys are ignored otherwise. M3 cuts one hard-coded box into iRacing's frame so your real hands show through it while you drive (build step 3, IT-03; SR-01, SR-07, SR-11, SR-14). The route is the plan's first: alpha in the game frame. The layer writes alpha 0 inside the box into the game's own swapchain image and leaves the colour alone. It then submits the frame with `XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND`, with `BLEND_TEXTURE_SOURCE_ALPHA` and `UNPREMULTIPLIED_ALPHA` set on the projection layer, so the Varjo compositor shows the passthrough camera where alpha is 0. The passthrough mesh route and Plan B come later, and only if this one fails IT-03.

Masking is off by default: an M3 build behaves like M2 (frames timed, passed through unchanged) until you turn masking on.

### Turning masking on

Either one works. Both are read when the game creates its OpenXR instance. After that only the box's centre, size and rotation follow the file while the game runs (see "Live box" below); for any other test-mask.cfg key, restart the game. The masks themselves, with a config folder, come from rig.json and follow it live (see M4): no restart for them.

- A settings file, `%LOCALAPPDATA%\SimRacingXR\config\test-mask.cfg`:

  ```
  # SimRacingXR test mask (build step 3). '#' starts a comment.
  mode = mask
  box_center_m = 0, -0.35, -0.5
  box_size_m = 0.6, 0.35, 0.4
  ```

- Environment variables, which override the file: `SRXR_MASK_MODE=mask`, and so on for each key (`SRXR_MASK_BOX_CENTER_M=0,-0.35,-0.5`). srxr passes its own environment on to iRacing, so set them in the PowerShell window that runs srxr: `$env:SRXR_MASK_MODE = 'mask'`.

If the file has a bad line, the layer refuses the whole file and uses the defaults (so masking stays off). The log names the line and the field. A variable with a bad value is refused on its own. The rest are applied together and checked once, so a pair like `near_m` and `far_m` can be changed together. If that check fails, all the variables are refused. The log always lists the values in use.

### Settings

| Key | Values | Default | Meaning |
| --- | --- | --- | --- |
| `mode` | `off`, `passthrough`, `mask` | `passthrough` | `off`: the layer hooks nothing for this instance, not even the timing. `passthrough`: M2's behaviour. `mask`: cut the box |
| `box_anchor` | `reference_space`, `first_head_pose` | `reference_space` | The space the box pose is in, until the rig has a centre (see below) |
| `box_center_m` | x, y, z (metres) | 0, -0.35, -0.5 | Box centre: +X right, +Y up, -Z forward. Live |
| `box_size_m` | width, height, depth (metres, > 0, at most 5) | 0.6, 0.35, 0.4 | Full box sizes. Live. Sizes above 5 m are refused, so a bad file can't cover the whole view |
| `box_rotation_deg` | yaw, pitch, roll (degrees, any finite value) | 0, 0, 0 | About +Y, +X and +Z, applied in that order. Live |
| `force_alpha_one` | `true`, `false` | `true` | First write alpha 1 over the whole eye image. Without it, a game that writes alpha < 1 would show passthrough everywhere |
| `near_m`, `far_m` | metres, 0 < near < far | 0.05, 100 | Projection planes for the mask draw (depth clip is off, so they barely matter) |
| `pose_match_mm`, `pose_match_deg` | > 0 | 1, 0.1 | Views the mask was drawn with and views the game submits count as the same within these. Beyond them a frame counts as `pose mismatch` |
| `live_reload_ms` | whole milliseconds, 0 to 10000 | 250 | How often the layer checks the file for a new box while the game runs. `0` turns the live box off |

Keys marked Live follow the file while the game runs. All the others are read once, at instance creation.

These are bootstrap settings: `test-mask.cfg` (`live_reload_ms` included), the `SRXR_MASK_*` variables, the live box's and rig.json's log rate limit (one line a second, `maskReloadLogIntervalNs` in `FrameHookSettings.cpp`), the mesh upload's byte budget per frame (256 KiB, `maskUploadBytesPerFrame` in `FrameHookSettings.cpp`), how often rig.json is checked while the headset menu is shown (100 ms, `menuRigCheckMs` there), the wait before the launcher is told that STAGE isn't located (3 s, `stageWaitNs` there), the headset menu's lookup interval (1 s, `panelLookupIntervalNs` there), and the renderer's fixed count of four GPU timing queries in flight (`kTimingSlots` in `D3D11MaskRenderer.cpp`). They have no JSON Schema yet. ConfigLoader exists since M4 and the masks already come from rig.json through it; these settings move into pipeline.json (`render.route`), games.json and diagnostics.json, with their schemas, when frontend-dev adds those files (IF-06). The plan's rule, a new setting needs a schema change, is met then.

### Live box (the launcher's sliders)

In mode mask, `box_center_m`, `box_size_m` and `box_rotation_deg` follow `test-mask.cfg` while iRacing runs. The launcher's hole-size and tilt sliders write those keys, and the hole grows, shrinks and tilts within about `live_reload_ms` (250 ms by default), with no game restart.

- **What needs a restart:** `mode`, `box_anchor`, `force_alpha_one`, `near_m`, `far_m`, `pose_match_mm`, `pose_match_deg` and `live_reload_ms`. If one of them changes in the file, the log says once which ones and that they need a game restart. The layer keeps the values it started with, and still applies the box keys from the same file.
- **Environment variables still win.** The `SRXR_MASK_*` variables are read once, at instance creation, and applied again after every reload. So with `SRXR_MASK_BOX_SIZE_M` set, the size slider does nothing until the variable is removed and the game restarted.
- **A bad file keeps the last good box.** If the file has a bad line (a size of 0, above 5 m or not a number, say), the log names the line and the field once, and the box in use stays. An empty file is ignored, in case the launcher has truncated it and not written it yet. If the file is deleted, the box in use stays.
- **The log stays short.** A change logs one line, `Mask box now (live): size ... rotation ... centre ...`, at most once a second while a slider moves, and the value it settles on always comes last.
- **How it works:** a small thread in the layer stats the file every `live_reload_ms`. It re-reads the file only when the write time or size changes, and skips a file that changes while it is being read. It publishes the new box through a lock-free sequence lock. The draw in xrReleaseSwapchainImage reads it once per frame without waiting, and multiplies a matrix into the mask transform. The mesh uploaded at session start never changes, so a new box costs no GPU resource and no allocation. The thread never calls OpenXR or D3D11. It starts with masking when the game creates its instance and is joined when the instance is destroyed. A writer should replace the file in one step (write a temporary file, then rename it over `test-mask.cfg`). A writer that truncates and then writes can leave a partial file for a moment. The layer refuses that file if it's bad, but a partial file that is still valid would apply the defaults for the keys it lacks until the next write.

**The box's space.** With `reference_space` the box pose is in the space iRacing locates its views in and submits its frame in. For iRacing that is expected to be LOCAL, whose origin is your head at the last recentre, with -Z forward. So sit in your driving position, recentre (iRacing's or Varjo Base's recentre), and the default box sits 35 cm below your eyes and 50 cm ahead: where your hands are on the rim. Move it with `box_center_m` and resize it with `box_size_m` without a rebuild. If the game uses a floor-level STAGE space instead (the box then shows up near the floor), use `first_head_pose`. The box then sits relative to your head pose at the first frame of the session, kept level, so be in the driving position when the session starts.

### How it works

- **xrCreateSession:** the layer takes the game's `ID3D11Device` from `XrGraphicsBindingD3D11KHR`. It checks with `xrEnumerateEnvironmentBlendModes` that the system offers `ALPHA_BLEND`, builds one mesh from the session's mask list with srxr_detection's MaskGeometry (core shells and soft rings, one alpha per vertex; see M4 below), and creates every GPU resource once: shaders, states, the mesh and alpha buffers and the timing queries.
- **xrCreateSwapchain:** the layer enumerates the images itself and creates one render target view per image and array slice. TYPELESS textures get a typed view of the game's format (sRGB included: alpha is never gamma-converted). A colour swapchain without an alpha channel (for example R11G11B10), with MSAA, or whose view format the device can't blend (the mask blends alpha with MIN) can't be masked. That only matters if the game submits it as an eye.
- **xrAcquireSwapchainImage** and **xrWaitSwapchainImage** track which image the game holds. The mask only goes into the oldest acquired image, and only once the game has waited on it. **xrLocateViews** keeps the eye poses and fields of view the game renders with. It keeps only locates in the space of the previous frame's projection layer and ignores the others (a culling locate in another space, say).
- **xrReleaseSwapchainImage** is where the mask is drawn, just before the call goes down, while the game still owns the image. The image leaves the layer's record only once the release succeeds. If the release fails, the layer no longer knows which image the game holds, so it stops drawing into that swapchain and masking falls back. The OpenXR spec gives the application the image only until it releases it, so xrEndFrame is too late. The draw goes on the game's immediate context inside the layer's own `ID3DDeviceContextState`, so none of the game's D3D11 state changes. Which eye sits where (swapchain, array slice, rectangle) is only known from the projection layer at xrEndFrame. The layer therefore uses the layout from the previous frame.
- **xrEndFrame:** a frame is submitted masked only when both eyes were drawn this frame with exactly the layout the game submits. The layer copies the game's frame info and projection layer into storage it owns, so the game's structs are never changed and nothing is allocated per frame. Every other frame goes down exactly as the game sent it.

### Errors fall back to pass-through (SR-11)

Each of these turns masking off for the rest of the session: no D3D11 or D3D12 binding (Vulkan, say), `ALPHA_BLEND` not offered, no mask left to draw (every mask refused, see M4), the renderer failing to start (no D3D11.1, no `d3dcompiler_47.dll`, a D3D11 call failing), an eye swapchain the renderer can't draw into, a failed draw (device removed, say), a failed `xrReleaseSwapchainImage`, or the runtime refusing a masked frame. The cause is logged once and repeated in every mask summary line. The game always gets the downstream result.

The runtime counts as refusing the mask only when the masked xrEndFrame fails with `XR_ERROR_VALIDATION_FAILURE`, `XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED` or `XR_ERROR_LAYER_INVALID`. The layer then sends the game's own frame. Masking falls back only if that frame succeeds, or if it fails with `XR_ERROR_CALL_ORDER_INVALID`: then the runtime had ended the frame it refused, so the game gets the first error and later frames go unmasked. If the game's frame fails in another way, the game gets that result and masking stays on. Any other error from the masked frame goes back to the game as it is, and masking stays on.

Some frames simply can't be masked. These go down unchanged without ending masking, and the summary line names the reason (`unmasked because`; each reason's first time in a session is also logged):

| Reason | Meaning |
| --- | --- |
| `not_drawn` | No other reason: the first frame, or the swapchain layout changed |
| `no_projection_layer` | The frame has no projection layer |
| `view_count_not_2` | The projection layer doesn't have two views (quad views or foveation) |
| `too_many_layers` | More than 16 composition layers |
| `views_invalid` | xrLocateViews reported tracking without a valid position or orientation |
| `locate_not_stereo` | A locate for another view configuration (Varjo quad views) or not two views |
| `locate_space` | Views located in another space than the projection layer's, or the frame drawn with views in another space than it is submitted in |
| `views_stale` | No usable stereo locate in this frame before the release |
| `lock_busy` | The mask lock was busy (see below) |
| `image_not_waited` | The game released an image the layer didn't see it wait on |
| `swapchain_untracked` | The layer lost track of which image is released (too many acquired, or a failed release) |
| `rig_not_located` | The rig has a centre, but the runtime doesn't say where STAGE is |
| `centre_needed` | The saved centre is damaged or there is no STAGE, and the recenter key hasn't been pressed yet |
| `no_masks` | The mesh in use is empty: every rig.json mask is off or refused (M4) |

The mask lock is held while the mask is drawn. Acquire, wait and release take it normally: they run on the game's render thread, which is also where the draw runs. xrLocateViews, xrEndFrame and the summary line only try it. A miss leaves that frame unmasked (or puts off the summary to the next second) and counts in `lock misses`.

### The log

Besides M2's timing line, mode mask writes these lines:

```
Mask settings used: mode=mask box_anchor=reference_space box_center_m=0.000,-0.350,-0.500 ...
Live box on: box_center_m, box_size_m and box_rotation_deg follow the settings file, checked every 250 ms; the other keys need a game restart
Mask 1 'test_box': box half extents 0.300, 0.175, 0.200 m at 0.000, -0.350, -0.500 m, margin 0.0000 m, soft 0.0000 m in 0 rings, real_world 1.00 (alpha 0.00), 8 vertices 36 indices
Masking armed: D3D11 session, ALPHA_BLEND offered, 1 masks drawn (0 refused), 1 shells, mesh 8 vertices 36 indices (cap 65536, 393216), anchor reference_space, force_alpha_one true
Swapchain ready for masking: format 29, 2208x2112, array 1, 3 images
Masking on: first masked frame submitted with ALPHA_BLEND and source alpha (box anchor reference_space)
mask on | masked 90 of 90 frames | unmasked because - | draw cpu ms mean 0.0400 max 0.0900 | gpu ms mean 0.0300 p99 0.0450 max 0.0500 (88) | pose mismatch 0 | lock misses 0
Mask box now (live): size 0.800 x 0.350 x 0.400 m, rotation yaw 0.0 pitch 15.0 roll 0.0 deg, centre 0.000, -0.350, -0.500 m
```

The `mask` line comes once a second. `draw cpu ms` is the layer's CPU time in the draw inside xrReleaseSwapchainImage. That time is not part of the `layer ms per frame` figure on the timing line, so add the two to check SR-07's 0.3 ms. `gpu ms` comes from D3D11 timestamp queries around the draw (SR-07: 0.5 ms). `pose mismatch` counts frames where the views the mask was drawn with differ from the submitted views by more than `pose_match_mm` or `pose_match_deg` (1 mm or 0.1 degrees by default). A game that locates the next frame's views before it releases this frame's image would show it, and the box would then lag your head by a frame.

### What to check on the rig (IT-03)

1. Without `mode = mask`, iRacing looks exactly as in M2, and the log says `Mode passthrough`.
2. With `mode = mask`, the log shows `Masking armed`, `Swapchain ready for masking` and `Masking on`, then `mask on | masked N of N frames` every second. If frames go unmasked, `unmasked because` says why (on an XR-4 with quad views or foveation, look for `view_count_not_2` or `locate_not_stereo`).
3. While you drive, your real hands and the real wheel show through the box, and the rest of the image is iRacing, unchanged: no dimming, no colour shift, no passthrough outside the box.
4. Turning your head keeps the box fixed in the cockpit (it doesn't swim with your head). A small lag would show as `pose mismatch` counts.
5. No license notification from Varjo Base (ST-08).
6. Note `draw cpu ms` and `gpu ms` from the mask lines for SR-07.
7. Move the launcher's hole-size and tilt sliders while driving. The hole follows within about a quarter of a second, with no stutter, and the log shows `Mask box now (live)` lines, at most one a second.

If the box shows black instead of passthrough, the runtime is ignoring alpha: check the log for `Masking on` and for any `cause:`.

### Known limits

- The first frame of a session (and the first after the game changes its swapchain layout) is not masked. The layout is learned from each xrEndFrame, and the image may not be written after its release.
- D3D11 and D3D12 only. A game that gives OpenXR a Vulkan device logs the cause and passes through.
- **D3D12 games (M14)** use the same drawing code. `D3D12Bridge` makes a D3D11 device on the game's own D3D12 device and queue with Windows' D3D11On12, and `D3D12MaskRenderer` hands it the game's images. Each draw is put on the game's queue before the image is released. D3D11On12 allocates inside Windows, and the masks and the headset menu each have a device of their own, so its cost in memory and time has to be measured in a game (SR-07, SR-08).
- One session and one stereo projection layer (the game's first). More than 16 swapchains, or more than 16 composition layers in a frame, are passed through unmasked.
- Wheel masks don't turn with the wheel until RigKinematics. With the test box (no config folder) only its centre, size and rotation are live.
- A rig.json mask whose soft edge would make a torus tube reach its axis is refused (rig.json's own check covers only `minor_radius_m + margin_m`).
- Edges are hard unless a mask has a soft edge, and then they step in rings (no anti-aliasing within a ring).

### Watcher threads and the DLL

Once a watcher thread (live box above, recenter, rig centre or mask switches below) is about to start, the DLL stays loaded until the game's process ends, even if the OpenXR loader unloads it. This keeps a thread from waking in unloaded code, which would crash the game, when OpenXR is dropped without `xrDestroyInstance`. If the DLL can't be kept loaded, none of the threads starts and the log says so: the box stays as it was read, recenter is off, a new centre is only written when the game closes OpenXR, and the mask switches are read only when the game creates its OpenXR instance.

### Recenter requests (the launcher's hotkey)

In mode mask, the launcher's recenter hotkey puts the masks (rig.json's, or the test box without a config folder) in front of you while the game runs. In mode passthrough the layer only counts and logs the requests, so you can still check that the hotkey reaches the game. In mode off it doesn't look.

- **The signal is a file.** On each press the launcher replaces `%LOCALAPPDATA%\SimRacingXR\config\recenter.request` in one step. The layer reads no keyboard, and it doesn't depend on the game's own recenter key.
- **What counts as a request.** The layer checks the file's write time and size every 250 ms, and takes any change as one request. It never reads the content. A file that is already there when the game creates its OpenXR instance isn't a request. Neither is a missing or deleted file, or one that comes back unchanged. A file that appears for the first time is one. Several presses between two checks count as one. The number in the log counts since the game started, also when the game makes a new OpenXR instance and the log starts again.
- **Where the masks go.** Your head's position and turn at that moment become the rig's centre, for either `box_anchor`. Each mask keeps its `position_m` (the test box its `box_center_m`) offset from there, the whole rig moves as one, and it stays level however you tilt your head. So sit in your driving position and look straight ahead when you press. Both eyes of a frame use the same anchor.
- **When it applies.** Usually within about 250 ms. If no frame can be masked (tracking lost, a loading screen), the request waits for the next one that can, however long that takes; press again if the masks then land wrong. Nothing moves once masking has turned itself off for the session.
- **Kept.** The centre is saved and used again at the next start (see below). A rig.json change doesn't move it. Requests the layer saw before the session started aren't applied. One made in the last 250 ms before it can still be.
- **How it runs.** A small thread does the checks. It starts when the game creates its OpenXR instance and is joined when the instance is destroyed. In mode mask, each frame reads the request count once, without waiting. If the thread can't start, the log says so and the rest of the layer works as before.
- **Settings.** The period is `recenterPollMs` in `bootstrapFrameHookSettings` (0 turns recenter off). It is a bootstrap value like the others there, and moves to a config file with them.

The log then shows:

```
Recenter requests on: a change of C:\Users\...\config\recenter.request is one request, checked every 250 ms
Recenter request 1 received; the masks move in front of the driver with the next frame that can be masked, if masking is on
Masks recentered on the driver: position 0.021, -0.043, 0.110 m yaw -3.2 deg in the game's space, held in STAGE
```

### The rig's centre (M5)

SR-04, SR-11; UT-12, UT-15, IT-05. The recenter key sets the centre once. After that the masks stay on the rig, through a recentre in the game or in Varjo Base, and at the next game start nothing has to be pressed. Code: `FrameHook/FrameHookSpaces.cpp`, `FrameHook/RigAnchorStore.h`.

**Held in STAGE.** STAGE is OpenXR's name for a space fixed in the room. The layer makes its own at session start. Once per frame, before the first mask draw, it asks where STAGE is in the space the game draws in, and works out the rig from that. When tracking drops for a moment, the masks stay where they were. When a recentre happens during the drop, they are left out until STAGE is located again.

**What a game start does**, in mode mask:

| `rig-anchor.json` | Masks | `centre` in `layer-state.json` |
| --- | --- | --- |
| Good, and there is STAGE | At the saved centre, as soon as STAGE is located. Never anywhere else first | `restored` |
| Damaged | None until the recenter key | `needed` |
| Any or none, and the layer has no STAGE | None until the recenter key, in every session | `needed` |
| Good, but STAGE isn't located for 3 s (`stageWaitNs`) | None until it is located, or until the recenter key | `needed`, then `restored` or `set` |
| Missing (never set up) or no config folder, and there is STAGE | Where `box_anchor` says, as in M4 | `default` |
| Any, but masking can't start, or the mode is passthrough | None | `off` |

After a recenter it is `set`.

When masking can't work, `centre` is `off`, because a recenter wouldn't help: once masking has turned itself off for the session, or when no frame could be masked for 3 s (`maskOffWaitNs`), for example because the game draws quad views. `reason` says which. It goes back to the real state with the first frame that can be masked again. Frames without valid head tracking or without a 3D view (the game is loading, or nobody wears the headset) don't count.

**The files.** `%LOCALAPPDATA%\SimRacingXR\config\rig-anchor.json` holds the centre in STAGE. Only the layer writes it, after each recenter, on its own thread and in one step. A damaged file is refused with a log line and left as it is until the next recenter. `%LOCALAPPDATA%\SimRacingXR\layer-state.json` tells the launcher how it stands, in modes mask and passthrough; it is written at session start, when it changes and at session end:

```
{"version": 1, "session": "running", "centre": "needed", "reason": "The saved rig centre can't be read.", "menu": "on", "menu_reason": "", "process_id": 1234}
```

`version` is 1. `session` is `running` or `ended`. `centre` is `restored`, `set`, `needed`, `default` or `off`. `reason` is empty unless `centre` is `needed` or `off`, and leaves out what to do: the launcher adds that, with the real key. A game that crashes leaves `running` behind, so check that `process_id` still runs. In mode passthrough `centre` is `off`: `Masking is set to off.`, or why masking couldn't start.

`menu` is `on` or `off`: whether the layer can show the headset menu in this session. `menu_reason` is a full sentence when it is `off`, else empty. `off` means that the menu couldn't start, that the runtime refused it, or that the game ends its frames on another thread than it draws on ([HeadsetPanel/README.md](HeadsetPanel/README.md)). It then stays `off` until the session ends, and the launcher must not take keys for the menu. A menu that is only left out of some frames stays `on`.

**Without STAGE** the centre is held in the game's space. When the runtime reports a recentre and says how far the space moved (`XrEventDataReferenceSpaceChangePending`, `poseInPreviousSpace`; OpenXR 1.1, section 7.1), the centre is moved back by as much. When the game goes on in another space of the same type, the centre is carried over with the two spaces' offsets. When the layer can't work out how far the space moved, there are no masks until the recenter key, and `centre` is `needed`. This centre isn't saved, because the game's space starts somewhere else each time.

**Limits.**

- If STAGE itself moves (a new room setup in Varjo Base) and the runtime says how far, the centre is moved back by as much and saved. If it doesn't say, the masks may be off: the log says so, and the recenter key puts them right. A move while no game runs can't be seen.
- While STAGE isn't located, a press of the recenter key waits. Once that has lasted 3 s, the press is taken in the game's space instead: the masks show, but this centre isn't saved and behaves as without STAGE (above), also when STAGE comes back. The next press with STAGE located is held in STAGE and saved again.
- The 3 s count only frames with valid head tracking. During a total tracking loss nothing is masked and `layer-state.json` doesn't change.

**The log**, for IT-05. A recentre writes one line with STAGE before and after it. If the game's space moved and STAGE didn't, the two differ by the new origin:

```
Reference spaces the runtime offers: VIEW, LOCAL, STAGE
Rig centre: held in STAGE, the saved one at -1.334, 0.200, 0.831 m yaw -125.0 deg
STAGE in the game's space: 0.134, -0.000, -2.232 m yaw -30.0 deg
Reference space change: LOCAL (type 2), new origin in the old one -0.562, 0.100, -1.826 m yaw -80.0 deg | STAGE in the game's space: before ..., after ...
STAGE jumped in the game's space without a reference space change event: before ..., after ...
Rig centre: STAGE moved, new origin in the old one 0.400, 0.200, -1.000 m yaw 65.0 deg; the centre was moved back by as much and is saved
Rig centre: STAGE moved, and how far isn't known; the centre may be off, press the recenter key
```

### Mask switches (the launcher's on/off switches)

The layer reads which masks the person has switched on and, in mode mask, draws only the rig.json masks whose group is on (see below). The test box is not one of these masks, so the switches never touch it.

- **The file.** The launcher writes `%LOCALAPPDATA%\SimRacingXR\config\mask-switches.cfg`, one `key = value` per line. The keys are `cabin`, `wheel`, `button_box` and `outline`, and the values are `on` and `off`. `#` starts a comment. A missing file or key means on, for `outline` off.
- **When it is read.** Once when the game creates its OpenXR instance, and again when the file's write time or size changes, checked every 250 ms. If the file is being replaced or can't be read, the last state stays and the next check tries again. If the file is missing at two checks in a row, every mask is on.
- **What is ignored.** An unknown key, a bad value or a repeated key loses only its own line, with a warning in the log. A file over 4 KiB is refused and the last state stays.
- **How it runs.** On its own small thread, like recenter, and joined when the instance is destroyed. It adds nothing to the per-frame calls. If it can't start, the log says so and the rest of the layer works as before.
- **Settings.** The period is `maskSwitchPollMs` in `bootstrapFrameHookSettings` (0: the file is never read and every mask is on).

The log then shows the state at the start, and one line for each change:

```
Mask switches: cabin on, wheel on, button box on (no file at C:\Users\...\config\mask-switches.cfg)
Mask switches: cabin off, wheel on, button box on (from C:\Users\...\config\mask-switches.cfg)
```

#### What M3 and M4 do with this

The frame path calls `FrameHookLayer::maskSwitches()` once per frame. It is one lock-free read.

- **M3 (done):** its single test box belongs to no group, so the switches don't touch it. Recenter moves the box whatever the switches say.
- **M4 (done):** a mask is drawn only when it is enabled in `rig.json` **and** its group's switch is on. The masks the rig owns are the cabin, the active wheel's masks are the wheel, and the active button box's masks are the button box.
- **How a switch takes effect.** The mesh is built again off the frame path, never at draw time: once right after the switches are first read when the game creates its OpenXR instance, then by the rig.json watcher at its next check (`live_reload_ms`, 250 ms by default; 100 ms while the headset menu is shown) after a switch changes. The switches file itself has its own watcher, which stays at 250 ms. The new mesh starts at a frame's first draw, so both eyes agree. A rig.json change is built with the switches of that moment. With `live_reload_ms = 0` there is no watcher, so only the switches at game start count.
- **Outlines (M6)**, to check the masks against the real parts. With `outline = on` each mask gets a coloured line around it, as wide as the rig's `outline.width_m` in `rig.json` and in its `color` (src/config/README.md; 4 mm and green without one). The mesh gets one more shell per mask, grown by that width. The renderer draws those first, in colour with alpha 1, and then cuts the masks as always, so only the band outside each mask stays. Meanwhile the masks have no soft rings and are cut fully whatever their `real_world`. A mask whose line doesn't fit the mesh limits, or would close a ring's hole, is drawn without one, and the log says so. Off costs nothing per frame. The colour is written through the game's own image format, so a game that tone-maps later shows it a little differently.
- **Hands (M9)**, `hands = on` unless the file says off. When the game creates its OpenXR instance in mode mask, the layer adds `XR_EXT_hand_tracking` to the game's request; if that fails, the game's own request goes down unchanged. The layer has its own two hand trackers. At the first draw of each frame it locates the joints in the game's space at the frame's display time, builds capsules along the bones (`src/detection/HandMask`) and writes them into the renderer's hand buffers, which are drawn after the masks with their own matrix. A lost hand keeps its last place for `hold_s`; after that, and when there is no hand tracking at all, the wheel's first torus mask is drawn `wheel_grow_m` thicker, unless the wheel's masks are off. While the car stands still or is in the pits, the hands get `still_margin_m` more margin within `widen_s` (M12): the launcher reads the speed and the pit road from iRacing's telemetry and shares them beside the steering angle (WheelShare). Without the launcher or in another game they stay as they are. The sizes and the smoothing are the rig's `hands` in `rig.json` (built-in values without one). A failure costs only the hands. The summary line counts the frames: `hands left 90 right 88 wider wheel 2 wider hands 0 of 90 frames, cpu ms mean ... max ..., failed calls 0`.
- **All off** is a normal state: an empty mesh, frames unmasked with `no_masks`, no fallback. Switching one on brings its masks back.
- The log shows `Mask switches now cabin on, wheel off, button box on: 1 of 2 rig.json masks hidden` and the new mesh's summary line.

## The game's light (M21)

With `light` on in rig.json (src/config/README.md) the renderer shades the camera's share of each pixel.

- **Measuring.** At most every fourth frame, before any mask is drawn, 64 squares of 2 x 2 pixels from the first eye's picture are copied to a texture the processor can read. They are read on a later draw, once the card is done, and never waited for. `detection::GameLight` makes the shade from their mean colour.
- **Drawing.** After the masks and the hands, one more full-eye triangle blends colour = colour x alpha + veil x (1 - alpha), and alpha = alpha + veil alpha x (1 - alpha). Where the game is opaque nothing changes. The colour is then multiplied by alpha already, so such a frame is submitted without `XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT`. With the light off, drawing and flags are exactly as before.
- **Limits.** It can only take light away, and the tint is right for one grey (`grey`) and close for the rest.
- **Log.** The mask summary line ends with `light measured 0.0312 shown 0.58 0.55 0.49`: the measured mean brightness, and the share of red, green and blue that is left. Use the first number to set `dark_level` and `bright_level`.
