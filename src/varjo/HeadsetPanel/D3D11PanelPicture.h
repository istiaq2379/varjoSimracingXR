#pragma once

// D3D11PanelPicture: PanelPicture for D3D11 games (SR-19, SR-11, UT-38). Windows only.
//
// Opens the launcher's texture on the game's device by name (ID3D11Device1::
// OpenSharedResourceByName, D3D11.1) and checks it against the block: size, format, one mip
// and slice, a keyed mutex. A texture on another graphics adapter is refused by its LUID
// before that.
//
// copy: acquires a swapchain image, waits for it with timeout 0, takes the keyed mutex with
// timeout 0, copies the bytes on the game's immediate context, gives both back. An image
// that isn't ready stays acquired and is tried again at the next frame. The copy is one
// CopySubresourceRegion: no shader, no view and no binding, so the only game state that
// could matter is predication (it can skip a copy); it is switched off and put back.
//
// The immediate context isn't thread-safe. The runtime may use it inside xrEndFrame as
// well, so a game must already keep it to itself there; that is why the copy runs there.
//
// Nothing is imported from d3d11.dll or dxgi.dll: all goes through the game's device.
//
// A test drives it on a WARP device, with createPanelTexture (PanelTexture.h) on a second
// one as the launcher and PanelXrFunctions of its own.

#include "PanelPicture.h"

#include <memory>

namespace srxr::panel
{
// No GPU work until startSession. nullptr on other platforms and when out of memory.
std::unique_ptr<PanelPicture> makeD3D11PanelPicture() noexcept;
}  // namespace srxr::panel
