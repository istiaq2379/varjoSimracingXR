#pragma once

// The game around FrameHookLayer in the UT-15, UT-24, UT-27 and UT-28 tests: a mock loader,
// a D3D11 game that runs frames through the hooks (MaskGame), the fixtures, and the math
// that says where a mask must be drawn, worked out by hand. The runtime and the renderer
// are fakes (FakeNextLayer.hpp, FakeMaskRenderer.hpp).

#include <gtest/gtest.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <optional>
#include "FakeMaskRenderer.hpp"
#include "FakeNextLayer.hpp"
#include "FrameHookLayer.h"
#include "MaskMath.h"
#include "MaskSettings.h"
#include "FrameHookTestSupport.hpp"

using srxr_test::fakeFunction;
using srxr_test::fakeHandle;
using srxr_test::fakeNext;

namespace framehook_test
{
constexpr int64_t kMs = 1'000'000;
const char* const kHookedNames[] = {"xrGetInstanceProcAddr", "xrWaitFrame", "xrEndFrame", "xrDestroyInstance"};
const char* const kUnhookedNames[] = {"xrCreateSession", "xrBeginFrame", "xrPollEvent"};
const char* const kGameExtensions[] = {"XR_KHR_D3D11_enable", "XR_UT_extension_the_runtime_lacks"};

// A zeroed OpenXR struct with its type set.
template <typename T>
T xrStruct(XrStructureType type)
{
    T s{};
    s.type = type;
    return s;
}

inline XRAPI_ATTR void XRAPI_CALL sentinelFunction() {}
inline PFN_xrVoidFunction sentinel() { return reinterpret_cast<PFN_xrVoidFunction>(&sentinelFunction); }

inline XrNegotiateLoaderInfo loaderInfo()
{
    // What the OpenXR loader passes today.
    XrNegotiateLoaderInfo info{};
    info.structType = XR_LOADER_INTERFACE_STRUCT_LOADER_INFO;
    info.structVersion = XR_LOADER_INFO_STRUCT_VERSION;
    info.structSize = sizeof(XrNegotiateLoaderInfo);
    info.minInterfaceVersion = 1;
    info.maxInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    info.minApiVersion = XR_MAKE_VERSION(1, 0, 0);
    info.maxApiVersion = XR_MAKE_VERSION(1, 0x3ff, 0xfff);
    return info;
}

inline XrNegotiateApiLayerRequest emptyRequest()
{
    XrNegotiateApiLayerRequest request{};
    request.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST;
    request.structVersion = XR_API_LAYER_INFO_STRUCT_VERSION;
    request.structSize = sizeof(XrNegotiateApiLayerRequest);
    return request;
}

inline XrInstanceCreateInfo gameCreateInfo()
{
    XrInstanceCreateInfo info = xrStruct<XrInstanceCreateInfo>(XR_TYPE_INSTANCE_CREATE_INFO);
    std::snprintf(info.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "%s", "UT fake game");
    info.applicationInfo.applicationVersion = 7;
    std::snprintf(info.applicationInfo.engineName, XR_MAX_ENGINE_NAME_SIZE, "%s", "UT engine");
    info.applicationInfo.engineVersion = 3;
    info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    info.enabledExtensionCount = 2;
    info.enabledExtensionNames = kGameExtensions;
    return info;
}

// The loader's side of xrCreateApiLayerInstance: our layer's link, then one more
// layer's link after it, which the fake next layer only ever sees, never calls.
struct LoaderChain {
    XrApiLayerNextInfo downstream{};
    XrApiLayerNextInfo ours{};
    XrApiLayerCreateInfo createInfo{};
    int loaderInstanceTag = 0;

    LoaderChain()
    {
        downstream.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_NEXT_INFO;
        downstream.structVersion = XR_API_LAYER_NEXT_INFO_STRUCT_VERSION;
        downstream.structSize = sizeof(XrApiLayerNextInfo);
        std::snprintf(downstream.layerName, XR_MAX_API_LAYER_NAME_SIZE, "%s", "XR_APILAYER_UT_downstream");
        downstream.nextGetInstanceProcAddr = &srxr_test::fakeNextGetInstanceProcAddr;
        downstream.nextCreateApiLayerInstance = &srxr_test::fakeNextCreateApiLayerInstance;
        downstream.next = nullptr;

        ours = downstream;
        std::snprintf(ours.layerName, XR_MAX_API_LAYER_NAME_SIZE, "%s", SRXR_LAYER_NAME);
        ours.next = &downstream;

        createInfo.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_CREATE_INFO;
        createInfo.structVersion = XR_API_LAYER_CREATE_INFO_STRUCT_VERSION;
        createInfo.structSize = sizeof(XrApiLayerCreateInfo);
        createInfo.loaderInstance = &loaderInstanceTag;
        std::snprintf(createInfo.settings_file_location, XR_API_LAYER_MAX_SETTINGS_PATH_SIZE, "%s", "ut-layer-settings.json");
        createInfo.nextInfo = &ours;
    }
    LoaderChain(const LoaderChain&) = delete;
    LoaderChain& operator=(const LoaderChain&) = delete;
};
}  // namespace framehook_test
using namespace framehook_test;

class FrameHookLayerFixture : public ::testing::Test
{
protected:
    void SetUp() override
    {
        srxr_test::resetFakeNext();
        srxr_test::setFakeClock(5'000 * kMs, 1'000);
    }
    void TearDown() override { srxr::setActiveLayerForTesting(nullptr); }

    srxr::FrameHookSettings settingsWithLog(const std::filesystem::path& logFile) const
    {
        srxr::FrameHookSettings settings;
        settings.logFile = logFile;
        settings.logQueueLines = 64;
        settings.timingWindowNs = 100 * kMs;
        settings.timingCapacityFrames = 64;
        return settings;
    }
    std::filesystem::path goodLog(const char* name = "layer.log") const { return m_dir.path() / "logs" / name; }
    // A log path that can't be opened: its folder would sit under a regular file.
    std::filesystem::path unopenableLog() const
    {
        const std::filesystem::path blocker = m_dir.path() / "not-a-folder";
        srxr_test::writeTextFile(blocker, "x");
        return blocker / "logs" / "layer.log";
    }

    // A layer the entry points route to, as the loader would reach it.
    std::unique_ptr<srxr::FrameHookLayer> makeActiveLayer(const srxr::FrameHookSettings& settings,
        srxr::FrameHookLayer::ClockNs clock = &srxr_test::fakeClockNs)
    {
        auto layer = std::make_unique<srxr::FrameHookLayer>(SRXR_LAYER_NAME, settings, clock);
        srxr::setActiveLayerForTesting(layer.get());
        return layer;
    }

