# HeadsetPanel

Owner: varjo-xr4-integration-dev. Milestone M5; SR-19, SR-11, SR-07, SR-08, IF-12, UT-38, IT-18. The launcher's menu shown as a panel in the headset ([plan](../../../docs/plan/m5-locked-to-the-rig-and-menu.md), part B).

FrameHook makes the calls, in `FrameHook/FrameHookSpaces.cpp` and in xrEndFrame (`FrameHookLayer.cpp`), in modes mask and passthrough. In mode off there is no panel.

- **Lock.** One mutex is held through the downstream xrEndFrame. That hook only tries it; when it is busy (a session is starting or ending), the frame goes down without the panel.
- **Thread.** The panel is only shown when the game calls xrEndFrame on the thread that releases the eye images (see below).
- **Faster rig.json checks.** While the menu is shown, the layer checks rig.json every 100 ms, so a mask moves smoothly with a held key ([../README.md](../README.md), "Live").
- **Refused frames.** The panel goes on top of whichever frame the layer submits, the masked one or the game's own. If the runtime refuses it, the same frame goes down without the panel, and only if that is refused too does the mask's own retry send the game's frame. So a refused panel doesn't turn masking off, and a refused mask doesn't turn the panel off. One exception: a runtime that ends the frame it refuses answers the second try with `XR_ERROR_CALL_ORDER_INVALID`. The game then gets the first error, and the panel is off for the session, because the layer can't tell which of the two it was and every later frame could be lost.
- **Setting.** `panelLookupIntervalNs` in `FrameHook/FrameHookSettings.cpp` (1 s): how often the layer looks for a launcher while there is none. It is a bootstrap value like the others there.

## The game's immediate context in xrEndFrame

In a D3D12 game (M14) the picture is copied with a context of the layer's own on the game's queue, which takes work from any thread, so the rest of this section is about D3D11 games.

`D3D11PanelPicture` copies the picture on the game's `ID3D11DeviceContext` inside xrEndFrame. **The OpenXR specification does not guarantee that this is safe.** What OpenXR 1.1 says:

- Section 12.12 (`XR_KHR_D3D11_enable`) has no rule about the immediate context: neither which calls the runtime uses it in, nor when the application must keep off it.
- For Vulkan, sections 12.24.2 and 12.25.3 (Concurrency) do list xrEndFrame, with xrBeginFrame, xrAcquireSwapchainImage and xrReleaseSwapchainImage, as calls in which the runtime may use the application's queue. D3D11 has no such list.
- Section 10.4 (Frame Submission, xrEndFrame) only asks that access to the session by other xrBeginFrame and xrEndFrame calls is synchronized. It says nothing about the graphics context.

D3D11 itself allows one thread at a time on an immediate context. So the copy is safe while no other thread uses the context, as when the game calls xrEndFrame on its render thread. A game that ends its frames on one thread while it renders on another could break that.

So the layer checks it. In modes mask and passthrough it notes which thread releases each swapchain image (`FrameHook/ReleaseWatch.h`), and compares that with the thread of xrEndFrame for the eye images in every frame. One line per session says what it found, and a second one follows if a later frame turns out to be on another thread:

| Log line | Menu |
| --- | --- |
| `Headset menu thread check: same thread` | Shown |
| `Headset menu thread check: other thread` | Off for the session |
| `Headset menu thread check: unknown` | Shown. The layer saw no release of the eye images |

The check takes the releasing thread as the one that draws. It can't see a game that also uses the immediate context on a third thread, so look at each game once with the menu open (IT-18). The copy runs only in frames with a new picture, so nothing is drawn while the launcher isn't running.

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
| `Headset menu hidden: ...` | The launcher was killed or crashed with the menu open, or its shared memory is refused (another version, a value out of range) | When a launcher publishes good values |
| `Headset menu hidden until the launcher makes a new picture: ...` | The texture can't be used: gone, on another graphics adapter, or not the size or format announced | With the next texture |
| `Headset menu left out: ...` | The game's frame already has as many layers as the runtime takes | When a frame has room |
| `Headset menu off for this session: ...` | OpenXR or the graphics device failed, the runtime refused the frame with the panel, or the game ends its frames on another thread than it draws on | With the game's next OpenXR session. Until then `menu` in `layer-state.json` is `off`, so the launcher doesn't take keys for a menu nobody sees |

No launcher at all is normal and isn't logged. Neither is a launcher that exits normally: it closes the menu first.

Each opening logs two lines, so a measurement can tell the frames with the menu from those without (IT-18):

```
Headset menu shown (opening 1 of this session)
Headset menu closed (opening 1 of this session)
```

The first comes with the first frame that has the panel, the second when the menu closes for any reason, the end of the session included. A panel left out for a while during one opening logs only its cause above. A session logs its first 100 openings. As with every line from the frame path, one can be lost when the log is busy; the summary line then counts it as dropped.

The allowed ranges in `PanelShare.h` are those of `headsetMenu` in `schemas/launcher.schema.json`; change both together. A changed block layout needs a new `kPanelVersion`.
