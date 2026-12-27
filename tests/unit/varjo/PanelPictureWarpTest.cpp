// UT-38 HeadsetPanel, the picture (SR-19, SR-11, SR-08, IF-12): the launcher's shared
// texture (PanelTexture.h) and the copy into the layer's swapchain (D3D11PanelPicture.h), on
// two WARP software devices, one as the launcher's and one as the game's. The OpenXR runtime
// is a fake that keeps the swapchain images and checks the order of the calls.
//
// Texture names have this process's id in them, so a running launcher is never met.

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#ifndef XR_USE_GRAPHICS_API_D3D11
#define XR_USE_GRAPHICS_API_D3D11
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "D3D11PanelPicture.h"
#include "HeadsetPanel.h"
#include "HeadsetPanelTestSupport.hpp"
#include "PanelTexture.h"

#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace
{
using namespace srxr::panel;
using namespace panel_test;
using Microsoft::WRL::ComPtr;

constexpr UINT kWidth = 320, kHeight = 256;
const XrSession kSession = (XrSession)(uintptr_t)0x77;

uint32_t newTextureId()
{
    static uint32_t id = 0;
    return ++id;
}

// Every pixel and every channel differs, alpha included.
std::vector<uint32_t> pattern(UINT w, UINT h, uint32_t seed)
{
    std::vector<uint32_t> pixels(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = (static_cast<uint32_t>(i) * 2654435761u) ^ (seed * 0x01010101u);
    return pixels;
}

// The runtime below the layer. Swapchain images are TYPELESS, as real runtimes make them.
struct FakeRuntime {
    ID3D11Device* device = nullptr;
    std::vector<int64_t> formats{DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB};
    XrResult onFormats = XR_SUCCESS;
    XrResult onCreate = XR_SUCCESS;
    XrResult onImages = XR_SUCCESS;
    XrResult onAcquire = XR_SUCCESS;
    XrResult onWait = XR_SUCCESS;
    XrResult onRelease = XR_SUCCESS;

    int created = 0, destroyed = 0, acquired = 0, released = 0;
    int longWaits = 0;    // xrWaitSwapchainImage with a timeout
    int wrongOrders = 0;  // calls a real runtime answers with an error, or two swapchains at once
    XrSwapchainCreateInfo info{};
    XrSwapchain live = XR_NULL_HANDLE;
    std::vector<ComPtr<ID3D11Texture2D>> images;
    uint32_t next = 0;
    bool isAcquired = false, isWaited = false;
    ComPtr<ID3D11Texture2D> shown;  // the last released image
} g_xr;

XrResult XRAPI_CALL xrFormats(XrSession session, uint32_t capacity, uint32_t* count, int64_t* formats)
{
    if (session != kSession) ++g_xr.wrongOrders;
    if (XR_FAILED(g_xr.onFormats)) return g_xr.onFormats;
    *count = static_cast<uint32_t>(g_xr.formats.size());
    if (capacity == 0) return XR_SUCCESS;
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < *count; ++i) formats[i] = g_xr.formats[i];
    return XR_SUCCESS;
}

XrResult XRAPI_CALL xrCreate(XrSession session, const XrSwapchainCreateInfo* info, XrSwapchain* swapchain)
{
    if (session != kSession || info->type != XR_TYPE_SWAPCHAIN_CREATE_INFO) ++g_xr.wrongOrders;
    if (XR_FAILED(g_xr.onCreate)) return g_xr.onCreate;
    if (g_xr.live != XR_NULL_HANDLE) ++g_xr.wrongOrders;  // twice the memory (SR-08)
    D3D11_TEXTURE2D_DESC d{};
    d.Width = info->width;
    d.Height = info->height;
    d.MipLevels = info->mipCount;
    d.ArraySize = info->arraySize;
    d.Format = info->format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ? DXGI_FORMAT_B8G8R8A8_TYPELESS : DXGI_FORMAT_R8G8B8A8_TYPELESS;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    g_xr.images.clear();
    for (int i = 0; i < 3; ++i) {
        ComPtr<ID3D11Texture2D> image;
        if (FAILED(g_xr.device->CreateTexture2D(&d, nullptr, &image))) return XR_ERROR_RUNTIME_FAILURE;
        g_xr.images.push_back(image);
    }
    g_xr.info = *info;
    g_xr.next = 0;
    g_xr.isAcquired = g_xr.isWaited = false;
    g_xr.live = (XrSwapchain)(uintptr_t)(0x1000 + ++g_xr.created);
    *swapchain = g_xr.live;
    return XR_SUCCESS;
}

XrResult XRAPI_CALL xrDestroy(XrSwapchain swapchain)
{
    if (swapchain == XR_NULL_HANDLE || swapchain != g_xr.live) ++g_xr.wrongOrders;
    ++g_xr.destroyed;
    g_xr.live = XR_NULL_HANDLE;
    g_xr.images.clear();
    return XR_SUCCESS;
}

XrResult XRAPI_CALL xrImages(XrSwapchain swapchain, uint32_t capacity, uint32_t* count, XrSwapchainImageBaseHeader* images)
{
    if (swapchain != g_xr.live) ++g_xr.wrongOrders;
    if (XR_FAILED(g_xr.onImages)) return g_xr.onImages;
    *count = static_cast<uint32_t>(g_xr.images.size());
    if (capacity == 0) return XR_SUCCESS;
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    auto* out = reinterpret_cast<XrSwapchainImageD3D11KHR*>(images);
    for (uint32_t i = 0; i < *count; ++i) {
        if (out[i].type != XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR) ++g_xr.wrongOrders;
        out[i].texture = g_xr.images[i].Get();
    }
    return XR_SUCCESS;
}

XrResult XRAPI_CALL xrAcquire(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo*, uint32_t* index)
{
    if (swapchain != g_xr.live || g_xr.isAcquired) ++g_xr.wrongOrders;
    if (XR_FAILED(g_xr.onAcquire)) return g_xr.onAcquire;
    ++g_xr.acquired;
    g_xr.isAcquired = true;
    *index = g_xr.next;
    return XR_SUCCESS;
}

XrResult XRAPI_CALL xrWait(XrSwapchain swapchain, const XrSwapchainImageWaitInfo* info)
{
    if (swapchain != g_xr.live || !g_xr.isAcquired || g_xr.isWaited) ++g_xr.wrongOrders;
    if (info->timeout != 0) ++g_xr.longWaits;
    if (g_xr.onWait == XR_SUCCESS) g_xr.isWaited = true;
    return g_xr.onWait;
}

XrResult XRAPI_CALL xrRelease(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo*)
{
    if (swapchain != g_xr.live || !g_xr.isWaited) ++g_xr.wrongOrders;
    if (XR_FAILED(g_xr.onRelease)) return g_xr.onRelease;
    ++g_xr.released;
    g_xr.shown = g_xr.images[g_xr.next];
    g_xr.next = (g_xr.next + 1) % static_cast<uint32_t>(g_xr.images.size());
    g_xr.isAcquired = g_xr.isWaited = false;
    return XR_SUCCESS;
}

class PanelPictureWarp : public ::testing::Test
{
protected:
    void SetUp() override
    {
        g_xr = FakeRuntime{};
        ASSERT_NO_FATAL_FAILURE(makeDevice(launcherDevice, launcherContext));
        ASSERT_NO_FATAL_FAILURE(makeDevice(gameDevice, gameContext));
        g_xr.device = gameDevice.Get();
        picture = makeD3D11PanelPicture();
        ASSERT_TRUE(picture != nullptr);
    }
    void TearDown() override
    {
        if (picture) picture->endSession(true);
        EXPECT_EQ(0, g_xr.wrongOrders) << "calls out of order, on a wrong handle, or two swapchains at once";
        EXPECT_EQ(0, g_xr.longWaits) << "the layer may not wait";
        picture.reset();
        g_xr = FakeRuntime{};
    }

    static void makeDevice(ComPtr<ID3D11Device>& device, ComPtr<ID3D11DeviceContext>& context)
    {
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        const HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context);
        ASSERT_TRUE(SUCCEEDED(hr)) << "D3D11CreateDevice(WARP) failed: 0x" << std::hex << static_cast<unsigned long>(hr);
    }

    PanelPictureSession sessionDesc()
    {
        PanelPictureSession s;
        s.nativeDevice = gameDevice.Get();
        s.session = kSession;
        s.xr = PanelXrFunctions{xrFormats, xrCreate, xrDestroy, xrImages, xrAcquire, xrWait, xrRelease};
        return s;
    }
    void start() { ASSERT_TRUE(picture->startSession(sessionDesc(), error)) << error.text; }

    // The launcher makes a texture and draws into it; source is what it would announce.
    void launch(UINT w = kWidth, UINT h = kHeight, uint32_t seed = 1)
    {
        source = PanelPictureSource{};
        source.launcherPid = GetCurrentProcessId();
        source.textureId = newTextureId();
        source.widthPixels = w;
        source.heightPixels = h;
        source.format = kFormatRgba8;
        texture.reset();
        ASSERT_TRUE(createPanelTexture(launcherDevice.Get(), w, h, source.textureId, texture, error)) << error.text;
        source.adapterLuid = texture.adapterLuid;
        draw(seed);
    }
    void draw(uint32_t seed)
    {
        drawn = pattern(source.widthPixels, source.heightPixels, seed);
        ASSERT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 0));
        launcherContext->UpdateSubresource(texture.texture.Get(), 0, nullptr, drawn.data(), source.widthPixels * 4, 0);
        ASSERT_EQ(S_OK, texture.mutex->ReleaseSync(kPanelMutexKey));
    }

    // prepare, frame after frame, until it isn't "not yet".
    PictureStep prepareAll()
    {
        PictureStep step = PictureStep::NotYet;
        for (int i = 0; i < 5 && step == PictureStep::NotYet; ++i) step = picture->prepare(source, error);
        return step;
    }

    // The last released swapchain image.
    std::vector<uint32_t> shownPixels()
    {
        std::vector<uint32_t> pixels;
        if (!g_xr.shown) return pixels;
        D3D11_TEXTURE2D_DESC d{};
        g_xr.shown->GetDesc(&d);
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(gameDevice->CreateTexture2D(&d, nullptr, &staging))) return pixels;
        gameContext->CopyResource(staging.Get(), g_xr.shown.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(gameContext->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return pixels;
        pixels.resize(static_cast<size_t>(d.Width) * d.Height);
        for (UINT y = 0; y < d.Height; ++y) {
            std::memcpy(&pixels[static_cast<size_t>(y) * d.Width], static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                static_cast<size_t>(d.Width) * 4);
        }
        gameContext->Unmap(staging.Get(), 0);
        return pixels;
    }

    static D3D11_TEXTURE2D_DESC sharedDesc(DXGI_FORMAT format)
    {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = kWidth;
        d.Height = kHeight;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        return d;
    }
    // A texture createPanelTexture wouldn't make, under the name the layer looks for.
    void makeOddTexture(const D3D11_TEXTURE2D_DESC& d, ComPtr<ID3D11Texture2D>& odd, HANDLE& handle)
    {
        PanelName sid, name;
        ASSERT_TRUE(panelUserSid(sid, error)) << error.text;
        ASSERT_TRUE(panelTextureName(sid, source.launcherPid, source.textureId, name));
        ASSERT_EQ(S_OK, launcherDevice->CreateTexture2D(&d, nullptr, &odd));
        ComPtr<IDXGIResource1> resource;
        ASSERT_EQ(S_OK, odd.As(&resource));
        ASSERT_EQ(S_OK, resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, name.text, &handle));
    }

    ComPtr<ID3D11Device> launcherDevice, gameDevice;
    ComPtr<ID3D11DeviceContext> launcherContext, gameContext;
    std::unique_ptr<PanelPicture> picture;
    PanelTexture texture;
    PanelPictureSource source;
    std::vector<uint32_t> drawn;
    PanelError error;
};
}  // namespace