    static XrResult negotiate(XrNegotiateApiLayerRequest* request)
    {
        const XrNegotiateLoaderInfo info = loaderInfo();
        return srxr::negotiateLoaderApiLayerInterface(&info, SRXR_LAYER_NAME, request);
    }

    static PFN_xrVoidFunction lookup(const XrNegotiateApiLayerRequest& request, XrInstance instance, const char* name, XrResult* result = nullptr)
    {
        PFN_xrVoidFunction function = sentinel();
        const XrResult r = request.getInstanceProcAddr(instance, name, &function);
        if (result != nullptr) *result = r;
        return function;
    }

    // Runs count frames through the layer's hooked functions; returns how many calls didn't return XR_SUCCESS.
    static int runFrames(PFN_xrWaitFrame waitFrame, PFN_xrEndFrame endFrame, XrSession session, int count,
                         std::chrono::milliseconds pause = std::chrono::milliseconds(0))
    {
        int failures = 0;
        for (int i = 0; i < count; ++i) {
            XrFrameWaitInfo waitInfo = xrStruct<XrFrameWaitInfo>(XR_TYPE_FRAME_WAIT_INFO);
            XrFrameState state = xrStruct<XrFrameState>(XR_TYPE_FRAME_STATE);
            if (waitFrame(session, &waitInfo, &state) != XR_SUCCESS) ++failures;
            XrFrameEndInfo endInfo = xrStruct<XrFrameEndInfo>(XR_TYPE_FRAME_END_INFO);
            endInfo.displayTime = state.predictedDisplayTime;
            endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
            if (endFrame(session, &endInfo) != XR_SUCCESS) ++failures;
            if (pause.count() > 0) std::this_thread::sleep_for(pause);
        }
        return failures;
    }

    srxr_test::TempDir m_dir;
};

// Test suites named after the plan's modules.
class LayerDispatch : public FrameHookLayerFixture
{
};
class FrameHook : public FrameHookLayerFixture
{
};

namespace framehook_test
{
const char* const kMaskHookNames[] = {"xrCreateSession", "xrDestroySession", "xrCreateSwapchain", "xrDestroySwapchain",
    "xrAcquireSwapchainImage", "xrWaitSwapchainImage", "xrReleaseSwapchainImage", "xrLocateViews"};
constexpr int64_t kDxgiR8G8B8A8UnormSrgb = 29;
constexpr int32_t kEyeWidth = 1000;
constexpr int32_t kEyeHeight = 800;
constexpr XrCompositionLayerFlags kMaskFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT | XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
constexpr XrSystemId kSystemId = 0x5157;

inline srxr::MaskSettingsLoad maskLoad(srxr::LayerMode mode)
{
    srxr::MaskSettingsLoad load;
    load.settings = srxr::defaultMaskSettings();
    load.settings.mode = mode;
    return load;
}

// The game: an instance, a D3D11 session, one swapchain per eye, and its frame structs
// of the latest frame (kept so a test can see what the layer passed down).
struct MaskGame {
    LoaderChain chain;
    XrNegotiateApiLayerRequest request = emptyRequest();
    XrInstance instance = XR_NULL_HANDLE;
    PFN_xrWaitFrame waitFrame = nullptr;
    PFN_xrEndFrame endFrame = nullptr;
    PFN_xrCreateSession createSession = nullptr;
    PFN_xrDestroySession destroySession = nullptr;
    PFN_xrCreateSwapchain createSwapchain = nullptr;
    PFN_xrDestroySwapchain destroySwapchain = nullptr;
    PFN_xrAcquireSwapchainImage acquire = nullptr;
    PFN_xrWaitSwapchainImage waitImage = nullptr;
    PFN_xrReleaseSwapchainImage release = nullptr;
    PFN_xrLocateViews locateViews = nullptr;
    PFN_xrDestroyInstance destroyInstance = nullptr;

    void* device = reinterpret_cast<void*>(static_cast<uintptr_t>(0xD3D11));
    srxr_test::FakeGraphicsBindingD3D11 binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR, nullptr, nullptr};
    XrSessionCreateInfo sessionInfo{};
    XrSession session = XR_NULL_HANDLE;
    XrSwapchain swapchains[2] = {};
    XrSpace space = fakeHandle<XrSpace>(0x7001);
    XrRect2Di rects[2] = {{{0, 0}, {kEyeWidth, kEyeHeight}}, {{0, 0}, {kEyeWidth, kEyeHeight}}};
    XrCompositionLayerFlags gameFlags = XR_COMPOSITION_LAYER_CORRECT_CHROMATIC_ABERRATION_BIT;
    // How the next frames run (a test changes these between frames).
    bool skipWait[2] = {false, false};  // release the eye's image without waiting on it
    XrSpace locateSpace = XR_NULL_HANDLE;  // non-null: views located in this space instead of space
    XrViewConfigurationType locateConfig = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    XrSpace extraLocateSpace = XR_NULL_HANDLE;  // non-null: a second locate (culling, say) in this space after the first
    uint32_t submittedViewCount = 2;  // views in the projection layer
    bool noProjection = false;  // the frame ends without any layer (the game is loading)
    // Called after each eye's xrReleaseSwapchainImage returned (a test publishes a new box
    // between the two eyes with it). Empty: nothing; an empty std::function doesn't allocate.
    std::function<void(int eye)> afterRelease;

    // The latest frame.
    XrViewState viewState{};
    XrView views[4] = {};
    XrView extraViews[4] = {};
    uint32_t viewCount = 0;
    uint32_t acquired[2] = {};
    XrResult releaseResults[2] = {};
    XrCompositionLayerProjectionView projectionViews[4] = {};
    XrCompositionLayerProjection projection{};
    const XrCompositionLayerBaseHeader* layers[1] = {};
    XrFrameEndInfo endInfo{};
    XrResult endResult = XR_SUCCESS;
    // Byte copies of the frame structs taken just before xrEndFrame.
    XrCompositionLayerProjectionView projectionViewsBefore[4] = {};
    XrCompositionLayerProjection projectionBefore{};
    const XrCompositionLayerBaseHeader* layersBefore[1] = {};
    XrFrameEndInfo endInfoBefore{};

