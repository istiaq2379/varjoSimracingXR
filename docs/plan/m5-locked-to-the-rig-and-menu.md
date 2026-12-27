# Plan: M5, locked to the rig, and the menu in the headset

Milestone M5. Two parts that share the launcher's hotkeys but can land apart:

- **A. Rig anchor.** The existing recenter key (Ctrl+Alt+Home) moves the rig masks, the centre is kept after a restart, and a Varjo recentre should not move the masks. No marker on the rig.
- **B. Menu in the headset.** Pressing I in iRacing (OpenXR mode) shows SimRacingXR's own interface as a panel in the headset; pressing it again hides it. First version: masks on or off, recenter, and moving each mask by itself or all together.

Serves SR-01, SR-04, SR-07, SR-11, SR-14, SR-19; IF-04, IF-08, IF-12; UT-11, UT-12, UT-15, UT-38, UT-39; IT-05, IT-18, ST-04.

Base: the plan and the parts that stand alone start from main. The hook-up needs M4 joined with main and M3 (`varjo-xr4-integration-dev/m3-merge-main`), because the rig masks exist only in M4 and the code that moves a mask on recenter comes from M3. If that merge already makes the recenter key move the rig masks, A3 only changes which space the centre is kept in. New code goes in new files, so the hook-up into existing files stays small and comes last.

## Part A: rig anchor

### How it works

1. At session start the layer creates its own STAGE reference space, when the runtime lists STAGE.
2. On a recenter request the anchor becomes the level head pose (position, and yaw only), as in `m3-recenter`, stored as a pose **in stage space**.
3. Each frame the layer locates STAGE in the space the game draws in. Rig pose in the game's space = stage in game space x anchor in stage space. A recentre changes the first factor by the opposite of what it does to the game's space, so the masks stay where they are.
4. The anchor is saved after each recenter while it is held in STAGE, off the frame path, and read at session start. It has its own file, `rig-anchor.json`, written only by the layer. `calibration.json` stays with the bench, so neither has to keep the other's sections when it saves.
5. A recenter needs STAGE located in the same frame as the head pose. If it isn't, the request waits for the next frame that has both. After 3 s without STAGE the request is taken in the game's space instead, and that centre isn't saved; the next recenter with STAGE goes back to STAGE. When the runtime reports a recentre, the layer drops the held pose at the change time (`forgetHeldPose`).
6. When the runtime reports that STAGE itself moved, and how far, the anchor moves back by as much at the change time and is saved again. If it doesn't say how far, the anchor stays and the log says it may be off.

### What a game start does

After one setup nothing has to be pressed.

| What there is | Masks | The launcher |
| --- | --- | --- |
| A saved centre and STAGE | At the saved centre, as soon as STAGE is located, and nowhere else before | Says it is restored |
| A saved centre, but STAGE isn't located for 3 s | None until it is, or until the recenter key | Asks for a recenter |
| A damaged file, or no STAGE at all | None until the recenter key | Asks for a recenter |
| STAGE, and no saved centre yet | At the start position, as in M4 | Says that none is saved yet |
| Masking is set to off, or can't work in this game | None | Says so, and doesn't ask for a recenter |

The layer writes this to `layer-state.json` (IF-08), with whether the headset menu can be shown.

The OpenXR spec allows a system recentre to move LOCAL. STAGE changes only when its own origin or bounds are redefined, and that comes with an event too.

### Not proven yet

Varjo's documentation doesn't say whether the XR-4 runtime offers STAGE, or what a Varjo recentre does to it. The first rig run settles it (IT-05): the layer logs the reference spaces it finds, and the pose of STAGE in the game's space before and after a recentre.

If STAGE is missing:

- The anchor is held in the game's space. The runtime's reference space change event carries the offset when `poseValid` is true, and the layer applies it. When the offset isn't known, or the game goes on in a space the layer can't relate to the one before, there are no masks until the recenter key.
- A centre can't be kept, since LOCAL starts at the headset's position when the game starts (Varjo Base 4.13 and later). There are no masks until the person presses the key, once per session, and the launcher asks for it.

If STAGE moves with a Varjo recentre, the event for STAGE decides: with an offset the layer corrects the centre by itself. Without an event the masks move along, and the log shows the jump.

- Persisted spatial anchors (Varjo Base 4.16 and later) are the next thing to try.

### Steps

| Step | Owner | Files | What | Tests |
| --- | --- | --- | --- | --- |
| A1 | model-algorithm-dev | new `src/detection/Anchoring/` | `RigAnchor`: set from a head pose, rig pose from "anchor space in game space", hold the last good pose while tracking is lost | UT-11 |
| A2 | model-algorithm-dev | same | Anchor to and from text without loss; a damaged or non-finite one is refused | UT-12 |
| A3 | varjo-xr4-integration-dev | `src/varjo/FrameHook/` | Create and locate STAGE, log the spaces, act on `recenterRequests()`, use the rig pose when drawing the masks | UT-15 |
| A4 | varjo-xr4-integration-dev | `src/varjo/FrameHook/` | Save and load the anchor off the frame path, replacing the file in one step | UT-12, UT-15 |