// ---- The launcher's texture ----------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_LaunchersTextureIsWhatTheHeaderSays)
{
    launch();
    D3D11_TEXTURE2D_DESC d{};
    texture.texture->GetDesc(&d);
    EXPECT_EQ(kWidth, d.Width);
    EXPECT_EQ(kHeight, d.Height);
    EXPECT_EQ(DXGI_FORMAT_R8G8B8A8_UNORM, d.Format);
    EXPECT_NE(0u, d.BindFlags & D3D11_BIND_RENDER_TARGET);
    EXPECT_NE(0u, d.BindFlags & D3D11_BIND_SHADER_RESOURCE);
    EXPECT_EQ(adapterLuidOf(launcherDevice.Get()), texture.adapterLuid);

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc{};
    ASSERT_EQ(S_OK, launcherDevice.As(&dxgi));
    ASSERT_EQ(S_OK, dxgi->GetAdapter(&adapter));
    ASSERT_EQ(S_OK, adapter->GetDesc(&desc));
    EXPECT_EQ((static_cast<uint64_t>(static_cast<uint32_t>(desc.AdapterLuid.HighPart)) << 32) | desc.AdapterLuid.LowPart, texture.adapterLuid);
}

TEST_F(PanelPictureWarp, UT38_TextureThatCantBeMadeLeavesNothing)
{
    launch();
    PanelTexture second;
    EXPECT_FALSE(createPanelTexture(launcherDevice.Get(), kWidth, kHeight, source.textureId, second, error)) << "the same id twice";
    EXPECT_STRNE("", error.text);
    EXPECT_TRUE(second.texture == nullptr);
    EXPECT_TRUE(second.mutex == nullptr);
    error = PanelError{};
    EXPECT_FALSE(createPanelTexture(nullptr, kWidth, kHeight, newTextureId(), second, error));
    EXPECT_STRNE("", error.text);
}

