# SimRacingXR_Launcher

Owner: frontend-dev. Milestone M1: the bench runs on the Varjo XR-4 with our OpenXR API layer loaded. Plan IDs: IF-09 (status and run log from diagnostics), IF-10 (layer registration and the per-process enable variable), IT-01 (bench with the layer), and groundwork for the ConfigEditor (same Dear ImGui Win32 + D3D11 setup). The recenter hotkey serves SR-04, SR-14 and UT-36; the mask switches for games serve SR-01, SR-14 and IF-08. Milestone M3 adds the Test mask panel (SR-14, IT-03); M4 turns it into the Layer mode panel and adds the Masks (rig.json) panel (SR-14, IF-06, IF-08).

A small window that shows at a glance whether the **Varjo XR-4** is running and whether **SimRacingXR** is running, registers the layer, starts the bench with or without it, recenters with its own hotkey, switches the masks in games on and off with hotkeys, sets the layer's mode, edits the masks in rig.json (which wheel and button box are fitted, each mask on or off, its size, tilt, position, margin, soft edge and blend) while the game runs, and writes the run log a pull request carries.

## Where it looks

It finds everything relative to its own exe, in the release bundle layout. The bench and manifest paths are shown and can be edited in the window.

```
SimRacingXR_Launcher.exe, srxr_runlog.exe
bench\SimRacingXR.exe
layer\SimRacingXR_Layer.dll, SimRacingXR_Layer.json, .pdb
scripts\*.ps1
```

Per-user data goes under `%LOCALAPPDATA%\SimRacingXR` (the temp folder when LOCALAPPDATA is unset, as the layer does), never the working directory:

| File | What |
| --- | --- |
| `bench\` | The bench's working directory. Since M8 the bench reads and writes rig.json like the launcher; an old `rig_calibration.txt` there isn't used any more |
| `logs\bench-console.log` | The bench's stdout and stderr, truncated at each start; the run before is kept as `bench-console.prev.log` (if that move fails twice, 250 ms apart, a warning says the previous log is overwritten) |
| `logs\SimRacingXR_Layer.log` | The layer's own log (written by the layer, read here) |
| `logs\run-YYYYMMDD-HHMMSS.log` | Run logs written by the launcher (UTC time stamp) |
| `config\test-mask.cfg` | The layer's mode and bootstrap settings; the Layer mode panel writes its `mode` key (`.bak`: an unreadable one it replaced; `.tmp`: a write in progress) |
| `config\rig.json` | The masks, written by the Masks panel (`.bak`: the file Replace with defaults replaced; `.tmp`: a write in progress). Always under `%LOCALAPPDATA%`, as the layer reads it (ConfigStore): no temp folder fallback |
| `config\recenter.request` | One line, replaced at each recenter request (UTC time and a counter); the layer watches it (`.tmp`: a write in progress) |
| `config\mask-switches.cfg` | Which masks are on in games; replaced at each switch and read by the layer (`.tmp`: a write in progress) |

It reads the Layer mode panel's defaults (`testMaskPanel`) and the Masks panel's slider ranges (`rigMaskPanel`) from `launcher.json`, looked for where srxr looks: `%LOCALAPPDATA%\SimRacingXR\config\launcher.json`, then `config\launcher.json` beside the exe (the build puts srxr's copy there). A copy without the section is skipped for the next (each section on its own), so an older personal copy doesn't hide the bundled one; a broken copy is refused, not skipped.

## The window, top to bottom

### 1. Status

Refreshed every second on a worker thread; the UI never waits for it. It **never opens an OpenXR session**: Varjo runs one OpenXR app at a time, and a status check must not take that slot.

- **Headlines.** "Varjo XR-4: running" is green only when Varjo Base runs and the headset is Connected; "Varjo XR-4: not running" is red when Varjo Base doesn't run or Varjo reports no headset; anything partly known is amber "Varjo XR-4: can't confirm". "SimRacingXR: bench running with layer active" (green), "SimRacingXR: bench running, layer not seen" (amber), "SimRacingXR: not running" (red); also amber "SimRacingXR: bench not running, layer active in another app" and "SimRacingXR: can't tell".
- **Five lines** from diagnostics' SystemStatus, each with a green, amber or red dot: Varjo Base, OpenXR runtime, Headset, Bench app, SimRacingXR layer. See `src/diagnostics/README.md` for what each state means.
- **Varjo Base version** and where it came from (uninstall entry or a file version).
- **Layer timing** when the layer is active: fps, wait p99, layer p99, missed frames.

### 2. Layer registration (IF-10)

Shows the manifest path, the registration state (`NotRegistered`, `RegisteredHere`, `RegisteredDisabled`, `RegisteredElsewhere`, `QueryFailed`), the registered path, and any other SimRacingXR entries. Warns in amber when the manifest has no `enable_environment` (the layer would load into every OpenXR app), when its `library_path` finds no DLL, or when the enable or disable variable is set user-wide or machine-wide.

| Button | What it does |
| --- | --- |
| **Register layer** | Registers this manifest under `HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit` (DWORD 0) and removes every other `SimRacingXR_Layer.json` entry. Refuses an invalid manifest, a missing DLL, or a manifest without `enable_environment`. No admin rights needed. |
| **Unregister** | Removes this manifest's entry. |
| Unregister all copies | Shown only when other copies are registered: removes every `SimRacingXR_Layer.json` entry. |

Errors show in red under the buttons.

### 3. Bench (IT-01)

| Control | What it does |
| --- | --- |
| **Start with layer** | Starts the bench with the manifest's enable variable set to 1 and its disable variable removed, **in the bench's own environment only** (never the launcher's, never user-wide). Refuses when the manifest can't be read. Warns when the layer isn't registered here. |
| **Start without layer** | The comparison run: the enable variable removed and the disable variable set to 1, for the bench only. |
| **Loader debug log** | Also sets `XR_LOADER_DEBUG=info` for the bench, so the OpenXR loader writes which API layers it loads, in order, into the bench console log. |
| Bench arguments | Passed to the bench as typed, e.g. `--use-hands`. |
| Quit bench (send Esc) | Sends Esc to the bench's console, as if pressed there: the bench quits cleanly and the layer logs "OpenXR instance destroyed (ok)". |
| **Force stop (no clean shutdown)** | `TerminateProcess` on the bench this launcher started, never any other process. The layer can't write its shutdown line, so the run log's clean shutdown fails. |
| Masks: All masks (M) | Sends M: switches between see-through masks and solid shapes. |
| Masks: Cabin (1), Wheel (2), Button box (3) | Sends 1, 2 or 3: hides or shows that group of masks on the bench (not saved). The launcher doesn't track the state; the bench console log shows it, e.g. `The cabin masks are hidden on the bench (not saved).` |

**Quit the bench with Esc in its console window for a clean run.** The bench reads its keys (Esc quits; V, P, A, D; C recentres; M and 1, 2, 3 for the masks) from a console, so the launcher gives it a console window that passes keys to it and says where its output goes. Closing that window ends the bench without a clean shutdown; the launcher itself is not attached to it. If Windows can't give the launcher that console, the bench is started with a console window of its own and no redirection, so its keys still work; its output then stays in that window, and the launcher warns that `bench-console.log` holds only the header and the exit code that time. (It is never started with redirected output and no console input: it could not get Esc and could not quit cleanly.)

The bench runs in `%LOCALAPPDATA%\SimRacingXR\bench`. Its stdout and stderr go to `bench-console.log` through one inherited file handle; the bench inherits nothing else from the launcher except its console input. The log starts with the same `# ...` header as `installer/dev/Start-BenchWithLayer.ps1` and ends with `# exit code N` when the bench exits.

Two read-only boxes show the last 30 lines of the bench console log and of the layer log.

### 4. Recenter (SR-04, SR-14, UT-36)

