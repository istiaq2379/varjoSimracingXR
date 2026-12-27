# HeadsetMenu

Owner: frontend-dev. Milestone M5; SR-14, SR-19, UT-39. The menu shown as a panel in the headset ([plan](../../../docs/plan/m5-locked-to-the-rig-and-menu.md), part B).

**Not wired up yet.** Steps B1 and B2 are here: the settings and the menu's behaviour. The launcher doesn't register the keys or draw the panel until step B5.

## Keys

| Key | Menu closed | Menu open |
| --- | --- | --- |
| `headsetMenu.hotkey` (`I`) | Opens the menu, on its first line | Closes it |
| Up, Down | Nothing | Choose a line; wraps around at the ends |
| Left, Right | Nothing | A mask: off, on. A mask position: one step minus, one step plus |
| Enter | Nothing | Recenter or Close: presses it. A mask: flips it |

Lines: Cabin mask, Wheel mask, Button box mask, Recenter, Mask position X, Y and Z (all rig masks together; +X right, +Y up, +Z back), Close.

The menu key is to be registered only while a game from `launcher.json` is in front (`games[].layerProcess`; without one, the exe srxr starts), and the other keys only while the menu is open as well.

While `mask-switches.cfg` can't be read, the menu doesn't know the masks' state, and the mask lines do nothing.

## Settings: `headsetMenu` in launcher.json

| Field | Default | Allowed | What |
| --- | --- | --- | --- |
| `hotkey` | `I` | See below | Opens and closes the menu |
| `distanceMeters` | 1.2 | 0.3 to 5 | From the eyes to the panel |
| `belowEyeMeters` | 0.2 | -1 to 1 | The panel's centre below eye height; negative is above |
| `widthMeters` | 0.8 | 0.1 to 3 | The panel's width; its height follows from the picture's shape |
| `pictureWidthPixels`, `pictureHeightPixels` | 1024, 768 | 256 to 2048, whole | The picture's size |
| `positionStepMeters` | 0.01 | 0.001 to 0.1 | One press on a mask position line |

- The hotkey is written as `recenter.hotkey` ([Launcher README](../Launcher/README.md)), but needs no `Ctrl`, `Alt` or `Win`.
- Refused as the hotkey: `Up`, `Down`, `Left` and `Right` without a modifier, `Enter`, and a key that recenter or a mask already has.
- A missing section or field gives the default. A refused hotkey leaves the menu without one; a refused number gives its default. Both are reported with the field's name.
- The person's `launcher.json` is looked at first, then the bundled one, as for `recenter`.
- `I` is also iRacing's ignition key by default; the plan says what to check.

## Code

| File | What |
| --- | --- |
| `MenuHotkey.{h,cpp}` | The `headsetMenu` section, refusing a hotkey used twice, and which keys to register when |
| `MenuModel.{h,cpp}` | The lines, the selection, and the action each key gives. It carries nothing out |

Both are portable C++17 in the library `srxr_menu_logic`.