// ---- The copy -----------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_PictureArrivesByteForByteInAnSrgbSwapchain)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    EXPECT_EQ(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, g_xr.info.format);
    EXPECT_EQ(kWidth, g_xr.info.width);
    EXPECT_EQ(kHeight, g_xr.info.height);
    EXPECT_EQ(1u, g_xr.info.arraySize);
    EXPECT_EQ(1u, g_xr.info.mipCount);
    EXPECT_EQ(1u, g_xr.info.faceCount);
    EXPECT_EQ(1u, g_xr.info.sampleCount);
    EXPECT_NE(0u, g_xr.info.usageFlags & XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT) << "it is copied into";
    EXPECT_EQ(g_xr.live, picture->swapchain());

    for (uint32_t seed = 2; seed < 7; ++seed) {  // more pictures than swapchain images
        ASSERT_NO_FATAL_FAILURE(draw(seed));
        ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
        EXPECT_TRUE(drawn == shownPixels()) << "picture " << seed;
    }
    EXPECT_EQ(5, g_xr.released);
    EXPECT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 0)) << "the layer gave the texture back";
    texture.mutex->ReleaseSync(kPanelMutexKey);
}

TEST_F(PanelPictureWarp, UT38_OpeningAndMakingTheSwapchainAreTwoFrames)
{
    launch();
    start();
    EXPECT_EQ(PictureStep::NotYet, picture->prepare(source, error));
    EXPECT_EQ(PictureStep::Done, prepareAll()) << error.text;
    for (int i = 0; i < 10; ++i) EXPECT_EQ(PictureStep::Done, picture->prepare(source, error));
    EXPECT_EQ(1, g_xr.created);
}

