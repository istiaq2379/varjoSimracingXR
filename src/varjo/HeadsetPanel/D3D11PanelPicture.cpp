#include "D3D11PanelPicture.h"

#if !defined(_WIN32)

namespace srxr::panel
{
std::unique_ptr<PanelPicture> makeD3D11PanelPicture() noexcept { return nullptr; }
}  // namespace srxr::panel

#else

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d11_1.h>
#include <d3d12.h>
#include <wrl/client.h>

#ifndef XR_USE_GRAPHICS_API_D3D11
#define XR_USE_GRAPHICS_API_D3D11
#endif
#ifndef XR_USE_GRAPHICS_API_D3D12
#define XR_USE_GRAPHICS_API_D3D12
#endif
#include <openxr/openxr_platform.h>

#include "D3D12Bridge.h"
#include "PanelTexture.h"

#include <new>
#include <utility>
#include <vector>

namespace srxr::panel
{
namespace
{
using Microsoft::WRL::ComPtr;

unsigned long hex(HRESULT hr) { return static_cast<unsigned long>(hr); }

// R8G8B8A8 or B8G8R8A8 with any suffix, as its TYPELESS format; else UNKNOWN. D3D11 copies
// bytes only between formats of one such family.
DXGI_FORMAT familyOf(DXGI_FORMAT format)
{
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

class D3D11PanelPicture final : public PanelPicture
{
public:
    // Whether the session still exists isn't known here: the owner calls endSession first.
    ~D3D11PanelPicture() override { endSession(false); }

    bool startSession(const PanelPictureSession& session, PanelError& error) noexcept override;
    PictureStep prepare(const PanelPictureSource& source, PanelError& error) noexcept override;
    PictureStep copy(PanelError& error) noexcept override;
    XrSwapchain swapchain() const noexcept override { return m_swapchain; }
    void dropTexture() noexcept override;
    void endSession(bool sessionExists) noexcept override;

private:
    bool deviceLost(PanelError& error) noexcept;
    PictureStep openTexture(const PanelPictureSource& source, PanelError& error) noexcept;
    PictureStep makeSwapchain(const PanelPictureSource& source, int64_t format, PanelError& error);  // may throw bad_alloc
    void destroySwapchain(bool sessionExists) noexcept;

    XrSession m_session = XR_NULL_HANDLE;
    PanelXrFunctions m_xr;
    PanelName m_sid;
    D3D12Bridge m_bridge;  // started in a D3D12 game only; then m_device and m_context are its own
    ComPtr<ID3D11Device1> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    uint64_t m_adapterLuid = 0;
    std::vector<int64_t> m_formats;  // what the runtime offers

    ComPtr<ID3D11Texture2D> m_texture;  // the launcher's
    ComPtr<IDXGIKeyedMutex> m_mutex;
    PanelPictureSource m_source;  // of m_texture

    XrSwapchain m_swapchain = XR_NULL_HANDLE;
    std::vector<ComPtr<ID3D11Texture2D>> m_images;
    int64_t m_swapchainFormat = 0;
    uint32_t m_swapchainWidth = 0;
    uint32_t m_swapchainHeight = 0;
    bool m_imageAcquired = false;  // m_imageIndex is ours until released
    bool m_imageReady = false;     // and its wait succeeded
    uint32_t m_imageIndex = 0;
};

bool D3D11PanelPicture::startSession(const PanelPictureSession& session, PanelError& error) noexcept
{
    endSession(false);
    try {
        const PanelXrFunctions& xr = session.xr;
        if (session.nativeDevice == nullptr || session.session == XR_NULL_HANDLE) {
            error.set("no D3D11 device or session");
            return false;
        }
        if (xr.enumerateSwapchainFormats == nullptr || xr.createSwapchain == nullptr || xr.destroySwapchain == nullptr ||
            xr.enumerateSwapchainImages == nullptr || xr.acquireSwapchainImage == nullptr || xr.waitSwapchainImage == nullptr ||
            xr.releaseSwapchainImage == nullptr) {
            error.set("a swapchain function was not found downstream");
            return false;
        }
        if (!panelUserSid(m_sid, error)) {
            return false;
        }

        uint32_t count = 0;
        XrResult result = xr.enumerateSwapchainFormats(session.session, 0, &count, nullptr);
        if (XR_SUCCEEDED(result)) {
            m_formats.assign(count, 0);
            result = xr.enumerateSwapchainFormats(session.session, count, &count, m_formats.data());
        }
        if (XR_FAILED(result)) {
            error.set("xrEnumerateSwapchainFormats failed (XrResult %d)", static_cast<int>(result));
            m_formats.clear();
            return false;
        }
        if (count < m_formats.size()) {
            m_formats.resize(count);
        }

        auto* device = static_cast<ID3D11Device*>(session.nativeDevice);
        HRESULT hr = S_OK;
        if (session.nativeQueue != nullptr) {
            hr = m_bridge.start(session.nativeDevice, session.nativeQueue);
            if (FAILED(hr)) {
                error.set("D3D11On12 did not start on the game's D3D12 device, hr 0x%08lX", hex(hr));
                m_formats.clear();
                return false;
            }
            device = m_bridge.device();
        }
        hr = device->QueryInterface(IID_PPV_ARGS(m_device.ReleaseAndGetAddressOf()));
        if (FAILED(hr)) {
            error.set("the game's device has no ID3D11Device1 (D3D11.1 needed), hr 0x%08lX", hex(hr));
            m_formats.clear();
            m_bridge.reset();
            return false;
        }
        m_device->GetImmediateContext(m_context.ReleaseAndGetAddressOf());
        m_adapterLuid = adapterLuidOf(device);
        m_session = session.session;
        m_xr = xr;
        return true;
    } catch (...) {
        error.set("out of memory");
        endSession(false);
        return false;
    }
}

bool D3D11PanelPicture::deviceLost(PanelError& error) noexcept
{
    const HRESULT reason = m_device->GetDeviceRemovedReason();
    if (reason == S_OK) {
        return false;
    }
    error.set("the game's D3D11 device was removed, reason 0x%08lX", hex(reason));
    return true;
}

PictureStep D3D11PanelPicture::prepare(const PanelPictureSource& source, PanelError& error) noexcept
{
    if (!m_device || m_session == XR_NULL_HANDLE) {
        error.set("no session");
        return PictureStep::SessionFailed;
    }
    const bool sameTexture = m_texture && m_source.launcherPid == source.launcherPid && m_source.textureId == source.textureId;
    if (!sameTexture) {
        return openTexture(source, error);
    }
    if (m_source.widthPixels != source.widthPixels || m_source.heightPixels != source.heightPixels || m_source.format != source.format) {
        error.set("the launcher changed the size or format of texture %u without a new id", source.textureId);
        return PictureStep::TextureFailed;
    }

    const int64_t format = panelSwapchainFormat(source.format, m_formats.data(), m_formats.size());
    if (format == 0) {
        error.set("the runtime offers no sRGB swapchain format for picture format %u", source.format);
        return PictureStep::TextureFailed;
    }
    if (m_swapchain != XR_NULL_HANDLE && m_swapchainFormat == format && m_swapchainWidth == source.widthPixels && m_swapchainHeight == source.heightPixels) {
        return PictureStep::Done;
    }
    try {
        return makeSwapchain(source, format, error);
    } catch (...) {
        error.set("out of memory for the headset menu's swapchain");
        destroySwapchain(true);
        return PictureStep::SessionFailed;
    }
}

PictureStep D3D11PanelPicture::openTexture(const PanelPictureSource& source, PanelError& error) noexcept
{
    dropTexture();
    if (deviceLost(error)) {
        return PictureStep::SessionFailed;
    }
    if (source.adapterLuid != 0 && m_adapterLuid != 0 && source.adapterLuid != m_adapterLuid) {
        error.set("the launcher draws on another graphics adapter (LUID %llx) than the game (%llx)", static_cast<unsigned long long>(source.adapterLuid),
            static_cast<unsigned long long>(m_adapterLuid));
        return PictureStep::TextureFailed;
    }
    PanelName name;
    if (!panelTextureName(m_sid, source.launcherPid, source.textureId, name)) {
        error.set("the texture's name is too long");
        return PictureStep::TextureFailed;
    }
    ComPtr<ID3D11Texture2D> texture;
    // Write access too: taking the keyed mutex changes the texture's state.
    HRESULT hr = m_device->OpenSharedResourceByName(name.text, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, IID_PPV_ARGS(texture.GetAddressOf()));
    if (FAILED(hr)) {
        error.set("opening the launcher's texture %u failed, hr 0x%08lX", source.textureId, hex(hr));
        return PictureStep::TextureFailed;
    }
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    if (desc.Width != source.widthPixels || desc.Height != source.heightPixels || static_cast<uint32_t>(desc.Format) != source.format ||
        desc.ArraySize != 1 || desc.MipLevels != 1 || desc.SampleDesc.Count != 1) {
        error.set("the launcher's texture %u is %ux%u format %d (%u slices, %u mips, %u samples), not %ux%u format %u as announced", source.textureId,
            desc.Width, desc.Height, static_cast<int>(desc.Format), desc.ArraySize, desc.MipLevels, desc.SampleDesc.Count, source.widthPixels,
            source.heightPixels, source.format);
        return PictureStep::TextureFailed;
    }
    ComPtr<IDXGIKeyedMutex> mutex;
    hr = texture.As(&mutex);
    if (FAILED(hr)) {
        error.set("the launcher's texture %u has no keyed mutex, hr 0x%08lX", source.textureId, hex(hr));
        return PictureStep::TextureFailed;
    }
    m_texture = texture;
    m_mutex = mutex;
    m_source = source;
    return PictureStep::NotYet;  // the swapchain at the next call
}

PictureStep D3D11PanelPicture::makeSwapchain(const PanelPictureSource& source, int64_t format, PanelError& error)
{
    destroySwapchain(true);
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
    info.format = format;
    info.sampleCount = 1;
    info.width = source.widthPixels;
    info.height = source.heightPixels;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    XrResult result = m_xr.createSwapchain(m_session, &info, &m_swapchain);
    if (XR_FAILED(result)) {
        m_swapchain = XR_NULL_HANDLE;
        error.set("xrCreateSwapchain (%ux%u, format %lld) failed (XrResult %d)", info.width, info.height, static_cast<long long>(format),
            static_cast<int>(result));
        return PictureStep::SessionFailed;
    }

    uint32_t count = 0;
    result = m_xr.enumerateSwapchainImages(m_swapchain, 0, &count, nullptr);
    const bool on12 = m_bridge.device() != nullptr;
    std::vector<XrSwapchainImageD3D11KHR> images;
    std::vector<XrSwapchainImageD3D12KHR> images12;
    if (XR_SUCCEEDED(result)) {
        images.assign(count, XrSwapchainImageD3D11KHR{XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR, nullptr, nullptr});
        images12.assign(on12 ? count : 0, XrSwapchainImageD3D12KHR{XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR, nullptr, nullptr});
        result = m_xr.enumerateSwapchainImages(m_swapchain, count, &count,
            on12 ? reinterpret_cast<XrSwapchainImageBaseHeader*>(images12.data()) : reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()));
    }
    if (XR_FAILED(result) || count == 0 || count > images.size()) {
        error.set("xrEnumerateSwapchainImages gave %u images (XrResult %d)", count, static_cast<int>(result));
        destroySwapchain(true);
        return PictureStep::SessionFailed;
    }
    m_images.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        ComPtr<ID3D11Texture2D> image = images[i].texture;
        if (on12) {
            const HRESULT hr = m_bridge.wrap(images12[i].texture, image);
            if (FAILED(hr)) {
                error.set("swapchain image %u can't be drawn into through D3D11On12, hr 0x%08lX", i, hex(hr));
                destroySwapchain(true);
                return PictureStep::SessionFailed;
            }
        }
        D3D11_TEXTURE2D_DESC desc = {};
        if (image) {
            image->GetDesc(&desc);
        }
        // What the copy needs: D3D11 drops a copy that doesn't fit without an error.
        if (desc.Width < source.widthPixels || desc.Height < source.heightPixels || desc.SampleDesc.Count != 1 ||
            familyOf(desc.Format) != familyOf(static_cast<DXGI_FORMAT>(source.format))) {
            error.set("swapchain image %u is %ux%u format %d, not one the picture can be copied into", i, desc.Width, desc.Height,
                static_cast<int>(desc.Format));
            destroySwapchain(true);
            return PictureStep::SessionFailed;
        }
        m_images.push_back(std::move(image));
    }
    m_swapchainFormat = format;
    m_swapchainWidth = source.widthPixels;
    m_swapchainHeight = source.heightPixels;
    return PictureStep::Done;
}

PictureStep D3D11PanelPicture::copy(PanelError& error) noexcept
{
    if (!m_texture || m_swapchain == XR_NULL_HANDLE) {
        error.set("no picture is prepared");
        return PictureStep::SessionFailed;
    }
    if (deviceLost(error)) {
        return PictureStep::SessionFailed;
    }

    if (!m_imageAcquired) {
        const XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        const XrResult result = m_xr.acquireSwapchainImage(m_swapchain, &acquire, &m_imageIndex);
        if (XR_FAILED(result) || m_imageIndex >= m_images.size()) {
            error.set("xrAcquireSwapchainImage gave image %u (XrResult %d)", m_imageIndex, static_cast<int>(result));
            return PictureStep::SessionFailed;
        }
        m_imageAcquired = true;
        m_imageReady = false;
    }
    if (!m_imageReady) {
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wait.timeout = 0;
        const XrResult result = m_xr.waitSwapchainImage(m_swapchain, &wait);
        if (result == XR_TIMEOUT_EXPIRED) {
            return PictureStep::NotYet;  // the compositor still reads it
        }
        if (XR_FAILED(result)) {
            error.set("xrWaitSwapchainImage failed (XrResult %d)", static_cast<int>(result));
            return PictureStep::SessionFailed;
        }
        m_imageReady = true;
    }

    const HRESULT taken = m_mutex->AcquireSync(kPanelMutexKey, 0);
    if (taken == static_cast<HRESULT>(WAIT_TIMEOUT)) {
        return PictureStep::NotYet;  // the launcher is drawing
    }
    if (taken != S_OK) {
        // WAIT_ABANDONED: the launcher went while drawing, and the picture may be half done.
        if (taken == static_cast<HRESULT>(WAIT_ABANDONED)) {
            m_mutex->ReleaseSync(kPanelMutexKey);
        }
        error.set("taking the launcher's texture %u failed, hr 0x%08lX", m_source.textureId, hex(taken));
        return PictureStep::TextureFailed;
    }

    ComPtr<ID3D11Predicate> predicate;
    BOOL predicateValue = FALSE;
    m_context->GetPredication(predicate.GetAddressOf(), &predicateValue);
    if (predicate) {
        m_context->SetPredication(nullptr, FALSE);
    }
    const D3D11_BOX box = {0, 0, 0, m_source.widthPixels, m_source.heightPixels, 1};
    const bool on12 = m_bridge.device() != nullptr;
    if (on12) {
        m_bridge.begin(m_images[m_imageIndex].Get());
    }
    m_context->CopySubresourceRegion(m_images[m_imageIndex].Get(), 0, 0, 0, 0, m_texture.Get(), 0, &box);
    if (on12) {
        m_bridge.end(m_images[m_imageIndex].Get());
    }
    if (predicate) {
        m_context->SetPredication(predicate.Get(), predicateValue);
    }
    const HRESULT given = m_mutex->ReleaseSync(kPanelMutexKey);

    const XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    const XrResult released = m_xr.releaseSwapchainImage(m_swapchain, &release);
    m_imageAcquired = false;
    m_imageReady = false;
    if (XR_FAILED(released)) {
        error.set("xrReleaseSwapchainImage failed (XrResult %d)", static_cast<int>(released));
        return PictureStep::SessionFailed;
    }
    if (FAILED(given)) {
        error.set("giving back the launcher's texture %u failed, hr 0x%08lX", m_source.textureId, hex(given));
        return PictureStep::TextureFailed;
    }
    return PictureStep::Done;
}

void D3D11PanelPicture::dropTexture() noexcept
{
    m_mutex.Reset();
    m_texture.Reset();
    m_source = PanelPictureSource{};
}

void D3D11PanelPicture::destroySwapchain(bool sessionExists) noexcept
{
    m_images.clear();
    m_bridge.flush();
    m_imageAcquired = false;
    m_imageReady = false;
    m_swapchainFormat = 0;
    m_swapchainWidth = 0;
    m_swapchainHeight = 0;
    if (m_swapchain != XR_NULL_HANDLE && sessionExists) {
        m_xr.destroySwapchain(m_swapchain);  // a failure can't be helped: the session's end frees it
    }
    m_swapchain = XR_NULL_HANDLE;
}

void D3D11PanelPicture::endSession(bool sessionExists) noexcept
{
    destroySwapchain(sessionExists);
    dropTexture();
    m_formats.clear();
    m_context.Reset();
    m_device.Reset();
    m_bridge.reset();
    m_adapterLuid = 0;
    m_session = XR_NULL_HANDLE;
    m_xr = PanelXrFunctions{};
}
}  // namespace

std::unique_ptr<PanelPicture> makeD3D11PanelPicture() noexcept { return std::unique_ptr<PanelPicture>(new (std::nothrow) D3D11PanelPicture()); }
}  // namespace srxr::panel

#endif