    bool gameStructsUnchanged() const
    {
        return std::memcmp(projectionViews, projectionViewsBefore, sizeof(projectionViews)) == 0 &&
               std::memcmp(&projection, &projectionBefore, sizeof(projection)) == 0 &&
               std::memcmp(layers, layersBefore, sizeof(layers)) == 0 && std::memcmp(&endInfo, &endInfoBefore, sizeof(endInfo)) == 0;
    }

    // One frame as a D3D11 game runs it: wait, locate the views, acquire, wait and release
    // each eye's image, end the frame with one projection layer. Returns the number of
    // calls that didn't return XR_SUCCESS. No gtest assertions, so it can run while
    // allocations are counted.
    int frame()
    {
        int failures = 0;
        XrFrameWaitInfo waitInfo = xrStruct<XrFrameWaitInfo>(XR_TYPE_FRAME_WAIT_INFO);
        XrFrameState state = xrStruct<XrFrameState>(XR_TYPE_FRAME_STATE);
        if (waitFrame(session, &waitInfo, &state) != XR_SUCCESS) ++failures;

        XrViewLocateInfo locateInfo = xrStruct<XrViewLocateInfo>(XR_TYPE_VIEW_LOCATE_INFO);
        locateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locateInfo.displayTime = state.predictedDisplayTime;
        locateInfo.viewConfigurationType = locateConfig;
        locateInfo.space = locateSpace != XR_NULL_HANDLE ? locateSpace : space;
        viewState = xrStruct<XrViewState>(XR_TYPE_VIEW_STATE);
        for (XrView& v : views) v = xrStruct<XrView>(XR_TYPE_VIEW);
        viewCount = 0;
        if (locateViews(session, &locateInfo, &viewState, 4, &viewCount, views) != XR_SUCCESS) ++failures;
        if (extraLocateSpace != XR_NULL_HANDLE) {
            XrViewLocateInfo extraInfo = locateInfo;
            extraInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            extraInfo.space = extraLocateSpace;
            XrViewState extraState = xrStruct<XrViewState>(XR_TYPE_VIEW_STATE);
            for (XrView& v : extraViews) v = xrStruct<XrView>(XR_TYPE_VIEW);
            uint32_t extraCount = 0;
            if (locateViews(session, &extraInfo, &extraState, 4, &extraCount, extraViews) != XR_SUCCESS) ++failures;
        }

        for (int e = 0; e < 2; ++e) {
            XrSwapchainImageAcquireInfo acquireInfo = xrStruct<XrSwapchainImageAcquireInfo>(XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO);
            if (acquire(swapchains[e], &acquireInfo, &acquired[e]) != XR_SUCCESS) ++failures;
            XrSwapchainImageWaitInfo imageWaitInfo = xrStruct<XrSwapchainImageWaitInfo>(XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO);
            imageWaitInfo.timeout = XR_INFINITE_DURATION;
            if (!skipWait[e] && waitImage(swapchains[e], &imageWaitInfo) != XR_SUCCESS) ++failures;
            XrSwapchainImageReleaseInfo releaseInfo = xrStruct<XrSwapchainImageReleaseInfo>(XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO);
            releaseResults[e] = release(swapchains[e], &releaseInfo);
            if (releaseResults[e] != XR_SUCCESS) ++failures;
            if (afterRelease) afterRelease(e);
        }

        for (int e = 0; e < 4; ++e) {
            const int eye = e < 2 ? e : 1;  // views 2 and 3 (quad views) repeat eye 1's image
            projectionViews[e] = xrStruct<XrCompositionLayerProjectionView>(XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW);
            projectionViews[e].pose = views[eye].pose;
            projectionViews[e].fov = views[eye].fov;
            projectionViews[e].subImage.swapchain = swapchains[eye];
            projectionViews[e].subImage.imageRect = rects[eye];
            projectionViews[e].subImage.imageArrayIndex = 0;
        }
        projection = xrStruct<XrCompositionLayerProjection>(XR_TYPE_COMPOSITION_LAYER_PROJECTION);
        projection.layerFlags = gameFlags;
        projection.space = space;
        projection.viewCount = submittedViewCount;
        projection.views = projectionViews;
        layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
        endInfo = xrStruct<XrFrameEndInfo>(XR_TYPE_FRAME_END_INFO);
        endInfo.displayTime = state.predictedDisplayTime;
        endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        endInfo.layerCount = noProjection ? 0 : 1;
        endInfo.layers = layers;
        std::memcpy(projectionViewsBefore, projectionViews, sizeof(projectionViews));
        std::memcpy(&projectionBefore, &projection, sizeof(projection));
        std::memcpy(layersBefore, layers, sizeof(layers));
        std::memcpy(&endInfoBefore, &endInfo, sizeof(endInfo));
        endResult = endFrame(session, &endInfo);
        if (endResult != XR_SUCCESS) ++failures;
        return failures;
    }

    int frames(int count, std::chrono::milliseconds pause = std::chrono::milliseconds(0))
    {
        int failures = 0;
        for (int i = 0; i < count; ++i) {
            failures += frame();
            if (pause.count() > 0) std::this_thread::sleep_for(pause);
        }
        return failures;
    }
};

// The last xrEndFrame the runtime got is the game's own frame, as the game sent it.
inline void expectGamesFrameWentDown(const MaskGame& g)
{
    const srxr_test::FakeNext& f = fakeNext();
    EXPECT_TRUE(g.gameStructsUnchanged());
    EXPECT_EQ(&g.endInfo, f.endInfoPtr);
    EXPECT_EQ(XR_ENVIRONMENT_BLEND_MODE_OPAQUE, f.endInfoCopy.environmentBlendMode);
    EXPECT_EQ(g.endInfo.displayTime, f.endInfoCopy.displayTime);
    ASSERT_EQ(1u, f.endInfoCopy.layerCount);
    EXPECT_EQ(g.layers[0], f.endLayers[0]);
    ASSERT_TRUE(f.endHadProjection);
    EXPECT_EQ(g.gameFlags, f.endProjectionCopy.layerFlags);
    EXPECT_EQ(g.space, f.endProjectionCopy.space);
    EXPECT_EQ(static_cast<const XrCompositionLayerProjectionView*>(g.projectionViews), f.endProjectionCopy.views);
}