TEST_F(PanelPictureWarp, UT38_BgraPictureKeepsItsColours)
{
    launch();
    texture.reset();
    source.textureId = newTextureId();
    source.format = kFormatBgra8;
    ComPtr<ID3D11Texture2D> bgra;
    HANDLE name = nullptr;
    ASSERT_NO_FATAL_FAILURE(makeOddTexture(sharedDesc(DXGI_FORMAT_B8G8R8A8_UNORM), bgra, name));
    ComPtr<IDXGIKeyedMutex> mutex;
    ASSERT_EQ(S_OK, bgra.As(&mutex));
    drawn = pattern(kWidth, kHeight, 3);
    ASSERT_EQ(S_OK, mutex->AcquireSync(kPanelMutexKey, 0));
    launcherContext->UpdateSubresource(bgra.Get(), 0, nullptr, drawn.data(), kWidth * 4, 0);
    ASSERT_EQ(S_OK, mutex->ReleaseSync(kPanelMutexKey));
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    EXPECT_EQ(DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, g_xr.info.format);
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_TRUE(drawn == shownPixels());
    CloseHandle(name);
}

TEST_F(PanelPictureWarp, UT38_SwapchainFormatIsTheSrgbOneOfTheSameOrder)
{
    const int64_t all[] = {28, 87, 91, 29};
    EXPECT_EQ(29, panelSwapchainFormat(kFormatRgba8, all, 4));
    EXPECT_EQ(29, panelSwapchainFormat(kFormatRgba8Srgb, all, 4));
    EXPECT_EQ(91, panelSwapchainFormat(kFormatBgra8, all, 4));
    EXPECT_EQ(91, panelSwapchainFormat(kFormatBgra8Srgb, all, 4));
    const int64_t some[] = {28, 87, 91};
    EXPECT_EQ(0, panelSwapchainFormat(kFormatRgba8, some, 3)) << "neither the linear nor the swapped format will do";
    EXPECT_EQ(0, panelSwapchainFormat(kFormatRgba8, nullptr, 0));
    EXPECT_EQ(0, panelSwapchainFormat(2, all, 4));
}

