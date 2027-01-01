// UT-14 and UT-38 in a D3D12 game (M14; SR-01, SR-19): the mask renderer (D3D12MaskRenderer.h)
// and the headset menu's picture (D3D11PanelPicture.h) on a WARP D3D12 device. The images are
// plain D3D12 textures in state RENDER_TARGET, as an OpenXR runtime hands them out, and are
// filled and read with D3D12 alone. Windows only.
//
// The box is MaskRendererWarpTest's: it covers the middle third of the eye's rectangle.

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11_1.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#ifndef XR_USE_GRAPHICS_API_D3D12
#define XR_USE_GRAPHICS_API_D3D12
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "D3D11PanelPicture.h"
#include "D3D12MaskRenderer.h"
#include "MaskMath.h"
#include "PanelTexture.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;

constexpr UINT kSize = 96;
constexpr float kHalfFovRad = 0.78539816339f;  // 45 degrees: tangent 1

const float kBoxPositions[] = {
    -0.25f, -0.25f, -0.75f, 0.25f, -0.25f, -0.75f, 0.25f, 0.25f, -0.75f, -0.25f, 0.25f, -0.75f,
    -0.25f, -0.25f, -1.25f, 0.25f, -0.25f, -1.25f, 0.25f, 0.25f, -1.25f, -0.25f, 0.25f, -1.25f,
};
const uint32_t kBoxIndices[] = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1, 3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};

srxr::MaskEyeDraw eye(uint32_t slice)
{
    srxr::MaskEyeDraw e;
    e.width = e.height = static_cast<int32_t>(kSize);
    e.arraySlice = slice;
    const srxr::mask::Fov fov{-kHalfFovRad, kHalfFovRad, kHalfFovRad, -kHalfFovRad};
    const srxr::mask::Mat4 m = srxr::mask::clipFromMesh(fov, srxr::detection::Pose{}, srxr::detection::Pose{}, 0.05f, 100.0f);
    std::memcpy(e.clipFromMesh, m.m, sizeof(e.clipFromMesh));
    return e;
}

// Red, green, blue, alpha from the lowest byte; alpha 200.
uint32_t gamePixel(UINT x, UINT y, UINT slice) { return (x * 2 + slice) | ((y * 2) << 8) | ((x + y) << 16) | (200u << 24); }