// The last xrEndFrame the runtime got is the masked copy: ALPHA_BLEND, the game's flags
// plus source alpha and unpremultiplied alpha, everything else as the game sent it; the
// game's own structs untouched.
inline void expectMaskedFrameWentDown(const MaskGame& g)
{
    const srxr_test::FakeNext& f = fakeNext();
    EXPECT_TRUE(g.gameStructsUnchanged());
    EXPECT_NE(&g.endInfo, f.endInfoPtr);
    EXPECT_EQ(XR_TYPE_FRAME_END_INFO, f.endInfoCopy.type);
    EXPECT_EQ(XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND, f.endInfoCopy.environmentBlendMode);
    EXPECT_EQ(g.endInfo.displayTime, f.endInfoCopy.displayTime);
    EXPECT_EQ(g.endInfo.next, f.endInfoCopy.next);
    ASSERT_EQ(1u, f.endInfoCopy.layerCount);
    ASSERT_TRUE(f.endHadProjection);
    EXPECT_EQ(XR_TYPE_COMPOSITION_LAYER_PROJECTION, f.endProjectionCopy.type);
    EXPECT_EQ(g.gameFlags | kMaskFlags, f.endProjectionCopy.layerFlags);
    EXPECT_EQ(g.space, f.endProjectionCopy.space);
    EXPECT_EQ(g.projection.next, f.endProjectionCopy.next);
    ASSERT_EQ(2u, f.endProjectionCopy.viewCount);
    for (int e = 0; e < 2; ++e) {
        SCOPED_TRACE(e);
        const XrCompositionLayerProjectionView& sent = f.endProjectionViews[e];
        const XrCompositionLayerProjectionView& game = g.projectionViews[e];
        EXPECT_EQ(0, std::memcmp(&game.pose, &sent.pose, sizeof(XrPosef)));
        EXPECT_EQ(0, std::memcmp(&game.fov, &sent.fov, sizeof(XrFovf)));
        EXPECT_EQ(game.subImage.swapchain, sent.subImage.swapchain);
        EXPECT_EQ(game.subImage.imageArrayIndex, sent.subImage.imageArrayIndex);
        EXPECT_EQ(0, std::memcmp(&game.subImage.imageRect, &sent.subImage.imageRect, sizeof(XrRect2Di)));
    }
}

// Log lines that report the fallback cause (not the once-a-second mask summary).
inline size_t fallbackLines(const std::vector<std::string>& lines, const std::string& cause)
{
    size_t n = 0;
    for (const std::string& line : lines) {
        if (line.find("Masking off for this session") != std::string::npos && line.find(cause) != std::string::npos) ++n;
    }
    return n;
}

// A frame-path log line (LayerLog::write) is dropped, and counted, when the writer holds
// the queue at that moment (LayerLog.h). So a line logged once from the frame path is
// there exactly once, or missing with a dropped line counted; never twice, never lost
// silently.
inline void expectFramePathLineOnce(size_t count, uint64_t droppedLines, const char* what)
{
    EXPECT_LE(count, 1u) << what;
    if (count == 0) EXPECT_GT(droppedLines, 0u) << what << " missing from the log, and no dropped line counted";
}

inline srxr::mask::Fov toFov(const XrFovf& f) { return {f.angleLeft, f.angleRight, f.angleUp, f.angleDown}; }
inline srxr::detection::Pose toPose(const XrPosef& p)
{
    srxr::detection::Pose pose;
    pose.orientation = {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
    pose.position = {p.position.x, p.position.y, p.position.z};
    return pose;
}
}  // namespace framehook_test
using namespace framehook_test;

class FrameHookMask : public FrameHook
{
protected:
    void SetUp() override
    {
        FrameHook::SetUp();
        srxr_test::resetFakeRenderer();
    }

    srxr::FrameHookSettings maskSettings(srxr::LayerMode mode)
    {
        srxr::FrameHookSettings settings = settingsWithLog(goodLog());
        settings.loadMaskSettings = [mode]() { return maskLoad(mode); };
        settings.makeMaskRenderer = srxr_test::fakeMaskRendererFactory();
        return settings;
    }

    void startInstance(MaskGame& g)
    {
        ASSERT_EQ(XR_SUCCESS, negotiate(&g.request));
        const XrInstanceCreateInfo game = gameCreateInfo();
        ASSERT_EQ(XR_SUCCESS, g.request.createApiLayerInstance(&game, &g.chain.createInfo, &g.instance));
        g.waitFrame = reinterpret_cast<PFN_xrWaitFrame>(lookup(g.request, g.instance, "xrWaitFrame"));
        g.endFrame = reinterpret_cast<PFN_xrEndFrame>(lookup(g.request, g.instance, "xrEndFrame"));
        g.createSession = reinterpret_cast<PFN_xrCreateSession>(lookup(g.request, g.instance, "xrCreateSession"));
        g.destroySession = reinterpret_cast<PFN_xrDestroySession>(lookup(g.request, g.instance, "xrDestroySession"));
        g.createSwapchain = reinterpret_cast<PFN_xrCreateSwapchain>(lookup(g.request, g.instance, "xrCreateSwapchain"));
        g.destroySwapchain = reinterpret_cast<PFN_xrDestroySwapchain>(lookup(g.request, g.instance, "xrDestroySwapchain"));
        g.acquire = reinterpret_cast<PFN_xrAcquireSwapchainImage>(lookup(g.request, g.instance, "xrAcquireSwapchainImage"));
        g.waitImage = reinterpret_cast<PFN_xrWaitSwapchainImage>(lookup(g.request, g.instance, "xrWaitSwapchainImage"));
        g.release = reinterpret_cast<PFN_xrReleaseSwapchainImage>(lookup(g.request, g.instance, "xrReleaseSwapchainImage"));
        g.locateViews = reinterpret_cast<PFN_xrLocateViews>(lookup(g.request, g.instance, "xrLocateViews"));
        g.destroyInstance = reinterpret_cast<PFN_xrDestroyInstance>(lookup(g.request, g.instance, "xrDestroyInstance"));
        for (PFN_xrVoidFunction f : {reinterpret_cast<PFN_xrVoidFunction>(g.waitFrame), reinterpret_cast<PFN_xrVoidFunction>(g.endFrame),
                 reinterpret_cast<PFN_xrVoidFunction>(g.createSession), reinterpret_cast<PFN_xrVoidFunction>(g.destroySession),
                 reinterpret_cast<PFN_xrVoidFunction>(g.createSwapchain), reinterpret_cast<PFN_xrVoidFunction>(g.destroySwapchain),
                 reinterpret_cast<PFN_xrVoidFunction>(g.acquire), reinterpret_cast<PFN_xrVoidFunction>(g.waitImage),
                 reinterpret_cast<PFN_xrVoidFunction>(g.release), reinterpret_cast<PFN_xrVoidFunction>(g.locateViews),
                 reinterpret_cast<PFN_xrVoidFunction>(g.destroyInstance)}) {
            ASSERT_TRUE(f != nullptr && f != sentinel());
        }
    }