// ---- Busy --------------------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_TextureTheLauncherHoldsIsNotWaitedFor)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    const std::vector<uint32_t> first = drawn;

    ASSERT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 0));  // drawing
    const ULONGLONG begin = GetTickCount64();
    for (int i = 0; i < 100; ++i) EXPECT_EQ(PictureStep::NotYet, picture->copy(error));
    EXPECT_LT(GetTickCount64() - begin, 1000u) << "10 ms or more a frame";
    EXPECT_EQ(1, g_xr.released) << "no image without a new picture";
    EXPECT_TRUE(first == shownPixels()) << "the last picture stays";
    ASSERT_EQ(S_OK, texture.mutex->ReleaseSync(kPanelMutexKey));

    ASSERT_NO_FATAL_FAILURE(draw(2));
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_TRUE(drawn == shownPixels());
}

TEST_F(PanelPictureWarp, UT38_SwapchainImageThatIsNotReadyIsTriedAgainNotAcquiredAgain)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    g_xr.onWait = XR_TIMEOUT_EXPIRED;
    for (int i = 0; i < 5; ++i) EXPECT_EQ(PictureStep::NotYet, picture->copy(error));
    EXPECT_EQ(1, g_xr.acquired);
    EXPECT_EQ(0, g_xr.released);
    EXPECT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 0)) << "the launcher can go on drawing meanwhile";
    texture.mutex->ReleaseSync(kPanelMutexKey);
    g_xr.onWait = XR_SUCCESS;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_EQ(1, g_xr.acquired);
    EXPECT_TRUE(drawn == shownPixels());
}

// ---- Textures that can't be used ---------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_TextureNotAsAnnouncedIsRefusedAndAGoodOneWorks)
{
    launch();
    start();
    const PanelPictureSource good = source;
    const auto refused = [&](const char* what) {
        SCOPED_TRACE(what);
        error = PanelError{};
        // The same texture under another announcement: the layer opens it afresh.
        picture->dropTexture();
        EXPECT_EQ(PictureStep::TextureFailed, prepareAll());
        EXPECT_STRNE("", error.text);
        source = good;
    };
    source.widthPixels = kWidth + 64;
    refused("another width");
    source.heightPixels = kHeight + 64;
    refused("another height");
    source.format = kFormatBgra8;
    refused("another format");
    source.adapterLuid += 1;
    refused("another graphics adapter");
    source.textureId = newTextureId();
    refused("no such texture");
    source.launcherPid = 4;
    refused("another process's texture");

    picture->dropTexture();
    source.adapterLuid = 0;  // not known: opening it decides
    EXPECT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_TRUE(drawn == shownPixels());
}

TEST_F(PanelPictureWarp, UT38_TexturesOfAnotherShapeAreRefused)
{
    launch();
    texture.reset();
    start();
    D3D11_TEXTURE2D_DESC slices = sharedDesc(DXGI_FORMAT_R8G8B8A8_UNORM), mips = slices;
    slices.ArraySize = 2;
    mips.MipLevels = 2;
    for (const D3D11_TEXTURE2D_DESC& d : {slices, mips}) {
        SCOPED_TRACE(testing::Message() << d.ArraySize << " slices, " << d.MipLevels << " mips");
        source.textureId = newTextureId();
        ComPtr<ID3D11Texture2D> odd;
        HANDLE name = nullptr;
        ASSERT_NO_FATAL_FAILURE(makeOddTexture(d, odd, name));
        EXPECT_EQ(PictureStep::TextureFailed, prepareAll());
        CloseHandle(name);
    }
}

