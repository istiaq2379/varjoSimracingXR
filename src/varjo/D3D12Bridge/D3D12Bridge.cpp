// D3D12Bridge (M14; SR-01, SR-19, UT-14). Empty off Windows.
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "D3D12Bridge.h"

namespace srxr
{
HRESULT D3D12Bridge::start(void* device, void* queue) noexcept
{
    reset();
    if (device == nullptr || queue == nullptr) {
        return E_POINTER;
    }
    // Stays loaded until the game ends.
    const HMODULE d3d11 = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (d3d11 == nullptr) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    const auto create =
        reinterpret_cast<PFN_D3D11ON12_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(d3d11, "D3D11On12CreateDevice")));
    if (create == nullptr) {
        return E_NOINTERFACE;
    }
    IUnknown* const queues[1] = {static_cast<ID3D12CommandQueue*>(queue)};
    HRESULT hr = create(static_cast<ID3D12Device*>(device), 0, nullptr, 0, queues, 1, 0, m_device.GetAddressOf(), m_context.GetAddressOf(), nullptr);
    if (SUCCEEDED(hr)) {
        hr = m_device.As(&m_on12);
    }
    if (FAILED(hr)) {
        reset();
    }
    return hr;
}

void D3D12Bridge::reset() noexcept
{
    if (m_context) {
        m_context->ClearState();
        m_context->Flush();
    }
    m_on12.Reset();
    m_context.Reset();
    m_device.Reset();
}

HRESULT D3D12Bridge::wrap(void* d3d12Resource, Microsoft::WRL::ComPtr<ID3D11Texture2D>& texture) noexcept
{
    if (!m_on12 || d3d12Resource == nullptr) {
        return E_POINTER;
    }
    auto* const resource = static_cast<ID3D12Resource*>(d3d12Resource);
    const D3D12_RESOURCE_DESC desc = resource->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0) {
        return E_INVALIDARG;
    }
    D3D11_RESOURCE_FLAGS flags = {};
    flags.BindFlags = D3D11_BIND_RENDER_TARGET;
    return m_on12->CreateWrappedResource(resource, &flags, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET,
        IID_PPV_ARGS(texture.ReleaseAndGetAddressOf()));
}

void D3D12Bridge::begin(ID3D11Texture2D* wrapped) noexcept
{
    ID3D11Resource* const resource = wrapped;
    m_on12->AcquireWrappedResources(&resource, 1);
}

void D3D12Bridge::end(ID3D11Texture2D* wrapped) noexcept
{
    ID3D11Resource* const resource = wrapped;
    m_on12->ReleaseWrappedResources(&resource, 1);
    m_context->Flush();
}

void D3D12Bridge::flush() noexcept
{
    if (m_context) {
        m_context->Flush();
    }
}
}  // namespace srxr
#endif