    void startSession(MaskGame& g, XrStructureType bindingType = XR_TYPE_GRAPHICS_BINDING_D3D11_KHR)
    {
        g.binding.type = bindingType;
        g.binding.device = g.device;
        g.sessionInfo = xrStruct<XrSessionCreateInfo>(XR_TYPE_SESSION_CREATE_INFO);
        g.sessionInfo.next = &g.binding;
        g.sessionInfo.systemId = kSystemId;
        ASSERT_EQ(XR_SUCCESS, g.createSession(g.instance, &g.sessionInfo, &g.session));
        ASSERT_EQ(fakeHandle<XrSession>(srxr_test::kFakeSessionHandle), g.session);
        for (int e = 0; e < 2; ++e) {
            XrSwapchainCreateInfo info = xrStruct<XrSwapchainCreateInfo>(XR_TYPE_SWAPCHAIN_CREATE_INFO);
            info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            info.format = kDxgiR8G8B8A8UnormSrgb;
            info.sampleCount = 1;
            info.width = static_cast<uint32_t>(kEyeWidth);
            info.height = static_cast<uint32_t>(kEyeHeight);
            info.faceCount = 1;
            info.arraySize = 1;
            info.mipCount = 1;
            ASSERT_EQ(XR_SUCCESS, g.createSwapchain(g.session, &info, &g.swapchains[e]));
            ASSERT_EQ(fakeHandle<XrSwapchain>(srxr_test::kFakeSwapchainBase + 1 + e), g.swapchains[e]);
        }
    }

    // Destroys the swapchains, the session and the instance, so the log is complete.
    void endGame(MaskGame& g)
    {
        for (XrSwapchain s : g.swapchains) {
            if (s != XR_NULL_HANDLE) EXPECT_EQ(XR_SUCCESS, g.destroySwapchain(s));
        }
        if (g.session != XR_NULL_HANDLE) EXPECT_EQ(XR_SUCCESS, g.destroySession(g.session));
        EXPECT_EQ(XR_SUCCESS, g.destroyInstance(g.instance));
    }
};

namespace framehook_test
{
// The box rotation by hand: R = Ry(yaw) * Rx(pitch) * Rz(roll), applied to v.
inline srxr::detection::Vec3 rotateYawPitchRollByHand(const float (&ypr)[3], srxr::detection::Vec3 v)
{
    const float k = 3.14159265358979323846f / 180.0f;
    const float cy = std::cos(ypr[0] * k), sy = std::sin(ypr[0] * k);
    const float cp = std::cos(ypr[1] * k), sp = std::sin(ypr[1] * k);
    const float cr = std::cos(ypr[2] * k), sr = std::sin(ypr[2] * k);
    const srxr::detection::Vec3 a{cr * v.x - sr * v.y, sr * v.x + cr * v.y, v.z};  // roll about +Z
    const srxr::detection::Vec3 b{a.x, cp * a.y - sp * a.z, sp * a.y + cp * a.z};   // pitch about +X
    return {cy * b.x + sy * b.z, b.y, -sy * b.x + cy * b.z};                        // yaw about +Y
}
inline srxr::detection::Vec3 inverseRotateYawPitchRollByHand(const float (&ypr)[3], srxr::detection::Vec3 v)
{
    const float k = 3.14159265358979323846f / 180.0f;
    const float cy = std::cos(ypr[0] * k), sy = std::sin(ypr[0] * k);
    const float cp = std::cos(ypr[1] * k), sp = std::sin(ypr[1] * k);
    const float cr = std::cos(ypr[2] * k), sr = std::sin(ypr[2] * k);
    const srxr::detection::Vec3 a{cy * v.x - sy * v.z, v.y, sy * v.x + cy * v.z};
    const srxr::detection::Vec3 b{a.x, cp * a.y + sp * a.z, -sp * a.y + cp * a.z};
    return {cr * b.x + sr * b.y, -sr * b.x + cr * b.y, b.z};
}

inline void applyMat(const float (&m)[16], const float (&p)[4], float (&out)[4])
{
    for (int r = 0; r < 4; ++r) {
        out[r] = 0.0f;
        for (int c = 0; c < 4; ++c) out[r] += m[4 * r + c] * p[c];
    }
}

inline srxr::MaskSettings liveBox(const float (&c)[3], const float (&s)[3], const float (&r)[3], srxr::MaskSettings base)
{
    for (int i = 0; i < 3; ++i) {
        base.boxCenterM[i] = c[i];
        base.boxSizeM[i] = s[i];
        base.boxRotationDeg[i] = r[i];
    }
    return base;
}

inline std::string boxText(const srxr::MaskSettings& b, const char* extra = "")
{
    char text[512];
    std::snprintf(text, sizeof(text), "%sbox_center_m = %.6f, %.6f, %.6f\nbox_size_m = %.6f, %.6f, %.6f\nbox_rotation_deg = %.6f, %.6f, %.6f\n", extra,
        b.boxCenterM[0], b.boxCenterM[1], b.boxCenterM[2], b.boxSizeM[0], b.boxSizeM[1], b.boxSizeM[2], b.boxRotationDeg[0], b.boxRotationDeg[1],
        b.boxRotationDeg[2]);
    return text;
}

// A draw's matrix takes every vertex of the start mesh (anchor reference_space) to the
// clip position of the same corner of the live box, projected for that eye's located
// pose and fov with the start settings' near and far.
inline void expectDrawMapsStartBoxToLiveBox(const srxr_test::FakeRenderer& r, const srxr_test::FakeRendererDraw& d, const XrView& view,
    const srxr::MaskSettings& start, const srxr::MaskSettings& live)
{
    ASSERT_EQ(1u, d.eyeCount);
    const srxr::mask::Mat4 eyeClip = srxr::mask::clipFromMesh(toFov(view.fov), toPose(view.pose), srxr::detection::identityPose(), start.nearM, start.farM);
    for (uint32_t v = 0; v < r.meshVertexCount; ++v) {
        SCOPED_TRACE(testing::Message() << "mesh vertex " << v);
        const srxr::detection::Vec3 p{r.meshPositions[3 * v], r.meshPositions[3 * v + 1], r.meshPositions[3 * v + 2]};
        const srxr::detection::Vec3 local = inverseRotateYawPitchRollByHand(start.boxRotationDeg,
            {p.x - start.boxCenterM[0], p.y - start.boxCenterM[1], p.z - start.boxCenterM[2]});
        const srxr::detection::Vec3 unit{local.x / start.boxSizeM[0], local.y / start.boxSizeM[1], local.z / start.boxSizeM[2]};
        const srxr::detection::Vec3 turned = rotateYawPitchRollByHand(live.boxRotationDeg, {unit.x * live.boxSizeM[0], unit.y * live.boxSizeM[1], unit.z * live.boxSizeM[2]});
        const float corner[4] = {live.boxCenterM[0] + turned.x, live.boxCenterM[1] + turned.y, live.boxCenterM[2] + turned.z, 1.0f};
        const float vertex[4] = {p.x, p.y, p.z, 1.0f};
        float expected[4], got[4];
        applyMat(eyeClip.m, corner, expected);
        applyMat(d.eyes[0].clipFromMesh, vertex, got);
        for (int k = 0; k < 4; ++k) EXPECT_NEAR(expected[k], got[k], 1e-4f * std::max(1.0f, std::fabs(expected[k]))) << "clip " << k;
    }
}

// The draw's matrix is bit for bit the one the layer drew with before live reload: no box
// model multiplied in (LiveMaskBox.h).
inline void expectDrawExactlyUnchanged(const srxr_test::FakeRendererDraw& d, const XrView& view, const srxr::MaskSettings& start)
{
    const srxr::mask::Mat4 expected = srxr::mask::clipFromMesh(toFov(view.fov), toPose(view.pose), srxr::detection::identityPose(), start.nearM, start.farM);
    for (int k = 0; k < 16; ++k) EXPECT_EQ(expected.m[k], d.eyes[0].clipFromMesh[k]) << "element " << k;
}

// A log line written by pollMaskSettings: present `expected` times, or fewer with dropped lines counted.
inline void expectPollLines(size_t count, size_t expected, uint64_t droppedLines, const char* what)
{
    EXPECT_LE(count, expected) << what;
    if (count < expected) EXPECT_GT(droppedLines, 0u) << what << " missing from the log, and no dropped line counted";
}
}  // namespace framehook_test
using namespace framehook_test;