TEST_F(PanelPictureWarp, UT38_TextureAbandonedWhileDrawingIsRefused)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 0));
    // The launcher goes in the middle of a picture.
    texture.reset();
    launcherContext->ClearState();
    launcherContext->Flush();
    launcherContext.Reset();
    launcherDevice.Reset();
    EXPECT_EQ(PictureStep::TextureFailed, picture->copy(error));
    EXPECT_STRNE("", error.text);
    EXPECT_EQ(0, g_xr.released) << "a half-drawn picture isn't shown";

    // The next launcher's texture works.
    picture->dropTexture();
    ASSERT_NO_FATAL_FAILURE(makeDevice(launcherDevice, launcherContext));
    ASSERT_NO_FATAL_FAILURE(launch(kWidth, kHeight, 8));
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_TRUE(drawn == shownPixels());
}

// ---- Another texture -------------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_NewTextureOfTheSameSizeKeepsTheSwapchain)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    picture->dropTexture();
    EXPECT_EQ(g_xr.live, picture->swapchain());
    ASSERT_NO_FATAL_FAILURE(launch(kWidth, kHeight, 5));
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_TRUE(drawn == shownPixels());
    EXPECT_EQ(1, g_xr.created);
}

TEST_F(PanelPictureWarp, UT38_NewSizeGetsANewSwapchainAndTheOldOneGoes)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    g_xr.onWait = XR_TIMEOUT_EXPIRED;  // changed while an image is still acquired
    EXPECT_EQ(PictureStep::NotYet, picture->copy(error));
    g_xr.onWait = XR_SUCCESS;
    ASSERT_NO_FATAL_FAILURE(launch(512, 384, 6));
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_EQ(2, g_xr.created);
    EXPECT_EQ(1, g_xr.destroyed);
    EXPECT_EQ(512u, g_xr.info.width);
    EXPECT_EQ(384u, g_xr.info.height);
    EXPECT_EQ(g_xr.live, picture->swapchain());
    EXPECT_TRUE(drawn == shownPixels());
}

// ---- OpenXR fails ------------------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_FailedSwapchainCallsEndThePanelForTheSession)
{
    launch();
    struct Case {
        const char* what;
        XrResult FakeRuntime::*call;
    };
    for (const Case& c : {Case{"xrCreateSwapchain", &FakeRuntime::onCreate}, Case{"xrEnumerateSwapchainImages", &FakeRuntime::onImages},
             Case{"xrAcquireSwapchainImage", &FakeRuntime::onAcquire}, Case{"xrWaitSwapchainImage", &FakeRuntime::onWait},
             Case{"xrReleaseSwapchainImage", &FakeRuntime::onRelease}}) {
        SCOPED_TRACE(c.what);
        g_xr = FakeRuntime{};
        g_xr.device = gameDevice.Get();
        g_xr.*c.call = XR_ERROR_RUNTIME_FAILURE;
        ASSERT_NO_FATAL_FAILURE(start());
        error = PanelError{};
        PictureStep step = prepareAll();
        if (step == PictureStep::Done) step = picture->copy(error);
        EXPECT_EQ(PictureStep::SessionFailed, step);
        EXPECT_STRNE("", error.text);
        EXPECT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 0)) << "the launcher isn't locked out";
        texture.mutex->ReleaseSync(kPanelMutexKey);
        picture->endSession(true);
        EXPECT_EQ(g_xr.created, g_xr.destroyed) << "nothing left behind";
        EXPECT_EQ(0, g_xr.wrongOrders);
    }
}

