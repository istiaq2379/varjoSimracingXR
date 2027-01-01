# HeadsetMenu

Owner: frontend-dev. Milestone M5; SR-14, SR-19, UT-39. The menu shown as a panel in the headset ([plan](../../../docs/plan/m5-locked-to-the-rig-and-menu.md), part B).

SimRacingXR_Launcher draws the menu and registers its keys; the layer only shows the picture ([HeadsetPanel](../../varjo/HeadsetPanel/README.md), IF-12). The launcher must stay open; minimised is fine.

## Keys

| Key | Menu closed | Menu open |
| --- | --- | --- |
| `headsetMenu.hotkey` (`Shift+Down`) | Opens the menu, on its first line | Closes it |
| Up, Down | Nothing | Choose a line; wraps around at the ends |
| Left, Right | Nothing | A mask: off, on. Mask to move: the one before, the next. A position line: Left moves one step left, down or forward; Right moves one step right, up or back. A turn line: Left turns one step left or down; Right one step right or up. A key line: Left removes its keys |
| Enter | Nothing | Recenter or Close: presses it. A mask: flips it. Mask to move: the next. A key line: asks for a key or button |

Lines: Cabin mask, Wheel mask, Button box mask, Show outlines, Recenter, Mask to move, Left / right, Down / up, Forward / back, Turn (yaw), Tilt (pitch), Lean (roll), Key for this mask, Key for the desktop, Wheel fitted, Button box fitted, Settings of, Part, Setting, Value, Close. Ten fit in the picture; it scrolls, and says at the top that there is more.

- The menu key is registered only while a game from `launcher.json` is in front (`games[].layerProcess`; without one, the exe srxr starts), and the other keys only while the menu is open as well. They are given back when another window comes to the front, the menu closes or the launcher ends.
- The launcher makes the menu's texture when it starts and announces it with the menu closed, so the layer prepares for it before the first opening. The first picture and the opening are published together. If the texture can't be made at the start, the window says so and the first opening tries again.
- Holding Left or Right repeats; the other keys act once per press.
- When the menu key contains one of the menu's own keys, as Shift+Down does, that key does nothing by itself until it has been let go. So letting go of Shift before Down doesn't move the selection.
- When the game loses focus the menu stays open without its keys, and says so. When the game ends, it closes.
- A key that another program has is reported in the launcher's window, and in the menu when it is open.

## When the centre is needed

The layer says in `%LOCALAPPDATA%\SimRacingXR\layer-state.json` whether it could restore the rig's centre; the launcher looks twice a second. While it says `needed`, the menu and the top of the launcher's window say "Sit in your driving position and press Ctrl+Alt+Home" (the recenter key), with the layer's reason. `needed` means that the saved centre can't be used, or that the headset offers no place fixed in the room; there are no masks until the key is pressed.

The menu also opens by itself then, on the Recenter line, once per game process and only when that game is in front. It closes when the centre is there or masking is off, unless you closed and opened it with the key meanwhile. A file that is missing, damaged or of another version, or whose game no longer runs, is ignored.

`off` means that masking is off or can't work in this game, so a recenter wouldn't help and the launcher doesn't ask for one. The top of the window, its Recenter section and an open menu then say "No masks in this game." with the layer's reason. In the menu, the result of a key press shows first, until you choose another line. If masking comes back and the centre is `needed`, a menu that `off` had closed opens by itself again.

The file also says whether this game can show the menu: `"menu": "off"`, with a `menu_reason`. The menu then closes and doesn't open, and all keys, the menu key too, stay with the game. The launcher's window shows the reason, or "The menu can't be shown in this game." when there is none. A file without `menu` means on.

## What the lines do