class FrameHookMaskLive : public FrameHookMask
{
protected:
    srxr::MaskSettings startSettings() const
    {
        srxr::MaskSettings s = srxr::defaultMaskSettings();
        s.mode = srxr::LayerMode::Mask;
        return s;
    }

    srxr::FrameHookSettings liveSettings(const srxr::MaskSettings& start)
    {
        srxr::FrameHookSettings settings = maskSettings(srxr::LayerMode::Mask);
        settings.loadMaskSettings = [start]() {
            srxr::MaskSettingsLoad load;
            load.settings = start;
            return load;
        };
        std::shared_ptr<srxr_test::FakeMaskFile> file = m_file;
        settings.maskSettingsFile = [file]() { return srxr_test::fakeMaskSettingsFile(file); };
        settings.maskWatcherThread = false;
        settings.maskReloadLogIntervalNs = 0;
        return settings;
    }

    // Instance, session and two frames (the second masked).
    std::unique_ptr<srxr::FrameHookLayer> liveGame(MaskGame& g, const srxr::MaskSettings& start, srxr::FrameHookSettings* custom = nullptr)
    {
        auto layer = makeActiveLayer(custom != nullptr ? *custom : liveSettings(start));
        startInstance(g);
        if (HasFatalFailure()) return layer;
        startSession(g);
        if (HasFatalFailure()) return layer;
        EXPECT_EQ(0, g.frames(2));
        expectMaskedFrameWentDown(g);
        EXPECT_EQ(srxr::FrameHookLayer::MaskState::On, layer->maskStatus().state);
        return layer;
    }

    // Writes the file, lets the log writer go idle, runs one check.
    void reload(srxr::FrameHookLayer& layer, const std::string& text)
    {
        m_file->write(text, ++m_stamp);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        layer.pollMaskSettings();
    }

    const srxr_test::FakeRendererDraw& lastDraw(int eye) const
    {
        const srxr_test::FakeRenderer& r = srxr_test::fakeRenderer();
        const int index = r.drawCalls - 2 + eye;
        // The fake records the first kMaxRecordedDraws draws; past that, the last recorded one fails the test.
        if (index < 0 || index >= static_cast<int>(srxr_test::kMaxRecordedDraws)) {
            ADD_FAILURE() << "draw " << index << " not recorded by the fake renderer";
            return r.draws[0];
        }
        return r.draws[index];
    }

    void expectStatusBox(const srxr::FrameHookLayer::MaskStatus& st, const srxr::MaskSettings& b)
    {
        for (int i = 0; i < 3; ++i) {
            EXPECT_FLOAT_EQ(b.boxCenterM[i], st.boxCenterM[i]) << "centre " << i;
            EXPECT_FLOAT_EQ(b.boxSizeM[i], st.boxSizeM[i]) << "size " << i;
            EXPECT_FLOAT_EQ(b.boxRotationDeg[i], st.boxRotationDeg[i]) << "rotation " << i;
        }
    }

    std::shared_ptr<srxr_test::FakeMaskFile> m_file = std::make_shared<srxr_test::FakeMaskFile>();
    int64_t m_stamp = 100;
};