TEST_F(PanelPictureWarp, UT38_RuntimeWithoutAFittingFormatMeansNoPanel)
{
    launch();
    for (const bool listFails : {false, true}) {
        SCOPED_TRACE(listFails ? "xrEnumerateSwapchainFormats fails" : "only linear formats");
        g_xr = FakeRuntime{};
        g_xr.device = gameDevice.Get();
        g_xr.formats = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT};
        if (listFails) g_xr.onFormats = XR_ERROR_RUNTIME_FAILURE;
        error = PanelError{};
        // At session start or with the picture (one of the other channel order might fit):
        // either way no panel, with a cause.
        if (picture->startSession(sessionDesc(), error)) {
            const PictureStep step = prepareAll();
            EXPECT_TRUE(step == PictureStep::TextureFailed || step == PictureStep::SessionFailed);
        }
        EXPECT_STRNE("", error.text);
        EXPECT_EQ(0, g_xr.created);
        picture->endSession(true);
    }
}

TEST_F(PanelPictureWarp, UT38_SessionWithoutADeviceOrAFunctionIsRefused)
{
    PanelPictureSession s = sessionDesc();
    s.nativeDevice = nullptr;
    EXPECT_FALSE(picture->startSession(s, error));
    EXPECT_STRNE("", error.text);
    void (*const missing[])(PanelXrFunctions&) = {[](PanelXrFunctions& f) { f.enumerateSwapchainFormats = nullptr; },
        [](PanelXrFunctions& f) { f.createSwapchain = nullptr; }, [](PanelXrFunctions& f) { f.destroySwapchain = nullptr; },
        [](PanelXrFunctions& f) { f.enumerateSwapchainImages = nullptr; }, [](PanelXrFunctions& f) { f.acquireSwapchainImage = nullptr; },
        [](PanelXrFunctions& f) { f.waitSwapchainImage = nullptr; }, [](PanelXrFunctions& f) { f.releaseSwapchainImage = nullptr; }};
    for (const auto remove : missing) {
        s = sessionDesc();
        remove(s.xr);
        error = PanelError{};
        EXPECT_FALSE(picture->startSession(s, error)) << "function " << (&remove - missing);
        EXPECT_STRNE("", error.text);
    }
}

// ---- The game's side ------------------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_CopyIgnoresAndKeepsTheGamesPredicationAndTargets)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;

    D3D11_TEXTURE2D_DESC d = sharedDesc(DXGI_FORMAT_R8G8B8A8_UNORM);
    d.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> target;
    ComPtr<ID3D11RenderTargetView> view;
    ASSERT_EQ(S_OK, gameDevice->CreateTexture2D(&d, nullptr, &target));
    ASSERT_EQ(S_OK, gameDevice->CreateRenderTargetView(target.Get(), nullptr, &view));
    gameContext->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);

    // An occlusion query over nothing is FALSE; with FALSE as the predicate's value the
    // context skips what comes next, copies included.
    const D3D11_QUERY_DESC q{D3D11_QUERY_OCCLUSION_PREDICATE, 0};
    ComPtr<ID3D11Predicate> predicate;
    ASSERT_EQ(S_OK, gameDevice->CreatePredicate(&q, &predicate));
    gameContext->Begin(predicate.Get());
    gameContext->End(predicate.Get());
    BOOL visible = TRUE;
    while (gameContext->GetData(predicate.Get(), &visible, sizeof(visible), 0) == S_FALSE) Sleep(1);
    ASSERT_FALSE(visible);
    gameContext->SetPredication(predicate.Get(), FALSE);

    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;

    ComPtr<ID3D11Predicate> after;
    BOOL value = TRUE;
    gameContext->GetPredication(&after, &value);
    EXPECT_EQ(predicate.Get(), after.Get());
    EXPECT_FALSE(value);
    ComPtr<ID3D11RenderTargetView> viewAfter;
    gameContext->OMGetRenderTargets(1, &viewAfter, nullptr);
    EXPECT_EQ(view.Get(), viewAfter.Get());
    gameContext->SetPredication(nullptr, FALSE);
    EXPECT_TRUE(drawn == shownPixels()) << "the copy was skipped";
}

TEST_F(PanelPictureWarp, UT38_CopyingDoesntAllocate)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    for (int i = 0; i < 5; ++i) ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    int done = 0;
    startCountingAllocations();
    for (int i = 0; i < 50; ++i) {
        if (picture->prepare(source, error) == PictureStep::Done && picture->copy(error) == PictureStep::Done) ++done;
    }
    const uint64_t allocations = stopCountingAllocations();
    EXPECT_EQ(50, done);
    EXPECT_EQ(0u, allocations);
}

