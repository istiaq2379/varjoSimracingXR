# HeadsetPanel

Owner: varjo-xr4-integration-dev. Milestone M5; SR-19, SR-11, SR-07, SR-08, IF-12, UT-38, IT-18. The launcher's menu shown as a panel in the headset ([plan](../../../docs/plan/m5-locked-to-the-rig-and-menu.md), part B).

**Not wired up yet.** The layer DLL doesn't contain this code until FrameHook calls it, and the launcher doesn't draw the menu until step B5.

| File | What | Used by |
| --- | --- | --- |
| `PanelShare.{h,cpp}` | IF-12: the shared memory block, its limits, `PanelShareWriter` and `PanelShareReader`. No Windows code | Both |
| `PanelShareWin.{h,cpp}` | The object names, the shared memory and watching the launcher's process | Both |
| `PanelTexture.{h,cpp}` | Creates the shared texture the menu is drawn into | Launcher |
| `HeadsetPanel.{h,cpp}` | Whether to show the panel, when to copy a picture, where the panel sits, and `submitWithPanel` | Layer |
| `PanelPicture.h`, `D3D11PanelPicture.{h,cpp}` | Opens the texture on the game's device and copies it into the layer's own swapchain | Layer |
| `PanelError.h`, `PanelSecurityWin.h` | Small helpers | Both |

The headers say how each part behaves. `HeadsetPanel.h` has the calls FrameHook makes, `PanelShare.h` the launcher's order of work.

## Libraries

- `srxr_panelshare`: the part both sides use, in this folder's `CMakeLists.txt`. It needs no OpenXR, so `src/frontend` can add this folder on its own.
- `srxr_headsetpanel`: the layer's side, in `src/varjo/CMakeLists.txt`. It needs `srxr_detection` for the level head pose.

## When something goes wrong

The game's frame and the masks go on in every case. The log says why the panel is missing:

| Log line | Means | Comes back |
| --- | --- | --- |
| `Headset menu hidden: ...` | The launcher stopped with the menu open, or its shared memory is refused (another version, a value out of range) | When a launcher publishes good values |
| `Headset menu hidden until the launcher makes a new picture: ...` | The texture can't be used: gone, on another graphics adapter, or not the size or format announced | With the next texture |
| `Headset menu left out: ...` | The game's frame already has as many layers as the runtime takes | When a frame has room |
| `Headset menu off for this session: ...` | OpenXR or the graphics device failed, or the runtime refused the frame with the panel | With the game's next OpenXR session |

No launcher at all is normal and isn't logged.

The allowed ranges in `PanelShare.h` are those of `headsetMenu` in `schemas/launcher.schema.json`; change both together. A changed block layout needs a new `kPanelVersion`.