| Line | Does |
| --- | --- |
| Cabin, Wheel, Button box mask | Sets that switch in `mask-switches.cfg`, as the launcher's hotkeys do. Nothing is written when it is already so |
| Show outlines | Sets `outline` there: a coloured line around each mask, to check that it fits |
| Recenter | The same request as the recenter hotkey |
| Mask to move | Chooses what the next lines are about: one of the masks fitted now (the rig's own, then the wheel's, then the button box's), or All masks, the last choice |
| Left / right (X), Down / up (Y), Forward / back (Z) | Moves the chosen mask in `rig.json`, and no other |
| Turn (yaw), Tilt (pitch), Lean (roll) | Turns the chosen mask about its own middle (M23). Masks turn one at a time, so with All masks these lines do nothing |
| Key for this mask | The keys and buttons that switch the chosen mask on and off, or all masks (M23) |
| Key for the desktop | The same for the desktop in the headset |
| Wheel fitted, Button box fitted | The one before or the next of the rig's wheels or button boxes, with its own masks (M18) |
| Settings of | Chooses a config file (M18) |
| Part, Setting | Chooses a part of it, such as one mask, and a setting of that part. The setting's description shows below |
| Value | Changes that setting one step and saves the file at once. Enter is the same as Right |

**Settings (M18).** The last four lines come from the files' schemas ([Editor](../Editor/README.md)), so every switch, choice and number is there. Names and other texts, and settings that aren't in the file yet, can only be changed in the launcher's window. Lengths in metres change by `positionStepMeters`, whole numbers by 1, others by about a hundredth of their range. The menu says when the change counts: `rig.json` at once, some files only at the next start.

**Mask to move.** The first mask is chosen when the launcher starts; after that the choice is kept until the launcher closes. Masks show their name from `rig.json`, else their id, and the owner too when two read the same. "(off)" means that the mask isn't drawn now; it can still be moved, and the menu says why it is off. A long name is cut with "...". If the chosen mask goes away, because another wheel is fitted or the file changed, the first one is chosen. A Left or Right key that is held down then moves nothing until you press another key.

**One mask.** The position shown is that mask's, from the rig's centre. A mask stops at the limits of `rig.schema.json`, and the menu says so. It names the direction instead of a sign, such as `47.0 cm forward`; in `rig.json` that is Z = -0.47, because +Z points back towards the driver (+X right, +Y up).

**Keys (M23).** Enter asks, then press the wheel button, button box button or key within 15 seconds. It is added to those already there. The game gets the press too. Any key of the menu cancels. A key or button that does something else already is refused, and the menu says what it does. They are kept in `actions` of input.json, which the launcher's **Buttons and keys** shows as well.

**All masks** moves every mask of the active rig, with those of all its wheels and button boxes, so another wheel keeps the alignment. If one mask would pass the limits, nothing moves. The masks have no one position, so the lines show how far they were moved together since the menu opened or `rig.json` was read again, such as `moved 3.0 cm up`.

The lines follow the files, also when they change in the window, with a hotkey or by hand (looked at once a second while the menu is open).

A move and the window's Masks (rig.json) panel share one copy of the file, so neither overwrites the other. While a key repeats the file is written at most once per `rigMaskPanel.writeIntervalMs`, and the last position always. If someone else changed the file meanwhile, the menu reads it again and asks for the key press again; with an unwritten edit in the window, nothing is written until you choose Reload or Overwrite there.

**How fast a move shows.** While the menu is shown, the layer looks at `rig.json` every 100 ms. With `writeIntervalMs` at 100 ms, a press shows after at most about 0.2 s, plus a frame; 0.3 s in the rare case that the layer reads the file just while it is replaced. While a key is held the mask moves up to ten times a second. With `live_reload_ms = 0` in `test-mask.cfg` a move shows only after the game is started again.

While `mask-switches.cfg` can't be read, the menu doesn't know the masks' state, and the mask lines do nothing.

## Settings: `headsetMenu` in launcher.json

| Field | Default | Allowed | What |
| --- | --- | --- | --- |
| `hotkey` | `Shift+Down` | See below | Opens and closes the menu |
| `distanceMeters` | 1.2 | 0.3 to 5 | From the eyes to the panel |
| `belowEyeMeters` | 0.2 | -1 to 1 | The panel's centre below eye height; negative is above |
| `widthMeters` | 0.8 | 0.1 to 3 | The panel's width; its height follows from the picture's shape |
| `pictureWidthPixels`, `pictureHeightPixels` | 1024, 768 | 256 to 2048, whole | The picture's size |
| `positionStepMeters` | 0.01 | 0.001 to 0.1 | One press on a position line |
| `turnStepDegrees` | 0.5 | 0.1 to 10 | One press on a turn line |

- The hotkey is written as `recenter.hotkey` ([Launcher README](../Launcher/README.md)), but needs no `Ctrl`, `Alt` or `Win`.
- Refused as the hotkey: `Up`, `Down`, `Left` and `Right` without a modifier, `Enter`, and a key that recenter or a mask already has.
- A missing section or field gives the default. A refused hotkey leaves the menu without one; a refused number gives its default. Both are reported with the field's name.
- The person's `launcher.json` is looked at first, then the bundled one, as for `recenter`.
- To check in the headset: whether iRacing also reacts to Shift+Down.

## The desktop in the headset: `desktopPanel` in launcher.json (M12b)

The action `desktop` in input.json (a wheel button, a button box button or a key) or the launcher's button shows a monitor as a panel in the game, and hides it again. It uses the menu's panel: an open menu covers it, and it comes back when the menu closes. It goes when the game ends. It needs the headset menu, so without a menu hotkey there is no desktop either.

| Field | Default | Allowed | What |
| --- | --- | --- | --- |
| `monitor` | 1 | 1 to 16, whole | 1 is the main one, then the others in Windows' order |
| `distanceMeters`, `belowEyeMeters`, `widthMeters` | 1.4, 0.1, 1.4 | As the menu's | The panel |
| `pictureWidthPixels` | 2048 | 256 to 2048, whole | The widest picture; a smaller desktop keeps its size |
| `framesPerSecond` | 30 | 1 to 60, whole | The most pictures a second |

- Windows captures a monitor only on the graphics adapter the launcher runs on. Protected video stays black, and the lock screen and administrator prompts can't be captured: the last picture stays meanwhile.
- The mouse and keyboard are the real ones, so a click on the desktop takes the focus from the game. A key for `desktop` then doesn't count until the game is in front again; a wheel button always does.
- Nothing is captured while it is off, and a desktop that doesn't change is not copied.
- Not there: the frame rate and the layer's frame time on the panel. They are in the layer's log and the run log's CSV.

## Code

| File | What |
| --- | --- |
| `MenuHotkey.{h,cpp}` | The `headsetMenu` section, refusing a hotkey used twice, and which keys to register when |
| `MenuModel.{h,cpp}` | The lines, the selection, and the action each key gives. It carries nothing out |
| `MenuSession.{h,cpp}` | The menu while the launcher runs: the keys wanted now, carrying out a press through `MenuActions`, and the texts shown |
| `LayerState.{h,cpp}` | Reads layer-state.json, and its texts |
| `MenuPublisher.{h,cpp}` | When to draw, and what the layer is told |
| `DesktopPanel.{h,cpp}` | The `desktopPanel` section, the picture's size, the mouse pointer's picture, and when the desktop is drawn and published |
| `DesktopPictureWin.{h,cpp}` | Windows: captures the monitor (DXGI Desktop Duplication) and draws it into its own shared texture |
| `MenuPictureWin.{h,cpp}` | Windows: Dear ImGui, in its own context, into the shared texture |
| `HeadsetMenuWin.{h,cpp}` | Windows: registers the keys, watches the window in front and the game |

Those without `Win` in their name are portable C++17 in the library `srxr_menu_logic`. `LauncherApp` carries out the actions.

The game must run on the graphics adapter the launcher uses, Windows' default one; the launcher's window shows its name and LUID. The launcher can't see whether the headset really shows the menu.