// ---- Session end --------------------------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_EndSessionDestroysTheSwapchainOnlyWhileTheSessionExists)
{
    launch();
    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    g_xr.onWait = XR_TIMEOUT_EXPIRED;  // ends with an image still acquired
    EXPECT_EQ(PictureStep::NotYet, picture->copy(error));
    g_xr.onWait = XR_SUCCESS;
    picture->endSession(true);
    picture->endSession(true);
    EXPECT_EQ(1, g_xr.destroyed);
    EXPECT_EQ(XR_NULL_HANDLE, picture->swapchain());

    start();
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    picture->endSession(false);
    picture->endSession(true);
    EXPECT_EQ(2, g_xr.created);
    EXPECT_EQ(1, g_xr.destroyed) << "it went with its session";
    g_xr.live = XR_NULL_HANDLE;

    start();  // and a third session works
    ASSERT_EQ(PictureStep::Done, prepareAll()) << error.text;
    ASSERT_EQ(PictureStep::Done, picture->copy(error)) << error.text;
    EXPECT_TRUE(drawn == shownPixels());
}

// ---- All together --------------------------------------------------------------------------------------------------

TEST_F(PanelPictureWarp, UT38_MenuFromTheLauncherToTheHeadset)
{
    const std::wstring suffix = L".UT38.all." + std::to_wstring(GetCurrentProcessId());
    auto launcherOs = makeWindowsPanelShareOs(error, suffix.c_str());
    ASSERT_TRUE(launcherOs != nullptr) << error.text;
    auto gameOs = makeWindowsPanelShareOs(error, suffix.c_str());
    ASSERT_TRUE(gameOs != nullptr) << error.text;
    PanelShareWriter writer(*launcherOs);
    ASSERT_TRUE(writer.start(error)) << error.text;
    launch();
    PanelContent content = goodContent();
    content.textureId = source.textureId;
    content.widthPixels = kWidth;
    content.heightPixels = kHeight;
    content.adapterLuid = texture.adapterLuid;
    content.open = true;
    ASSERT_TRUE(writer.publish(content, error)) << error.text;

    std::vector<std::string> log;
    HeadsetPanel panel(PanelOptions{}, std::move(gameOs), std::move(picture), [&](const char* line) { log.emplace_back(line); });
    PanelSessionDesc desc;
    desc.picture = sessionDesc();
    desc.maxLayerCount = 16;
    ASSERT_TRUE(panel.startSession(desc)) << (log.empty() ? "" : log.back());
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    projection.space = (XrSpace)(uintptr_t)5;
    const XrCompositionLayerBaseHeader* layers[] = {reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection)};
    XrFrameEndInfo frame{XR_TYPE_FRAME_END_INFO};
    frame.layerCount = 1;
    frame.layers = layers;
    int64_t now = 0;
    const auto runFrame = [&] {
        const bool ask = panel.beginFrame(++now, panelSpaceOf(frame));
        return panel.addToFrame(frame, ask ? std::optional<Pose>(Pose{}) : std::nullopt);
    };

    const XrFrameEndInfo* submit = &frame;
    for (int i = 0; i < 5 && submit == &frame; ++i) submit = runFrame();
    ASSERT_NE(&frame, submit) << (log.empty() ? "" : log.back());
    EXPECT_EQ(g_xr.live, reinterpret_cast<const XrCompositionLayerQuad*>(submit->layers[1])->subImage.swapchain);
    EXPECT_TRUE(drawn == shownPixels());

    ASSERT_NO_FATAL_FAILURE(draw(9));
    ++content.pictureNumber;
    ASSERT_TRUE(writer.publish(content, error)) << error.text;
    EXPECT_NE(&frame, runFrame());
    EXPECT_TRUE(drawn == shownPixels());
    EXPECT_EQ(2, g_xr.released);

    writer.stop();
    EXPECT_EQ(&frame, runFrame());
    panel.endSession(true);
    EXPECT_EQ(1, g_xr.destroyed);
}