class D3D12Warp : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ComPtr<IDXGIFactory4> factory;
        ASSERT_EQ(S_OK, CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ASSERT_EQ(S_OK, factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
        ASSERT_EQ(S_OK, D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        ASSERT_EQ(S_OK, device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        ASSERT_EQ(S_OK, device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        ASSERT_EQ(S_OK, device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
        ASSERT_EQ(S_OK, list->Close());
        ASSERT_EQ(S_OK, device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ASSERT_NE(nullptr, done);
    }
    void TearDown() override
    {
        if (done != nullptr) CloseHandle(done);
    }

    ComPtr<ID3D12Resource> image(DXGI_FORMAT format, UINT w, UINT h, UINT slices, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = static_cast<UINT16>(slices);
        d.MipLevels = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Flags = flags;
        const bool target = (flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) != 0;
        ComPtr<ID3D12Resource> out;
        EXPECT_EQ(S_OK, device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                            target ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&out)));
        return out;
    }

    ComPtr<ID3D12Resource> buffer(D3D12_HEAP_TYPE type, UINT64 bytes)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes;
        d.Height = d.DepthOrArraySize = d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> out;
        EXPECT_EQ(S_OK, device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                            type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                            IID_PPV_ARGS(&out)));
        return out;
    }

    // Copies one slice of a texture in state RENDER_TARGET from or to a buffer, and waits for it.
    void copySlice(ID3D12Resource* texture, UINT slice, ID3D12Resource* rows, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, bool toTexture)
    {
        ASSERT_EQ(S_OK, allocator->Reset());
        ASSERT_EQ(S_OK, list->Reset(allocator.Get(), nullptr));
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = texture;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.StateAfter = toTexture ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION a{}, b{};
        a.pResource = texture;
        a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        a.SubresourceIndex = slice;
        b.pResource = rows;
        b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        b.PlacedFootprint = footprint;
        list->CopyTextureRegion(toTexture ? &a : &b, 0, 0, 0, toTexture ? &b : &a, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        ASSERT_EQ(S_OK, list->Close());
        ID3D12CommandList* const lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        ASSERT_EQ(S_OK, queue->Signal(fence.Get(), ++fenceValue));
        if (fence->GetCompletedValue() < fenceValue) {
            ASSERT_EQ(S_OK, fence->SetEventOnCompletion(fenceValue, done));
            ASSERT_EQ(WAIT_OBJECT_0, WaitForSingleObject(done, 20000));
        }
        ASSERT_EQ(S_OK, device->GetDeviceRemovedReason());
    }

    void fill(ID3D12Resource* texture, UINT slice)
    {
        const D3D12_RESOURCE_DESC d = texture->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&d, slice, 1, 0, &footprint, nullptr, nullptr, &bytes);
        ComPtr<ID3D12Resource> rows = buffer(D3D12_HEAP_TYPE_UPLOAD, bytes);
        uint8_t* to = nullptr;
        ASSERT_EQ(S_OK, rows->Map(0, nullptr, reinterpret_cast<void**>(&to)));
        for (UINT y = 0; y < d.Height; ++y) {
            for (UINT x = 0; x < d.Width; ++x) {
                const uint32_t pixel = gamePixel(x, y, slice);
                std::memcpy(to + static_cast<size_t>(y) * footprint.Footprint.RowPitch + static_cast<size_t>(x) * 4, &pixel, 4);
            }
        }
        rows->Unmap(0, nullptr);
        copySlice(texture, slice, rows.Get(), footprint, true);
    }

    std::vector<uint32_t> read(ID3D12Resource* texture, UINT slice)
    {
        const D3D12_RESOURCE_DESC d = texture->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&d, slice, 1, 0, &footprint, nullptr, nullptr, &bytes);
        ComPtr<ID3D12Resource> rows = buffer(D3D12_HEAP_TYPE_READBACK, bytes);
        copySlice(texture, slice, rows.Get(), footprint, false);
        std::vector<uint32_t> out(static_cast<size_t>(d.Width) * d.Height);
        const uint8_t* from = nullptr;
        if (FAILED(rows->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&from))))) return {};
        for (UINT y = 0; y < d.Height; ++y) {
            std::memcpy(&out[static_cast<size_t>(y) * static_cast<size_t>(d.Width)], from + static_cast<size_t>(y) * footprint.Footprint.RowPitch,
                static_cast<size_t>(d.Width) * 4);
        }
        rows->Unmap(0, nullptr);
        return out;
    }

    // The box cut out of this slice: alpha 0 in the middle third, 255 around it, colours kept.
    void expectBox(ID3D12Resource* texture, UINT slice)
    {
        const std::vector<uint32_t> got = read(texture, slice);
        ASSERT_EQ(static_cast<size_t>(kSize) * kSize, got.size());
        int wrong = 0, inside = 0;
        const auto at = [](UINT v) { return v >= kSize / 3 + 2 && v < kSize * 2 / 3 - 2 ? 1 : (v + 2 < kSize / 3 || v >= kSize * 2 / 3 + 2 ? -1 : 0); };
        for (UINT y = 0; y < kSize; ++y) {
            for (UINT x = 0; x < kSize; ++x) {
                const uint32_t pixel = got[static_cast<size_t>(y) * kSize + x];
                bool ok = (pixel & 0xFFFFFF) == (gamePixel(x, y, slice) & 0xFFFFFF);
                if (at(x) == 1 && at(y) == 1) {
                    ok = ok && (pixel >> 24) == 0;
                    ++inside;
                } else if (at(x) == -1 || at(y) == -1) {
                    ok = ok && (pixel >> 24) == 255;
                }
                if (!ok && wrong++ < 5) ADD_FAILURE() << "slice " << slice << " pixel " << x << ", " << y << " is " << std::hex << pixel;
            }
        }
        EXPECT_EQ(0, wrong);
        EXPECT_GT(inside, 0);
    }

    srxr::MaskSessionDesc session()
    {
        srxr::MaskSessionDesc desc;
        desc.nativeDevice = device.Get();
        desc.nativeQueue = queue.Get();
        desc.positions = kBoxPositions;
        desc.vertexCount = 8;
        desc.indices = kBoxIndices;
        desc.indexCount = 36;
        return desc;
    }

    static srxr::MaskSwapchainDesc swapchain(int64_t format, UINT slices)
    {
        srxr::MaskSwapchainDesc d;
        d.format = format;
        d.width = d.height = kSize;
        d.arraySize = slices;
        d.sampleCount = d.mipCount = 1;
        return d;
    }

    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 fenceValue = 0;
    HANDLE done = nullptr;
};
}  // namespace

