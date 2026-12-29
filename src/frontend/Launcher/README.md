# SimRacingXR_Launcher

Owner: frontend-dev. Milestone M1: the bench runs on the Varjo XR-4 with our OpenXR API layer loaded. Plan IDs: IF-09 (status and run log from diagnostics), IF-10 (layer registration and the per-process enable variable), IT-01 (bench with the layer), and groundwork for the ConfigEditor (same Dear ImGui Win32 + D3D11 setup). The recenter hotkey serves SR-04, SR-14 and UT-36; the mask switches for games serve SR-01, SR-14 and IF-08. Milestone M3 adds the Test mask panel (SR-14, IT-03).

A small window that shows at a glance whether the **Varjo XR-4** is running and whether **SimRacingXR** is running, registers the layer, starts the bench with or without it, recenters with its own hotkey, switches the masks in games on and off with hotkeys, sizes, tilts and moves the layer's test mask box while the game runs, and writes the run log a pull request carries.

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
| `bench\` | The bench's working directory (it writes `rig_calibration.txt` there) |
| `logs\bench-console.log` | The bench's stdout and stderr, truncated at each start; the run before is kept as `bench-console.prev.log` (if that move fails twice, 250 ms apart, a warning says the previous log is overwritten) |
| `logs\SimRacingXR_Layer.log` | The layer's own log (written by the layer, read here) |
| `logs\run-YYYYMMDD-HHMMSS.log` | Run logs written by the launcher (UTC time stamp) |
| `config\test-mask.cfg` | The layer's test mask box, written by the Test mask panel (`.bak`: an unreadable one it replaced; `.tmp`: a write in progress) |
| `config\recenter.request` | One line, replaced at each recenter request (UTC time and a counter); the layer watches it (`.tmp`: a write in progress) |
| `config\mask-switches.cfg` | Which masks are on in games; replaced at each switch and read by the layer (`.tmp`: a write in progress) |

It reads the Test mask panel's ranges and defaults from `launcher.json`, looked for where srxr looks: `%LOCALAPPDATA%\SimRacingXR\config\launcher.json`, then `config\launcher.json` beside the exe (the build puts srxr's copy there). A copy without a `testMaskPanel` section is skipped for the next, so an older personal copy doesn't hide the bundled one; a broken copy is refused, not skipped.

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
| Masks: Cabin (1), Wheel (2), Button box (3) | Sends 1, 2 or 3: switches that one mask on or off. The launcher doesn't track the state; the bench console log shows it, e.g. `Masks: cabin OFF, wheel ON, button box ON`. |

**Quit the bench with Esc in its console window for a clean run.** The bench reads its keys (Esc quits; V, P, A, D; C recentres; M and 1, 2, 3 for the masks) from a console, so the launcher gives it a console window that passes keys to it and says where its output goes. Closing that window ends the bench without a clean shutdown; the launcher itself is not attached to it. If Windows can't give the launcher that console, the bench is started with a console window of its own and no redirection, so its keys still work; its output then stays in that window, and the launcher warns that `bench-console.log` holds only the header and the exit code that time. (It is never started with redirected output and no console input: it could not get Esc and could not quit cleanly.)

The bench runs in `%LOCALAPPDATA%\SimRacingXR\bench`. Its stdout and stderr go to `bench-console.log` through one inherited file handle; the bench inherits nothing else from the launcher except its console input. The log starts with the same `# ...` header as `installer/dev/Start-BenchWithLayer.ps1` and ends with `# exit code N` when the bench exits.

Two read-only boxes show the last 30 lines of the bench console log and of the layer log.

### 4. Recenter (SR-04, SR-14, UT-36)

SimRacingXR's own recenter. Its key is separate from the game's recenter key and is meant to work while the game or the bench has focus: the launcher registers it with Windows (`RegisterHotKey`), so no keyboard code runs in the game.

| Control | What it does |
| --- | --- |
| **Recenter now** | Sends one recenter request, as the hotkey does. |
| Hotkey | The active combination, `Ctrl+Alt+Home` by default. In red instead: why there is none. |
| Last request at | Local time of the last request that was sent, and where it went. The launcher can't see whether it was applied. In red below it: the layer's request file could not be written, or the bench did not get its key, each on its own line. |

**What it does today.** The launcher must stay open (minimised is fine).

- **In a bench started from this launcher:** look straight ahead and press it; the rig moves to your head. The launcher sends the bench its own recentre key (C), and the bench console log shows `Recentred at ...`, or `Recentre ignored: the head is not tracked`. A bench started another way doesn't get the key; press C in its console window.
- **In a game:** with the test mask's mode set to `mask` (section 6), the test box moves in front of you, within about a quarter of a second. The layer log shows `Recenter request 1 received` and `Box recentered on the driver`. In the other modes the layer only logs the request.