## Part B: menu in the headset

### How it is drawn

The launcher already has the interface (Dear ImGui on D3D11), the hotkeys and the files that change the masks. So the launcher draws the menu and the layer only shows it:

1. The launcher draws the menu into a D3D11 texture shared between processes.
2. A small block of shared memory says whether the menu is open, its size, and a number that goes up with each new picture.
3. The layer copies a new picture into its own swapchain and adds one quad layer to the game's frame in `xrEndFrame`.

No interface code and no keyboard code runs inside the game. If the launcher closes or crashes, the panel disappears and the game carries on (SR-11).

Rules for the layer:

- It never waits. The shared texture is taken with a zero timeout; if it is busy, the last picture stays for a frame.
- The copy runs inside xrEndFrame on the game's immediate context, which isn't thread-safe. The layer compares the thread with the one that releases the eye images; if they differ, there is no panel in that session, and the log says so.
- It adds the quad only when the runtime's layer limit has room for it.
- If the runtime refuses the frame, the layer sends the frame again without the panel. If that goes through, or the runtime had already ended the refused frame, the panel is off for the session. Masking must not be blamed for a panel error.
- When the layer can't show the panel in a session, it says so in `layer-state.json` (`menu` is `off`, with the reason). The launcher then doesn't open the menu or take its keys.
- The panel also works in passthrough mode and with every mask off, so the menu can switch masks on.

**Where it appears:** in front of the driver at the moment it opens, level and a little below eye height, and it stays there until it closes. Distance, height and size are settings.

### How it is operated

| Key | Does | Taken from the game |
| --- | --- | --- |
| I | Opens and closes the menu | While iRacing is in front |
| Up, Down | Choose a line | Only while the menu is open |
| Left, Right | Change the value or switch | Only while the menu is open |
| Enter | Press the button on that line | Only while the menu is open |

Outside iRacing every key types as usual: the launcher registers them only while iRacing's window is in front, and gives them back when it isn't. The key is `headsetMenu.hotkey` in `launcher.json`, like the recenter key. A key without Ctrl, Alt or Win is refused today, so this section alone allows one.

The menu also opens by itself, on the Recenter line, when the layer says a centre is needed: once per game process, and only while that game is in front. It closes when the centre is there or masking turns out to be off, unless the person closed and opened it meanwhile.

**Moving masks** (decided on 27 December 2026: every mask must be movable on its own). One line chooses the mask: each mask fitted now, by its name in `rig.json`, and "All masks" last. The three position lines then move only that one. Every move is written to `rig.json`, so the layer shows it while the menu is open and the next game start loads it. While the menu is shown the layer looks at `rig.json` every 100 ms instead of every 250 ms, so a mask follows a held key. The first choice is a single mask, so all of them move together only when that is chosen.

Mouse and wheel buttons are not in the first version. Wheel buttons come with M8c.

### The I key in iRacing

Decided on 27 December 2026: the menu key is I. iRacing's keyboard page lists I as Ignition by default, but on this rig Ignition is on a wheel or joystick button instead. On a rig that still has the default, two things follow:

- **While the launcher owns the key**, Windows doesn't send it to iRacing as a normal key press. iRacing may read the keyboard another way (raw input or DirectInput) and still see it, so opening the menu could switch the engine off. IT-18 confirms on this rig, in a test session, that I no longer touches the ignition.
- **Chat:** the letter i can't be typed in iRacing's chat while the key is registered. This applies on this rig too.

The fix there is to move Ignition in iRacing's options, or to pick another menu key.

### Cost

A 1024 x 768 panel at 4 bytes a pixel is about 3 MB per image, so roughly 9 MB for a three-image swapchain plus 3 MB shared, inside the 256 MB budget (SR-08). A copy happens only when the picture changes. Closed, the layer reads one number per frame. The runtime's own cost for one more quad layer isn't known; IT-18 measures it against SR-07.

### Steps

| Step | Owner | Files | What | Tests |
| --- | --- | --- | --- | --- |
| B1 | frontend-dev | new `HeadsetMenu/MenuHotkey`, `launcher.json`, its schema | `headsetMenu` section: hotkey (I), panel size, distance and height | UT-39 |
| B2 | frontend-dev | new `HeadsetMenu/MenuModel` | The lines, the selection and what each key does, with no Windows or ImGui code | UT-39 |
| B3 | varjo-xr4-integration-dev, agreed with frontend-dev | new shared header | IF-12: the shared memory block and the texture's name, with a version number | UT-38 |
| B4 | varjo-xr4-integration-dev | new `src/varjo/HeadsetPanel/` | Open the texture, own swapchain, quad layer, fall back without the panel | UT-38 |
| B5 | frontend-dev | launcher | Draw the menu to the shared texture; take and give back keys with the game's focus | UT-39 |
| B6 | integration-tester | `tests/integration/` | IT-18 checklist | IT-18 |

## Order

A1, A2, B1 and B2 stand alone: plain C++ with unit tests, no headset, new files. A3, A4, B3, B4 and B5 change M4's files, so they need M4 as the base. The rig run (IT-05 and IT-18 together) comes last.