TEST_F(D3D12Warp, UT14_CutsTheBoxIntoBothEyesOfAD3D12Image)
{
    const auto renderer = srxr::makeD3D12MaskRenderer();
    ASSERT_TRUE(renderer != nullptr);
    srxr::MaskRendererError error;
    for (int run = 0; run < 2; ++run) {  // the second session starts clean
        SCOPED_TRACE(run);
        ASSERT_TRUE(renderer->startSession(session(), error)) << error.text;
        ComPtr<ID3D12Resource> images[2];
        void* textures[2] = {};
        for (int i = 0; i < 2; ++i) {
            images[i] = image(DXGI_FORMAT_R8G8B8A8_TYPELESS, kSize, kSize, 2);
            ASSERT_TRUE(images[i] != nullptr);
            textures[i] = images[i].Get();
            ASSERT_NO_FATAL_FAILURE(fill(images[i].Get(), 0));
            ASSERT_NO_FATAL_FAILURE(fill(images[i].Get(), 1));
        }
        ASSERT_TRUE(renderer->addSwapchain(7, swapchain(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 2), textures, 2, error)) << error.text;
        const srxr::MaskEyeDraw eyes[] = {eye(0), eye(1)};
        for (uint32_t frame = 0; frame < 6; ++frame) ASSERT_TRUE(renderer->draw(7, frame % 2, eyes, 2, error)) << error.text;
        for (const auto& drawn : images) {
            expectBox(drawn.Get(), 0);
            expectBox(drawn.Get(), 1);
        }
        EXPECT_FALSE(renderer->draw(7, 2, eyes, 2, error)) << "there are two images";
        EXPECT_FALSE(renderer->draw(8, 0, eyes, 2, error)) << "another swapchain";
        renderer->removeSwapchain(7);
        EXPECT_FALSE(renderer->draw(7, 0, eyes, 2, error));
        renderer->endSession();
    }
    renderer->endSession();
}