**The request.** Each one replaces `%LOCALAPPDATA%\SimRacingXR\config\recenter.request` in one step (`recenter.request.tmp`, then a rename with POSIX semantics, which works while the layer reads the file, or `MoveFileExW` on a drive without it; a sharing violation or access denied is tried again, 3 tries 10 ms apart). Any change of the file's write time or size is a request; the layer ignores the content. A failed write is not tried again later, since a late recenter would surprise. Holding the key down sends one request. In the code, `LauncherApp::requestRecenter()` does all of this and knows nothing about hotkeys; the button calls it, and so does `LauncherApp::onHotkey(id)`, which gets every `WM_HOTKEY`.

**Changing the key.** Set `recenter.hotkey` in `launcher.json` and start the launcher again. The launcher looks in `%LOCALAPPDATA%\SimRacingXR\config\launcher.json` first, then in `config\launcher.json` beside the exe; a file without a `recenter` section is skipped. An srxr from before this setting refuses a `launcher.json` that has it.

- Write names joined by `+`, in any case: `Ctrl`, `Alt`, `Shift`, `Win`, and exactly one key of `A`-`Z`, `0`-`9`, `F1`-`F24`, `Home`, `End`, `PageUp`, `PageDown`, `Insert`, `Delete`, `Up`, `Down`, `Left`, `Right`, `Space`, `Numpad0`-`Numpad9`.
- At least one of `Ctrl`, `Alt` or `Win` is needed, so a plain driving key can't be taken from the game. `F13`-`F24` can stand alone: ordinary keyboards don't have them, but a Stream Deck or wheel software can send them.
- `Numpad` keys need NumLock on, and are refused together with `Shift` (Windows then sends the arrow and Home keys instead). `Ctrl+Alt+Delete` is refused.
- Pick a combination that the game doesn't use: a game that reads the keyboard directly may still see it.

A bad value, or a combination already taken, shows an error that names the file and the field or the combination; only the hotkey is off then, and **Recenter now** still works.

### 5. Masks in games (SR-01, SR-14, IF-08)

Switches the cabin, wheel and button box masks on and off while a game has focus. As with recenter, the launcher registers the keys with Windows, so no keyboard code runs in the game, and the launcher must stay open (minimised is fine).

**The game layer in this version reads the switches but draws no cabin, wheel or button box mask until milestone M4**, so nothing changes in a game yet. The test box (section 6) is not one of them: the switches leave it alone.

| Control | What it does |
| --- | --- |
| Cabin, Wheel, Button box | Ticked: that mask is on. Clicking switches it, as its hotkey does. |
| Hotkey | The active combination: `Ctrl+Shift+1`, `Ctrl+Shift+2`, `Ctrl+Shift+3` by default. In red instead: why there is none. |
| Below the boxes | What the last switch did and when. In red: the file could not be read or written, or the bench did not get its key. In amber: lines of the file that were ignored. |

**The file.** Each switch replaces `%LOCALAPPDATA%\SimRacingXR\config\mask-switches.cfg` in one step, as a recenter request does:

```
# comment
cabin = on
wheel = off
button_box = on
```

- A missing file or key means on. The launcher doesn't create the file before the first switch.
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

### 6. Test mask (M3; SR-14, IT-03)

Writes `%LOCALAPPDATA%\SimRacingXR\config\test-mask.cfg`, the file the layer reads its test box from (format and keys: `src/varjo/FrameHook/MaskSettings.h`). The layer picks up the box's size, tilt and position while the game runs, at its next check of the file (every `live_reload_ms`, see `MaskSettings.h`); **mode needs a game restart**.

| Control | File key | What it does |
| --- | --- | --- |
| Mode (off / passthrough / mask) | `mode` | What the layer does with the game's frames. Takes effect at the next game start. |
| **Hole size** | `box_size_m` | Grows or shrinks the whole box uniformly, as a percent of the base size (25 % to 300 % by default). |
| Width, Height, Depth | `box_size_m` | The base size per axis, in cm. |
| **Pitch** (tilt forward/back), **Roll** (tilt sideways), **Yaw** (turn) | `box_rotation_deg` | Degrees; pitch and roll -90 to 90, yaw -180 to 180 by default. The file holds yaw, pitch, roll. |
| Position (box centre), collapsed: x (right), y (up), z (back) | `box_center_m` | cm, from your head at the last recenter (-z is forward). |
| **Reset to defaults** | all box keys | Size, hole size, tilt and position back to the defaults. Mode is kept: it needs a restart and is a choice of its own. |
| Reload from file | | Reads the file again (e.g. after editing it by hand), dropping changes not yet written. |

Below the sliders, grey lines show the exact values written (`box_size_m = ...`). **Size limit:** the layer refuses a whole file with a size above its limit (`kMaxMaskBoxSizeM`, 5 m), so each written size is clamped to `maxBoxSizeM` (5.0) and the panel says so in amber. The shipped ranges can't reach it (150 cm x 300 % = 4.5 m), and the launcher refuses ranges that could; a larger base read from the file can, and is clamped. A file with a size above the limit counts as unreadable, as it does for the layer.

