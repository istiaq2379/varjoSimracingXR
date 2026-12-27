#pragma once

// PanelTexture: the shared D3D11 texture the launcher draws the headset menu into (IF-12,
// SR-19). Launcher side, Windows only; the layer opens it in D3D11PanelPicture.cpp.
//
// Both sides take the texture's keyed mutex with key kPanelMutexKey before touching it and
// give it back with the same key. The layer never waits for it: while the launcher holds
// it, the headset keeps the last picture. So hold it only while drawing, and finish the
// drawing before ReleaseSync.
//
// What to draw: sRGB-encoded colour, as Dear ImGui writes it into a UNORM render target.
// The layer shows the texture opaque; its alpha is not used.

#include "PanelShareWin.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

namespace srxr::panel
{
inline constexpr UINT64 kPanelMutexKey = 0;

struct PanelTexture {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;  // R8G8B8A8_UNORM; render target and shader resource
    Microsoft::WRL::ComPtr<IDXGIKeyedMutex> mutex;
    uint64_t adapterLuid = 0;  // for PanelContent::adapterLuid

    PanelTexture() = default;
    ~PanelTexture() { reset(); }
    PanelTexture(const PanelTexture&) = delete;
    PanelTexture& operator=(const PanelTexture&) = delete;

    void reset() noexcept;  // the name goes too; a game that has it open keeps the texture itself

private:
    friend bool createPanelTexture(ID3D11Device*, uint32_t, uint32_t, uint32_t, PanelTexture&, PanelError&) noexcept;
    HANDLE m_name = nullptr;  // keeps the texture's name alive
};

// Creates the texture under panelTextureName(this user, this process, textureId). A
// textureId must not be used twice in one process. False with the cause; texture is then
// empty.
bool createPanelTexture(ID3D11Device* device, uint32_t widthPixels, uint32_t heightPixels, uint32_t textureId, PanelTexture& texture,
    PanelError& error) noexcept;

// The LUID of the adapter a device runs on, as PanelContent::adapterLuid has it; 0 when it
// can't be read.
uint64_t adapterLuidOf(ID3D11Device* device) noexcept;
}  // namespace srxr::panel