SimRacingXR's own recenter. Its key is separate from the game's recenter key and is meant to work while the game or the bench has focus: the launcher registers it with Windows (`RegisterHotKey`), so no keyboard code runs in the game.

| Control | What it does |
| --- | --- |
| **Recenter now** | Sends one recenter request, as the hotkey does. |
| Hotkey | The active combination, `Ctrl+Alt+Home` by default. In red instead: why there is none. |
| Centre | What the layer in the game says: restored, set, none saved yet, what to do when it is needed, or why this game has no masks (the last two also at the top of the window). See [HeadsetMenu](../HeadsetMenu/README.md). |
| Last request at | Local time of the last request that was sent, and where it went. The launcher can't see whether it was applied. In red below it: the layer's request file could not be written, or the bench did not get its key, each on its own line. |

**What it does today.** The launcher must stay open (minimised is fine).

- **In a bench started from this launcher:** look straight ahead and press it; the rig moves to your head. The launcher sends the bench its own recentre key (C), and the bench console log shows `Recentred at ...`, or `Recentre ignored: the head is not tracked`. A bench started another way doesn't get the key; press C in its console window.
- **In a game:** with the layer's mode set to `mask` (section 6), the masks of rig.json (section 7) move in front of you as one, each keeping its position from your head, within about a quarter of a second. The layer log shows `Recenter request 1 received` and `Masks recentered on the driver`. In the other modes the layer only logs the request.

**The request.** Each one replaces `%LOCALAPPDATA%\SimRacingXR\config\recenter.request` in one step (`recenter.request.tmp`, written through to the disk, then a rename with POSIX semantics, which works while the layer reads the file, or `MoveFileExW` on a drive without it; a sharing violation or access denied is tried again, 3 tries 10 ms apart). Any change of the file's write time or size is a request; the layer ignores the content. A failed write is not tried again later, since a late recenter would surprise. Holding the key down sends one request. In the code, `LauncherApp::requestRecenter()` does all of this and knows nothing about hotkeys; the button calls it, and so does `LauncherApp::onHotkey(id)`, which gets every `WM_HOTKEY`.

**Changing the key.** Set `recenter.hotkey` in `launcher.json` and start the launcher again. The launcher looks in `%LOCALAPPDATA%\SimRacingXR\config\launcher.json` first, then in `config\launcher.json` beside the exe; a file without a `recenter` section is skipped. An srxr from before this setting refuses a `launcher.json` that has it.

- Write names joined by `+`, in any case: `Ctrl`, `Alt`, `Shift`, `Win`, and exactly one key of `A`-`Z`, `0`-`9`, `F1`-`F24`, `Home`, `End`, `PageUp`, `PageDown`, `Insert`, `Delete`, `Up`, `Down`, `Left`, `Right`, `Space`, `Numpad0`-`Numpad9`.
- At least one of `Ctrl`, `Alt` or `Win` is needed, so a plain driving key can't be taken from the game. `F13`-`F24` can stand alone: ordinary keyboards don't have them, but a Stream Deck or wheel software can send them.
- `Numpad` keys need NumLock on, and are refused together with `Shift` (Windows then sends the arrow and Home keys instead). `Ctrl+Alt+Delete` is refused.
- Pick a combination that the game doesn't use: a game that reads the keyboard directly may still see it.

A bad value, or a combination already taken, shows an error that names the file and the field or the combination; only the hotkey is off then, and **Recenter now** still works.

### 5. Masks in games (SR-01, SR-14, IF-08)

Switches the cabin, wheel and button box masks on and off while a game has focus. As with recenter, the launcher registers the keys with Windows, so no keyboard code runs in the game, and the launcher must stay open (minimised is fine).

**In a game with mode mask**, a switch hides or shows the rig.json masks of its group (section 7) within about a quarter of a second: cabin is the rig's own masks, wheel the fitted wheel's, button box the fitted button box's. A mask switched off in rig.json stays hidden with its switch on. The test box, used without a config folder, is in no group: the switches leave it alone.