**The size model.** The file holds only the resulting size: `box_size_m = base size x hole size %`. The panel keeps the base size per axis and the factor; when it reads the file, the base is the size found there and the factor starts at 100 %. So the layer needs no new key, nothing is hidden in the launcher, and a size typed into the file by hand shows up as it is.

**Writing.** While a slider is dragged, the file is written at most once per `writeIntervalMs` (100 ms), and once more when it is released (a write that fails stays pending and is tried again every `writeIntervalMs`, with the error shown in red until it succeeds); a mode change, Reset and a typed value (Ctrl+click) are written at once. Each write reads the file as it is now, rewrites only the four lines it manages (`mode`, `box_center_m`, `box_size_m`, `box_rotation_deg`; a comment on such a line is kept, a key given twice gets the value on every line), appends the ones missing and keeps every other line byte for byte. It writes `test-mask.cfg.tmp` in the same folder and replaces the file with it in one step (`MoveFileExW` with `MOVEFILE_REPLACE_EXISTING`), creating the folder if needed, so the layer never reads half a file; the file is never truncated and rewritten in place. The layer opens the file briefly when it sees a change, so a replace that fails with a sharing violation or access denied is tried again (3 tries, 10 ms apart) before the error is shown; the temp file is removed when it still fails. Numbers are written with a `.` whatever the Windows locale, metres to 0.1 mm and degrees to 0.01.

**At start** the panel reads the file to set the sliders. No file: the defaults are shown and the file is created at the first change. A file that doesn't parse (a line without `=`, a bad value for a managed key): the error is shown in amber with the defaults, and the file is left alone until a value is changed; then it is copied to `test-mask.cfg.bak` and replaced by a new one, and the panel says so. A key the launcher doesn't know is kept and shown as a warning (the layer refuses the whole file for a key it doesn't know either). Values outside a slider's range are shown as they are, and clamped only when that slider is moved.

`SRXR_MASK_*` environment variables in the game's environment win over the file (see `MaskSettings.h`); the panel doesn't see them.

**Ranges and defaults** are in `launcher.json`, section `testMaskPanel` (schema: `schemas/launcher.schema.json`), not in the code: `writeIntervalMs`, `maxBoxSizeM` (5.0, the layer's limit), the `defaults` (mode passthrough; centre 0, -0.35, -0.5 m; size 0.6, 0.35, 0.4 m; rotation 0, 0, 0, which must match the layer's defaults in `MaskSettings.cpp`) and the `ranges` (`holeScalePercent`, `boxSizeCm`, `boxCenterCm`, `pitchRollDeg`, `yawDeg`, each `min` and `max`). The launcher refuses a bad section with the field named (each range min < max, the defaults inside their ranges and at most `maxBoxSizeM`, `holeScalePercent` including 100, `boxSizeCm.max` x `holeScalePercent.max` at most `maxBoxSizeM`), and the panel then shows the error instead of the sliders.

### 7. Run log (IF-09, "Proof of a working change")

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
| `TestMaskPanelConfig.{h,cpp}` | The `testMaskPanel` section of launcher.json: checks and the lookup | Portable C++17, unit-testable (`srxr_test_mask_logic`, uses `JsonValue` from `srxr_cli_logic`) |
| `FileAccess.{h,cpp}` | Reading a file (also only its first bytes) and replacing one in one step, behind seams | Portable C++17, unit-testable (`srxr_launcher_logic`) |
| `RecenterHotkey.{h,cpp}` | The recenter request file's path and text, the hotkey's text, and the `recenter` section of launcher.json | Portable C++17, unit-testable (`srxr_recenter_logic`) |
| `LauncherSection.{h,cpp}` | Which launcher.json a section is taken from, for `recenter` and `maskHotkeys` | Portable C++17, unit-testable (`srxr_recenter_logic`) |
| `MaskHotkeys.{h,cpp}` | The `maskHotkeys` section, its defaults, and refusing a hotkey used twice | Portable C++17, unit-testable (`srxr_recenter_logic`) |
| `MaskSwitchFile.{h,cpp}` | The mask groups and the text of `mask-switches.cfg` | Portable C++17, unit-testable (`srxr_launcher_logic`) |
| `MaskSwitchStore.{h,cpp}` | The state in `mask-switches.cfg` and the action that switches one group | Portable C++17, unit-testable (`srxr_launcher_logic`) |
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

The exe is `build/frontend/Release/SimRacingXR_Launcher.exe`, with `config\launcher.json` beside it (copied by srxr's build, which the launcher's build runs first); `srxr_runlog.exe` is in `build/frontend/diagnostics/Release/`. On other platforms the project builds only the portable libraries (`srxr_launcher_logic`, `srxr_cli_logic`, `srxr_recenter_logic`, `srxr_test_mask_logic`).

Built this way (src/frontend as the top-level project), every target uses the static C++ runtime (`/MT`, `/MTd` in Debug), so both exes run on a rig whatever `msvcp140.dll` it has: a VS 17.10 or later build against the DLL runtime crashes in `std::mutex` with an older one. When tests/unit adds this folder, the runtime is left to it (`/MD`, matching GoogleTest).
