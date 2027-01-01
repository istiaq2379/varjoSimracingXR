#pragma once

// D3D12Bridge: a D3D11 device that draws through a D3D12 game's own device and queue (M14; SR-01,
// SR-19, UT-14). Windows' D3D11On12 does the work, so the mask renderer and the headset menu have
// one drawing code for both kinds of game. Windows only; include it there only.
//
// The bridge has a context of its own, which the game never sees. A wrapped image is in state
// RENDER_TARGET before begin and after end, as XR_KHR_D3D12_enable asks for a colour image the
// game has acquired. end hands the work to the game's queue, so it runs after the game's drawing
// that is there already and before whatever the game or the runtime adds later.
//
// Not thread-safe: its owner makes one call at a time, from any thread.
// d3d11.dll is loaded, not imported, as the layer DLL imports no D3D DLL.

#include <d3d11_1.h>
#include <d3d12.h>
#include <d3d11on12.h>
#include <wrl/client.h>

namespace srxr
{
class D3D12Bridge
{
public:
    // The game's ID3D12Device and its ID3D12CommandQueue, from XrGraphicsBindingD3D12KHR.
    HRESULT start(void* device, void* queue) noexcept;
    void reset() noexcept;

    ID3D11Device* device() const noexcept { return m_device.Get(); }  // null: not started

    // A swapchain image as a D3D11 texture. E_INVALIDARG for one that can't be drawn into.
    HRESULT wrap(void* d3d12Resource, Microsoft::WRL::ComPtr<ID3D11Texture2D>& texture) noexcept;

    void begin(ID3D11Texture2D* wrapped) noexcept;
    void end(ID3D11Texture2D* wrapped) noexcept;
    // Lets D3D11 really free wrapped images that were released, before their swapchain goes.
    void flush() noexcept;

private:
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<ID3D11On12Device> m_on12;
};
}  // namespace srxr