| Control | What it does |
| --- | --- |
| Cabin, Wheel, Button box | Ticked: that mask is on. Clicking switches it, as its hotkey does. |
| Hotkey | The active combination: `Ctrl+Shift+1`, `Ctrl+Shift+2`, `Ctrl+Shift+3` by default. In red instead: why there is none. |
| Show outlines | Ticked: a coloured line around each mask, to check that it fits. Masks have no soft edge meanwhile. Off until you switch it on; it has no hotkey, and the bench doesn't follow it. |
| Below the boxes | What the last switch did and when. In red: the file could not be read or written, or the bench did not get its key. In amber: lines of the file that were ignored. |

**The file.** Each switch replaces `%LOCALAPPDATA%\SimRacingXR\config\mask-switches.cfg` in one step, as a recenter request does:

```
# comment
cabin = on
wheel = off
button_box = on
outline = off
hands = on
```

- A missing file or key means on, for `outline` off. The launcher doesn't create the file before the first switch.
- The boxes show what the file holds: it is read at the start, once a second while the section is drawn, and again before each switch. An edit by hand is kept, except its comments and any line that was ignored.
- When the file can't be read or written, or is larger than 4096 bytes, nothing is switched and the boxes stay as they were. The same holds when Windows can't say whether the file is there.
- When the file can't be used from the start, the launcher doesn't know which masks are on in a game: the boxes are greyed out and marked "(unknown)" until the file is fixed or deleted.
- A file that has just gone is looked for once more, 20 ms later, before it counts as missing: an editor may be replacing it.

**The bench** has its own on/off state and doesn't take it from this file. When a bench started from this launcher runs, a switch also sends it its own key (1, 2 or 3), which flips that mask in the bench. The two can differ, for example after a key pressed in the bench's console.

**Changing the keys.** Set `maskHotkeys.cabin`, `.wheel` or `.buttonBox` in `launcher.json` and start the launcher again. The files looked at and the way to write a key are those of `recenter.hotkey` above.

- A missing section or field gives the default. A bad value, or a combination another program has, turns off only that key and shows why; its box still works.
- Two actions can't share a combination. The later one is refused, in the order recenter, cabin, wheel, button box.
- Avoid `Ctrl+Alt` with a digit: `AltGr` on many keyboards sends it.

In the code, `LauncherApp::toggleMaskGroup(group)` does all of this and knows nothing about hotkeys; the boxes and `LauncherApp::onHotkey(id)` both call it.

### 6. Layer mode (test-mask.cfg; M3, SR-14, IT-03)

Writes the `mode` key of `%LOCALAPPDATA%\SimRacingXR\config\test-mask.cfg` (format and keys: `src/varjo/FrameHook/MaskSettings.h`): **off**, **passthrough** or **mask** (mask cuts rig.json's masks into the game's frames). **Mode needs a game restart.** Reload from file reads the file again.

Since M4 the M3 box sliders (hole size, width, height, depth, pitch, roll, yaw, position) are **removed**: the layer ignores `box_center_m`, `box_size_m` and `box_rotation_deg` while rig.json holds the masks, so sliders for them would move nothing. They were removed rather than kept under a collapsed "legacy" node because the only case the layer still uses them, no config folder at all (LOCALAPPDATA unset), is one the launcher can't fix either, and a dead control on the rig invites a wrong test. The box keys already in the file are kept and written back unchanged, so a person can still edit them by hand for that case. launcher.json's `testMaskPanel.ranges` are still read and checked (UT-36) but no longer drawn; they go when the section is next reworked.

The write works as in M3: the file is read as it is now, only the four managed lines are rewritten (the box values as read), every other line is kept byte for byte, and the file is replaced atomically (`test-mask.cfg.tmp`, `MoveFileExW`, retried on a sharing violation). An unreadable file is shown in amber and, at the first mode change, kept as `test-mask.cfg.bak` and replaced by a new one. A key the launcher doesn't know is kept and shown as a warning. `SRXR_MASK_*` environment variables in the game's environment win over the file.