TEST_F(D3D12Warp, UT49_LaysTheVeilAndMeasuresAD3D12Image)
{
    const auto renderer = srxr::makeD3D12MaskRenderer();
    ASSERT_TRUE(renderer != nullptr);
    srxr::MaskRendererError error;
    ASSERT_TRUE(renderer->startSession(session(), error)) << error.text;
    ASSERT_TRUE(renderer->canLight());
    ComPtr<ID3D12Resource> texture = image(DXGI_FORMAT_R8G8B8A8_TYPELESS, kSize, kSize, 2);
    ASSERT_TRUE(texture != nullptr);
    ASSERT_NO_FATAL_FAILURE(fill(texture.Get(), 0));
    ASSERT_NO_FATAL_FAILURE(fill(texture.Get(), 1));
    void* textures[1] = {texture.Get()};
    ASSERT_TRUE(renderer->addSwapchain(7, swapchain(DXGI_FORMAT_R8G8B8A8_UNORM, 2), textures, 1, error)) << error.text;
    srxr::MaskLight light;
    light.on = true;
    light.veil[0] = 0.2f;
    light.veil[3] = 0.6f;
    light.area[2] = light.area[3] = 1.0f;
    const srxr::MaskEyeDraw eyes[] = {eye(0), eye(1)};
    renderer->setLight(light);
    ASSERT_TRUE(renderer->draw(7, 0, eyes, 2, error)) << error.text;
    for (UINT slice = 0; slice < 2; ++slice) {
        const std::vector<uint32_t> got = read(texture.Get(), slice);
        ASSERT_EQ(static_cast<size_t>(kSize) * kSize, got.size());
        const uint32_t middle = got[static_cast<size_t>(kSize / 2) * kSize + kSize / 2];
        EXPECT_NEAR(51.0, static_cast<double>(middle & 255), 1.0);
        EXPECT_EQ(0u, (middle >> 8) & 0xFFFF);
        EXPECT_NEAR(153.0, static_cast<double>(middle >> 24), 1.0);
        EXPECT_EQ((gamePixel(1, 1, slice) & 0xFFFFFF) | 0xFF000000u, got[kSize + 1]) << "the game's picture stays";
    }
    float rgb[3] = {-1.0f, -1.0f, -1.0f};
    bool measured = false;
    for (int i = 0; i < 200 && !measured; ++i) {
        renderer->setLight(light);
        ASSERT_TRUE(renderer->draw(7, 0, eyes, 2, error)) << error.text;
        measured = renderer->takeLight(rgb);
        Sleep(1);
    }
    EXPECT_TRUE(measured);
    for (const float part : rgb) {
        EXPECT_GE(part, 0.0f);
        EXPECT_LE(part, 1.0f);
    }
    renderer->endSession();
}