namespace framehook_test
{
// A rig.json: the test box (width and switch), the rim on the active wheel (switch), the
// rig's soft edge.
inline std::string rigJson(double boxWidth, bool boxOn, bool rimOn, double softM = 0.02, int steps = 4)
{
    char text[2048];
    std::snprintf(text, sizeof(text),
        "{\n  \"version\": 1,\n  \"active_rig\": \"rig_a\",\n  \"rigs\": [\n    {\n      \"id\": \"rig_a\",\n"
        "      \"active_wheel\": \"wheel_1\",\n      \"active_button_box\": null,\n"
        "      \"edges\": { \"soft_m\": %.3f, \"steps\": %d },\n      \"real_world\": 1.0,\n"
        "      \"masks\": [\n        { \"id\": \"test_box\", \"enabled\": %s, \"shape\": \"box\", \"position_m\": [0.0, -0.35, -0.5],\n"
        "          \"rotation_deg\": [0.0, 0.0, 0.0], \"size_m\": [%.3f, 0.35, 0.4], \"margin_m\": 0.0 }\n      ],\n"
        "      \"wheels\": [\n        { \"id\": \"wheel_1\", \"masks\": [\n"
        "          { \"id\": \"rim\", \"enabled\": %s, \"shape\": \"torus\", \"position_m\": [0.0, -0.3, -0.45],\n"
        "            \"rotation_deg\": [0.0, 70.0, 0.0], \"major_radius_m\": 0.15, \"minor_radius_m\": 0.02,\n"
        "            \"major_segments\": 8, \"minor_segments\": 4, \"margin_m\": 0.01, \"soft_m\": 0.0 } ] }\n      ]\n    }\n  ]\n}\n",
        softM, steps, boxOn ? "true" : "false", boxWidth, rimOn ? "true" : "false");
    return text;
}

constexpr uint32_t kDefaultRigVertices = 5 * 8;    // rigJson's test box at the default soft edge: core and 4 soft rings
constexpr uint32_t kDefaultRigIndices = 5 * 36;
// The built-in default (config/rig.json): the test box hard-edged (soft_m 0, 80b6a6b), the core only.
constexpr uint32_t kBuiltInRigVertices = 8;
constexpr uint32_t kBuiltInRigIndices = 36;
}  // namespace framehook_test
using namespace framehook_test;

class FrameHookMaskRig : public FrameHookMask
{
protected:
    srxr::FrameHookSettings rigSettings(uint32_t liveReloadMs = 250)
    {
        srxr::FrameHookSettings settings = maskSettings(srxr::LayerMode::Mask);
        settings.loadMaskSettings = [liveReloadMs]() {
            srxr::MaskSettingsLoad load = maskLoad(srxr::LayerMode::Mask);
            load.settings.liveReloadMs = liveReloadMs;
            return load;
        };
        std::shared_ptr<srxr_test::FakeRigFile> file = m_rig;
        settings.rigMaskSource = [file]() { return srxr_test::fakeRigMaskSource(file); };
        settings.maskWatcherThread = false;
        settings.maskReloadLogIntervalNs = 0;
        return settings;
    }

    // Instance, session and two frames (the second masked).
    std::unique_ptr<srxr::FrameHookLayer> rigGame(MaskGame& g, const srxr::FrameHookSettings& settings)
    {
        auto layer = makeActiveLayer(settings);
        startInstance(g);
        if (HasFatalFailure()) return layer;
        startSession(g);
        if (HasFatalFailure()) return layer;
        EXPECT_EQ(0, g.frames(2));
        expectMaskedFrameWentDown(g);
        EXPECT_EQ(srxr::FrameHookLayer::MaskState::On, layer->maskStatus().state);
        return layer;
    }

    void change(srxr::FrameHookLayer& layer, const std::string& text)
    {
        m_rig->write(text, ++m_stamp);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        layer.pollRigMasks();
    }

    std::shared_ptr<srxr_test::FakeRigFile> m_rig = std::make_shared<srxr_test::FakeRigFile>();
    int64_t m_stamp = 100;
};

namespace framehook_test
{
// A head: yaw, pitch, roll in degrees and the point midway between the eyes.
struct Head {
    float ypr[3];
    srxr::detection::Vec3 position;
};
const Head kHeadA = {{40.0f, -20.0f, 10.0f}, {0.30f, 1.20f, -0.40f}};
const Head kHeadB = {{-75.0f, 25.0f, -15.0f}, {-0.50f, 0.10f, 0.80f}};
const Head kHeadC = {{160.0f, 5.0f, 30.0f}, {1.10f, -0.20f, 0.25f}};

// The runtime locates the eyes of this head, 64 mm apart, from the next frame on.
inline void setHead(const Head& head)
{
    const srxr::detection::Quat q = srxr::mask::fromYawPitchRollDeg(head.ypr[0], head.ypr[1], head.ypr[2]);
    for (int e = 0; e < 2; ++e) {
        const srxr::detection::Vec3 offset = rotateYawPitchRollByHand(head.ypr, {e == 0 ? -0.032f : 0.032f, 0.0f, 0.0f});
        XrPosef& pose = fakeNext().viewPose[e];
        pose.orientation = {q.x, q.y, q.z, q.w};
        pose.position = {head.position.x + offset.x, head.position.y + offset.y, head.position.z + offset.z};
    }
}

// The draw takes every vertex of the start mesh to the clip position of the same corner
// of the live box, placed at the anchor: head's position and yaw, no pitch or roll.
inline void expectDrawAnchoredAt(const Head& head, const srxr_test::FakeRendererDraw& d, const XrView& view, const srxr::MaskSettings& start,
    const srxr::MaskSettings& live)
{
    const srxr_test::FakeRenderer& r = srxr_test::fakeRenderer();
    ASSERT_EQ(1u, d.eyeCount);
    ASSERT_GT(r.meshVertexCount, 0u);
    const float yawOnly[3] = {head.ypr[0], 0.0f, 0.0f};
    const srxr::mask::Mat4 eyeClip = srxr::mask::clipFromMesh(toFov(view.fov), toPose(view.pose), srxr::detection::identityPose(), start.nearM, start.farM);
    for (uint32_t v = 0; v < r.meshVertexCount; ++v) {
        SCOPED_TRACE(testing::Message() << "mesh vertex " << v);
        const srxr::detection::Vec3 p{r.meshPositions[3 * v], r.meshPositions[3 * v + 1], r.meshPositions[3 * v + 2]};
        const srxr::detection::Vec3 local = inverseRotateYawPitchRollByHand(start.boxRotationDeg,
            {p.x - start.boxCenterM[0], p.y - start.boxCenterM[1], p.z - start.boxCenterM[2]});
        const srxr::detection::Vec3 turned = rotateYawPitchRollByHand(live.boxRotationDeg,
            {local.x / start.boxSizeM[0] * live.boxSizeM[0], local.y / start.boxSizeM[1] * live.boxSizeM[1], local.z / start.boxSizeM[2] * live.boxSizeM[2]});
        const srxr::detection::Vec3 placed = rotateYawPitchRollByHand(yawOnly,
            {live.boxCenterM[0] + turned.x, live.boxCenterM[1] + turned.y, live.boxCenterM[2] + turned.z});
        const float corner[4] = {head.position.x + placed.x, head.position.y + placed.y, head.position.z + placed.z, 1.0f};
        const float vertex[4] = {p.x, p.y, p.z, 1.0f};
        float expected[4], got[4];
        applyMat(eyeClip.m, corner, expected);
        applyMat(d.eyes[0].clipFromMesh, vertex, got);
        for (int k = 0; k < 4; ++k) EXPECT_NEAR(expected[k], got[k], 1e-4f * std::max(1.0f, std::fabs(expected[k]))) << "clip " << k;
    }
}
}  // namespace framehook_test
using namespace framehook_test;