### 7. Masks (rig.json; M4, SR-14, IF-06, IF-08)

Edits `%LOCALAPPDATA%\SimRacingXR\config\rig.json`, the file the layer takes its masks from (format: [src/config/README.md](../../config/README.md)). The layer watches it and applies a change while the game runs, at its next check (`live_reload_ms` in test-mask.cfg, 250 ms by default), when Mode is mask.

| Control | rig.json field | What it does |
| --- | --- | --- |
| Rig | `active_rig` | Shown, not editable; other rigs in the file are kept as they are. |
| **Wheel fitted**, **Button box fitted** | `active_wheel`, `active_button_box` | The active rig's wheels (button boxes) and "(none)". Only the fitted one's masks are listed and drawn. |
| Mask list: checkbox | `enabled` | On: the layer draws it. Off: kept in the file, not drawn. Every mask of the rig, the fitted wheel and the fitted button box, in the order the layer draws them. Click a name to select it. |
| **Export...**, **Import...** (wheel, button box) | the whole wheel or button box | Saves the fitted one with its masks, and a wheel's rim measurement, in a file you choose; adds one from such a file and fits it (M18) |
| **Undo the last rim measurement** | the wheel's masks, and calibration.json | Puts back what was there before the bench saved the last rim, from `calibration-undo.json`. Press it again to undo that (M18) |
| **Hole size** | the shape's sizes | Grows or shrinks the selected mask uniformly, percent of its base sizes (25 % to 300 % by default); as M3, the file holds only base x factor, and selecting a mask starts it at 100 %. |
| Width, Height, Depth (box); Radius, Length (cylinder); Major radius, Minor radius (torus) | `size_m`; `radius_m`, `length_m`; `major_radius_m`, `minor_radius_m` | Base sizes, cm. |
| Facets (cylinder, torus) | `segments`; `major_segments`, `minor_segments` | Facets of the mesh, within the schema's 3 to 256. |
| Margin | `margin_m` | cm; grows the mask on every side. |
| **Turns with the wheel** (a wheel's masks only) | `turns_with_wheel` | The mask turns about the rim's middle with the steering wheel (section 8). For spokes, buttons and a display; a round rim looks the same turned. Needs a rim (torus) in the same wheel. |
| **Light it with a button** | `button` | Click it, then press the button. While that button is held, the mask shows only the real world in the game. The game still gets the press. To see a difference, the mask needs a real world blend below 100 %. |
| **Show legs and pedals** | the rig's `legs` and `pedals` masks | Switches both on, and adds them to a rig that has none (UR-11). Then move and size them like any other. |
| **Key or button** | input.json: `actions` with `mask` | Click **Add**, then press a key, wheel button or button box button: it switches this mask on and off in the game. The list of masks shows it too. **Remove** takes it away (M23). |
| **Left / right**, **Down / up**, **Forward / back** | `position_m` | cm from the rig's centre (-z is forward). - and + go one `headsetMenu.positionStepMeters`; hold them to go on. Ctrl+click the slider to type a number. |
| **Turn**, **Tilt**, **Lean** | `rotation_deg` (yaw, pitch, roll) | Degrees. - and + go one `headsetMenu.turnStepDegrees`. |
| Own soft edge, Own real world blend | the mask's `soft_m`, `real_world` | Off: the key is left out and the rig's value applies. On: starts at the rig's value. |
| Whole rig: **Soft edge**, Soft edge steps, **Real world blend** | `edges.soft_m`, `edges.steps`, `real_world` | Soft edge 0 to the schema's maximum (50 cm), steps 1 to 8, blend 0 to 100 %. |
| Reload from file | | Reads the file again, dropping changes not yet written. |

Below the controls: how many masks the layer draws (amber when none: frames go unmasked with `no_masks`), warnings for masks the layer will leave out (a mask invalid after its margin), and amber notices for values clamped or edits undone.

**Limits and ranges.** The hard limits come from `schemas/rig.schema.json` (the copy built into srxr_config): position ±10 m, rotation ±360°, sizes above 0 up to 5 m, margin and soft edge 0 to 0.5 m, blend 0 to 1, steps 1 to 8, facets 3 to 256. Every edit is rounded to the file's precision (0.1 mm, 0.01°, 0.01 % blend) and clamped to those limits, with a notice naming the field (`/rigs/0/masks/0/size_m/0: 6 is above rig.schema.json's maximum 5; written as 5`). A torus that would stop being a ring (`minor_radius_m + margin_m`, plus its soft edge when above 0, not below `major_radius_m`, which rig.json's check refuses) gets its margin lowered first, then its minor radius, then its major radius raised, one notice per field. The soft edge sliders stop at the widest soft edge every torus using it allows. An edit after which the rig's enabled masks would pass the layer's mesh cap (65536 vertices with their soft rings; rig.json's check refuses such a file) is undone with a notice: turn a mask off, or lower its facets or the soft edge steps. The default rig.json has a hard edge (soft edge 0, as M3); a soft edge is opt-in here. The practical slider ranges are in `launcher.json`, section `rigMaskPanel` (schema: `schemas/launcher.schema.json`): `writeIntervalMs` and `ranges` `holeScalePercent`, `positionCm`, `pitchRollDeg`, `yawDeg`, `sizeCm`, `radiusCm`, `marginCm`. The launcher refuses a section whose ranges leave the schema's limits (or whose largest size times the largest hole size would), naming the field, and the panel then shows the error. Values outside a slider's range are shown as they are, and clamped only when that slider is moved.

**Writing.** As M3: at most once per `writeIntervalMs` (100 ms) while a slider is dragged, once more on release, at once for a click; a failed write stays pending and is tried again every interval. Each write serialises the whole config (`rigToJson`), checks it with the layer's own checks (the embedded schema and `checkRigDocument`, through ConfigLoader) and writes only when it passes, so the launcher never writes a file the layer refuses; then `rig.json.tmp`, written through to the disk so a power cut leaves the old file or the new one, and an atomic replace, retried on a sharing violation. **Comments in rig.json are lost** when the panel writes it (the JSON writer writes none); the panel says so when the file has any. Before each write the panel checks the file is still what it last read or wrote; if it was changed, created or deleted outside the launcher, nothing is written and the panel offers Reload from file or **Overwrite with the panel's values**.

**At start** the panel reads rig.json. No file: the built-in default is shown (the layer uses it too) and the first change creates the file from it. A file that fails to load (not JSON, breaks the schema, a duplicate or unknown id): the error is shown with the field, nothing is editable, and **Replace with defaults** keeps the file as `rig.json.bak` and writes the shipped default; or fix it in an editor and press Reload from file. No `%LOCALAPPDATA%`: the panel says so (the layer then uses the M3 test box).

### 8. Steering wheel (M7, SR-03, SR-14, IF-03, IF-14)

Reads the steering wheel and shares its angle with the layer, which turns the masks marked **Turns with the wheel** in section 7. The launcher must keep running while you drive (minimised is fine). It opens the wheel in the background and non-exclusively, so the game keeps the wheel and its force feedback.

| Control | File | What it does |
| --- | --- | --- |
| Device and angle | | The wheel being read and its angle, positive to the right; in amber why none is read. A wheel that was unplugged is looked for again every 2 seconds. |
| **Device**, **Steering axis**, **The masks turn the wrong way** | input.json: `device`, `axis`, `invert` | The first steering wheel found, or one by name: some wheel bases don't call themselves a wheel. |
| **Steering range** | calibration.json: the wheel's `rotation_range_deg`, or `default_rotation_range_deg` for a wheel that was never calibrated | Degrees from full left to full right, 90 to 2160. Must match the range set in the wheel's own software. |

The angle is read every `poll_ms` (input.json, 2 ms) on a thread of its own. When the launcher stops or the wheel goes, the masks keep the last angle.

### 9. Find in a picture (M7b, SR-20, UT-48)

**Open a picture...** loads a JPEG or PNG and draws a box around each part found. With a trained model (`parts.onnx`, see [tools/part-detector](../../../tools/part-detector/README.md)) that is the wheel and the button box on any background; without one, the one part that stands alone on a plain background, and you say which it is. Type the part's real width, and **Use this size for the ...'s mask** sets its size in `rig.json`. The mask's place doesn't change. The picture is only read, never copied or sent. The limits are launcher.json's `pictureFinder`.

### 10. Headset menu (M5, SR-14, SR-19)

Shows the menu's key, whether the menu is open, the graphics adapter it is drawn on, and in red why there is no menu or which key can't be used. The menu, its keys, moving one mask or all of them, and its settings: [HeadsetMenu](../HeadsetMenu/README.md). A refused `headsetMenu.hotkey` or a broken game list turns only the menu off.

### 11. All settings (M18, SR-14, IF-08, UT-22)

Every setting of the seven config files, as their schemas describe them ([Editor](../Editor/README.md)). Choose a file, open its parts, and point at a setting to read what it does. Nothing is written until you click **Save**. A wrong value is named at once and keeps **Save** grey; **Undo changes** goes back to the file. If the file changed meanwhile, nothing is saved and the window says so.

### 12. Run log (IF-09, "Proof of a working change")


| Control | What it does |
| --- | --- |
| Varjo Base version | Prefilled from the status (`n/a` when unknown); edit it if needed ("Use detected" puts the detected one back). |
| Warm-up s | Summary windows earlier than this are skipped (default 5). |
| **Write run log** | Parses the layer log, judges the run with diagnostics' RunHealth (commit and branch from the build, target `bench`, date UTC now), and writes `logs\run-YYYYMMDD-HHMMSS.log` with the bench console and layer log and the summary last. Shows PASS or FAIL with the reasons. |
| **Open logs folder** | Opens `%LOCALAPPDATA%\SimRacingXR\logs` in Explorer. |
| Copy path | Copies the run log's path. |

Before writing, it checks for a stale or partial run and asks for a second click ("Write run log anyway") when: the bench was last started without the layer, the launcher didn't start the bench, the layer log is missing or was last written before the bench started, or the bench still runs. Confirmed warnings are written into the run log header.

For a pull request, copy the run log to `tests/results/runs/<branch with / as ->.log`.

## Code

| File | What | Platform |
| --- | --- | --- |
| `LauncherLogic.{h,cpp}` | Bundle paths, the bench's environment block, command line and console header, headlines, run log checks and header | Portable C++17, unit-testable (`srxr_launcher_logic`) |
| `TestMaskFile.{h,cpp}` | test-mask.cfg: parse, merge, serialise, atomic write (replace behind a seam), the write throttle, the hole size model | Portable C++17, unit-testable (`srxr_test_mask_logic`) |
| `TestMaskPanelConfig.{h,cpp}` | The `testMaskPanel` section of launcher.json: checks and the lookup | Portable C++17, unit-testable (`srxr_test_mask_logic`, uses `JsonValue` from `srxr_config` through `srxr_cli_logic`) |
| `RigMaskEditor.{h,cpp}` | rig.json: read with the layer's checks, the editor (selection, hole size model, rounding, clamping to the schema), layer warnings, checked write with the changed-outside check, Replace with defaults | Portable C++17, unit-testable (`srxr_test_mask_logic`, uses `srxr_config`) |
| `RigMaskStore.{h,cpp}` | rig.json as the window and the headset menu share it: reading it again, the write throttle, changes made outside | Portable C++17, unit-testable (`srxr_test_mask_logic`) |
| `RigMaskPanelConfig.{h,cpp}` | Limits from rig.schema.json and the `rigMaskPanel` section of launcher.json: checks and the lookup | Portable C++17, unit-testable (`srxr_test_mask_logic`) |
| `FileAccess.{h,cpp}` | Reading a file (also only its first bytes) and replacing one in one step, behind seams | Portable C++17, unit-testable (`srxr_launcher_logic`) |
| `RecenterHotkey.{h,cpp}` | The recenter request file's path and text, the hotkey's text, and the `recenter` section of launcher.json | Portable C++17, unit-testable (`srxr_recenter_logic`) |
| `LauncherSection.{h,cpp}` | Which launcher.json a section is taken from, for `recenter` and `maskHotkeys` | Portable C++17, unit-testable (`srxr_recenter_logic`) |
| `MaskHotkeys.{h,cpp}` | The `maskHotkeys` section, its defaults, and refusing a hotkey used twice | Portable C++17, unit-testable (`srxr_recenter_logic`) |
| `MaskSwitchFile.{h,cpp}` | The mask groups and the text of `mask-switches.cfg` | Portable C++17, unit-testable (`srxr_launcher_logic`) |
| `MaskSwitchStore.{h,cpp}` | The state in `mask-switches.cfg` and the actions that switch one group or set it | Portable C++17, unit-testable (`srxr_launcher_logic`) |
| `../Profiles/RigProfiles.{h,cpp}` | Adding, copying, renaming and removing rigs, wheels, button boxes and masks, and what calibration.json needs with it (UT-43) | Portable C++17 (`srxr_setup_logic`) |
| `../Setup/SetupCheck.{h,cpp}` | The **Setup** list: for each saved part ready, not set up, can't be read or set up again, and what to do next (UT-41) | Portable C++17 (`srxr_setup_logic`) |
| `../Buttons/ButtonMapping.{h,cpp}` | **Buttons and keys**: `actions` of input.json, what counts as a press, and the thread that listens (M8c, UT-37) | Portable C++17 (`srxr_button_logic`) |
| `../Buttons/ButtonInputsWin.{h,cpp}` | The same through DirectInput 8 and the key state; the game gets every press too | Windows |
| `WheelReader.{h,cpp}` | Which wheel to read, its angle, the thread that shares it, and its settings in input.json and calibration.json | Portable C++17, unit-testable (`srxr_wheel_logic`) |
| `WheelDeviceWin.{h,cpp}` | The wheel through DirectInput 8 | Windows |
| `StatusWorker.{h,cpp}` | The once-a-second status query on its own thread | Windows |
| `BenchProcess.{h,cpp}` | Starting, quitting and force-stopping the bench | Windows |
| `WinUtil.{h,cpp}` | UTF-8/UTF-16, environment, file times, atomic file replace, system hotkeys, Explorer, clipboard | Windows |
| `LauncherApp.{h,cpp}` | The ImGui window | Windows |
| `main.cpp` | Win32 window, D3D11 device, ImGui loop | Windows |

## Build

Windows, x64 MSVC, CMake 3.20 or later. Dear ImGui v1.91.8 (MIT) is fetched at configure time; offline, add `-DFETCHCONTENT_SOURCE_DIR_IMGUI=<checkout>`.

```
cmake -S src/frontend -B build/frontend -A x64 -DSRXR_BUILD_COMMIT=<short sha> -DSRXR_BUILD_BRANCH=<branch>
cmake --build build/frontend --config Release --target SimRacingXR_Launcher srxr_runlog
```

The exe is `build/frontend/Release/SimRacingXR_Launcher.exe`, with `config\launcher.json` beside it (copied by srxr's build, which the launcher's build runs first); `srxr_runlog.exe` is in `build/frontend/diagnostics/Release/`. On other platforms the project builds only the portable libraries (`srxr_launcher_logic`, `srxr_cli_logic`, `srxr_recenter_logic`, `srxr_test_mask_logic`, `srxr_menu_logic`).

Built this way (src/frontend as the top-level project), every target uses the static C++ runtime (`/MT`, `/MTd` in Debug), so both exes run on a rig whatever `msvcp140.dll` it has: a VS 17.10 or later build against the DLL runtime crashes in `std::mutex` with an older one. When tests/unit adds this folder, the runtime is left to it (`/MD`, matching GoogleTest).