TEST_F(D3D12Warp, UT14_RefusesWhatItCantDrawInto)
{
    const auto renderer = srxr::makeD3D12MaskRenderer();
    srxr::MaskRendererError error;
    srxr::MaskSessionDesc noQueue = session();
    noQueue.nativeQueue = nullptr;
    EXPECT_FALSE(renderer->startSession(noQueue, error));
    EXPECT_STRNE("", error.text);
    ASSERT_TRUE(renderer->startSession(session(), error)) << error.text;

    const auto refused = [&](const ComPtr<ID3D12Resource>& resource, int64_t format) {
        void* textures[] = {resource.Get()};
        error = {};
        EXPECT_FALSE(renderer->addSwapchain(1, swapchain(format, 1), textures, 1, error));
        EXPECT_STRNE("", error.text);
    };
    refused(image(DXGI_FORMAT_R8G8B8A8_UNORM, kSize, kSize, 1, D3D12_RESOURCE_FLAG_NONE), DXGI_FORMAT_R8G8B8A8_UNORM);
    refused(image(DXGI_FORMAT_R11G11B10_FLOAT, kSize, kSize, 1), DXGI_FORMAT_R11G11B10_FLOAT);  // no alpha
    refused(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
}

// ---- The headset menu ------------------------------------------------------------------------

namespace
{
// The runtime below the layer: one swapchain of two D3D12 images.
struct Runtime {
    std::vector<ComPtr<ID3D12Resource>> images;
    uint32_t next = 0;
    int released = 0;
} g_runtime;

XrResult XRAPI_CALL xrFormats(XrSession, uint32_t capacity, uint32_t* count, int64_t* formats)
{
    *count = 1;
    if (capacity > 0) formats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrCreate(XrSession, const XrSwapchainCreateInfo*, XrSwapchain* swapchain)
{
    *swapchain = (XrSwapchain)(uintptr_t)0x99;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrDestroy(XrSwapchain) { return XR_SUCCESS; }
XrResult XRAPI_CALL xrImages(XrSwapchain, uint32_t capacity, uint32_t* count, XrSwapchainImageBaseHeader* images)
{
    *count = static_cast<uint32_t>(g_runtime.images.size());
    auto* out = reinterpret_cast<XrSwapchainImageD3D12KHR*>(images);
    for (uint32_t i = 0; capacity > 0 && i < *count; ++i) {
        if (out[i].type != XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR) return XR_ERROR_VALIDATION_FAILURE;
        out[i].texture = g_runtime.images[i].Get();
    }
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrAcquire(XrSwapchain, const XrSwapchainImageAcquireInfo*, uint32_t* index)
{
    *index = g_runtime.next;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL xrWait(XrSwapchain, const XrSwapchainImageWaitInfo*) { return XR_SUCCESS; }
XrResult XRAPI_CALL xrRelease(XrSwapchain, const XrSwapchainImageReleaseInfo*)
{
    ++g_runtime.released;
    g_runtime.next = (g_runtime.next + 1) % static_cast<uint32_t>(g_runtime.images.size());
    return XR_SUCCESS;
}
}  // namespace

TEST_F(D3D12Warp, UT38_TheLaunchersPictureArrivesInAD3D12Game)
{
    using namespace srxr::panel;
    constexpr UINT w = 128, h = 96;
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ComPtr<ID3D11Device> launcher;
    ComPtr<ID3D11DeviceContext> context;
    ASSERT_EQ(S_OK, D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &launcher, nullptr, &context));
    PanelError error;
    PanelTexture texture;
    ASSERT_TRUE(createPanelTexture(launcher.Get(), w, h, 12001, texture, error)) << error.text;

    g_runtime = Runtime{};
    for (int i = 0; i < 2; ++i) g_runtime.images.push_back(image(DXGI_FORMAT_R8G8B8A8_TYPELESS, w, h, 1));
    const auto picture = makeD3D11PanelPicture();
    PanelPictureSession s;
    s.nativeDevice = device.Get();
    s.nativeQueue = queue.Get();
    s.session = (XrSession)(uintptr_t)0x77;
    s.xr = PanelXrFunctions{xrFormats, xrCreate, xrDestroy, xrImages, xrAcquire, xrWait, xrRelease};
    ASSERT_TRUE(picture->startSession(s, error)) << error.text;

    PanelPictureSource source;
    source.launcherPid = GetCurrentProcessId();
    source.textureId = 12001;
    source.widthPixels = w;
    source.heightPixels = h;
    source.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    source.adapterLuid = texture.adapterLuid;
    for (uint32_t shown = 0; shown < 3; ++shown) {
        SCOPED_TRACE(shown);
        std::vector<uint32_t> pixels(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = (static_cast<uint32_t>(i) * 2654435761u) ^ shown;
        ASSERT_EQ(S_OK, texture.mutex->AcquireSync(kPanelMutexKey, 1000));
        context->UpdateSubresource(texture.texture.Get(), 0, nullptr, pixels.data(), w * 4, 0);
        ASSERT_EQ(S_OK, texture.mutex->ReleaseSync(kPanelMutexKey));

        PictureStep step = PictureStep::NotYet;
        for (int i = 0; i < 5 && step == PictureStep::NotYet; ++i) step = picture->prepare(source, error);
        ASSERT_EQ(PictureStep::Done, step) << error.text;
        const uint32_t into = g_runtime.next;
        step = PictureStep::NotYet;
        for (int i = 0; i < 200 && step == PictureStep::NotYet; ++i) {
            step = picture->copy(error);
            if (step == PictureStep::NotYet) Sleep(5);
        }
        ASSERT_EQ(PictureStep::Done, step) << error.text;
        EXPECT_EQ(pixels, read(g_runtime.images[into].Get(), 0));
    }
    EXPECT_EQ(3, g_runtime.released);
    picture->endSession(true);
    g_runtime = Runtime{};
}