namespace framehook_test
{
// rigJson hard-edged: the box (cabin) is a core of 8 vertices and 36 indices, the rim
// (wheel) a 8 x 4 torus of 32 and 192 (MaskGeometry.h).
constexpr uint32_t kBoxVertices = 8;
constexpr uint32_t kBoxIndices = 36;
constexpr uint32_t kRimVertices = 8 * 4;
constexpr uint32_t kRimIndices = 6 * 8 * 4;

inline std::string hardRig(bool boxOn = true, bool rimOn = true) { return rigJson(0.6, boxOn, rimOn, 0.0, 1); }

// mask-switches.cfg as the launcher writes it; the test changes text and stamp.
struct FakeSwitches {
    std::mutex mutex;
    std::optional<std::string> text;  // nullopt: no file
    int64_t stamp = 1;
};
}  // namespace framehook_test
using namespace framehook_test;

class FrameHookMaskRigSwitches : public FrameHookMaskRig
{
protected:
    srxr::FrameHookSettings switchSettings()
    {
        srxr::FrameHookSettings settings = rigSettings();
        std::shared_ptr<FakeSwitches> file = m_switches;
        settings.maskSwitchesFile = [file]() {
            srxr::MaskSwitchesFile f;
            f.pathForLog = "fake/mask-switches.cfg";
            f.stamp = [file]() -> std::optional<srxr::FileStamp> {
                std::lock_guard<std::mutex> lock(file->mutex);
                if (!file->text) return std::nullopt;
                return srxr::FileStamp{file->stamp, static_cast<uint64_t>(file->text->size())};
            };
            f.read = [file]() {
                std::lock_guard<std::mutex> lock(file->mutex);
                srxr::MaskSwitchesRead read;
                if (!file->text) {
                    read.status = srxr::MaskSwitchesRead::Status::Missing;
                } else {
                    read.status = srxr::MaskSwitchesRead::Status::Ok;
                    read.text = *file->text;
                }
                return read;
            };
            return f;
        };
        settings.maskSwitchPollMs = 250;
        settings.maskSwitchThread = false;
        return settings;
    }

    void writeSwitches(const std::string& text)
    {
        std::lock_guard<std::mutex> lock(m_switches->mutex);
        m_switches->text = text;
        ++m_switches->stamp;
    }

    // The launcher switches; the switch watcher's check, then the rig watcher's.
    void flip(srxr::FrameHookLayer& layer, const std::string& text)
    {
        writeSwitches(text);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        layer.pollMaskSwitches();
        layer.pollRigMasks();
    }

    std::shared_ptr<FakeSwitches> m_switches = std::make_shared<FakeSwitches>();
};

class FrameHookMaskRigRecenter : public FrameHookMaskRigSwitches
{
protected:
    srxr::FrameHookSettings recenterRigSettings()
    {
        srxr::FrameHookSettings settings = switchSettings();
        std::shared_ptr<srxr_test::FakeMaskFile> file = m_request;
        settings.recenterFile = [file]() {
            srxr::RecenterFile f;
            f.pathForLog = "fake/recenter.request";
            f.stamp = srxr_test::fakeMaskSettingsFile(file).stat;
            return f;
        };
        settings.recenterPollMs = 250;
        settings.recenterThread = false;
        return settings;
    }

    void request(srxr::FrameHookLayer& layer)
    {
        m_request->write("request", ++m_requestStamp);
        layer.pollRecenter();
    }

    const srxr_test::FakeRendererDraw& lastDraw(int eye) const
    {
        const srxr_test::FakeRenderer& r = srxr_test::fakeRenderer();
        const int index = r.drawCalls - 2 + eye;
        if (index < 0 || index >= static_cast<int>(srxr_test::kMaxRecordedDraws)) {
            ADD_FAILURE() << "draw " << index << " not recorded by the fake renderer";
            return r.draws[0];
        }
        return r.draws[index];
    }

    // Every vertex of the session's mesh (rig space) drawn at the head's position, turned
    // by its yaw only; without a head, where it is (the reference space's origin).
    void expectRigAt(const Head* head, const MaskGame& g)
    {
        const srxr_test::FakeRenderer& r = srxr_test::fakeRenderer();
        ASSERT_GT(r.meshVertexCount, 0u);
        for (int e = 0; e < 2; ++e) {
            SCOPED_TRACE(testing::Message() << "eye " << e);
            const srxr_test::FakeRendererDraw& d = lastDraw(e);
            ASSERT_EQ(1u, d.eyeCount);
            const srxr::mask::Mat4 eyeClip = srxr::mask::clipFromMesh(toFov(g.views[e].fov), toPose(g.views[e].pose), srxr::detection::identityPose(),
                maskLoad(srxr::LayerMode::Mask).settings.nearM, maskLoad(srxr::LayerMode::Mask).settings.farM);
            for (uint32_t v = 0; v < r.meshVertexCount; ++v) {
                SCOPED_TRACE(testing::Message() << "mesh vertex " << v);
                const srxr::detection::Vec3 p{r.meshPositions[3 * v], r.meshPositions[3 * v + 1], r.meshPositions[3 * v + 2]};
                srxr::detection::Vec3 placed = p;
                if (head != nullptr) {
                    const float yawOnly[3] = {head->ypr[0], 0.0f, 0.0f};
                    const srxr::detection::Vec3 turned = rotateYawPitchRollByHand(yawOnly, p);
                    placed = {head->position.x + turned.x, head->position.y + turned.y, head->position.z + turned.z};
                }
                const float world[4] = {placed.x, placed.y, placed.z, 1.0f};
                const float vertex[4] = {p.x, p.y, p.z, 1.0f};
                float expected[4], got[4];
                applyMat(eyeClip.m, world, expected);
                applyMat(d.eyes[0].clipFromMesh, vertex, got);
                for (int k = 0; k < 4; ++k) EXPECT_NEAR(expected[k], got[k], 1e-4f * std::max(1.0f, std::fabs(expected[k]))) << "clip " << k;
            }
        }
    }

    std::shared_ptr<srxr_test::FakeMaskFile> m_request = std::make_shared<srxr_test::FakeMaskFile>();
    int64_t m_requestStamp = 1000;
};
