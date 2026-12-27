#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "PanelSecurityWin.h"
#include "PanelTexture.h"

namespace srxr::panel
{
using Microsoft::WRL::ComPtr;

void PanelTexture::reset() noexcept
{
    mutex.Reset();
    texture.Reset();
    adapterLuid = 0;
    if (m_name != nullptr) {
        CloseHandle(m_name);
        m_name = nullptr;
    }
}

uint64_t adapterLuidOf(ID3D11Device* device) noexcept
{
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc = {};
    if (device == nullptr || FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.GetAddressOf()))) || FAILED(dxgi->GetAdapter(adapter.GetAddressOf())) ||
        FAILED(adapter->GetDesc(&desc))) {
        return 0;
    }
    return (static_cast<uint64_t>(static_cast<uint32_t>(desc.AdapterLuid.HighPart)) << 32) | desc.AdapterLuid.LowPart;
}

bool createPanelTexture(ID3D11Device* device, uint32_t widthPixels, uint32_t heightPixels, uint32_t textureId, PanelTexture& texture,
    PanelError& error) noexcept
{
    texture.reset();
    PanelName sid;
    PanelName name;
    if (device == nullptr) {
        error.set("no D3D11 device for the headset menu's texture");
        return false;
    }
    if (!panelUserSid(sid, error)) {
        return false;
    }
    PanelSecurity security(sid);
    if (security.attributes() == nullptr || !panelTextureName(sid, GetCurrentProcessId(), textureId, name)) {
        error.set("no name or security descriptor for the headset menu's texture (error %lu)", GetLastError());
        return false;
    }

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = widthPixels;
    desc.Height = heightPixels;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = static_cast<DXGI_FORMAT>(kFormatRgba8);
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    HRESULT hr = device->CreateTexture2D(&desc, nullptr, texture.texture.GetAddressOf());
    ComPtr<IDXGIResource1> resource;
    if (SUCCEEDED(hr)) {
        hr = texture.texture.As(&resource);
    }
    if (SUCCEEDED(hr)) {
        hr = texture.texture.As(&texture.mutex);
    }
    if (SUCCEEDED(hr)) {
        hr = resource->CreateSharedHandle(security.attributes(), DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, name.text, &texture.m_name);
    }
    if (FAILED(hr)) {
        error.set("creating the headset menu's %ux%u texture failed, hr 0x%08lX", widthPixels, heightPixels, static_cast<unsigned long>(hr));
        texture.reset();
        return false;
    }
    texture.adapterLuid = adapterLuidOf(device);
    return true;
}
}  // namespace srxr::panel

#endif
