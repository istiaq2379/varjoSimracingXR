#pragma once

// D3D12MaskRenderer: MaskRenderer for D3D12 games (Assetto Corsa EVO, EA Sports WRC; M14, SR-01).
// Windows only. It hands everything to the D3D11 renderer (D3D11MaskRenderer.h) on a D3D12Bridge,
// so a mask looks the same in both kinds of game. MaskSessionDesc::nativeDevice is the game's
// ID3D12Device, nativeQueue its ID3D12CommandQueue, and textures are ID3D12Resource*.
//
// D3D11On12 may allocate inside Windows while it draws; the layer's own code doesn't.
// UT-14 drives it on a WARP D3D12 device.

#include "MaskRenderer.h"

#include <memory>

namespace srxr
{
// On other platforms: nullptr.
std::unique_ptr<MaskRenderer> makeD3D12MaskRenderer();
}  // namespace srxr
