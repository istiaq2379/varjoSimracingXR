// FrameHook masking (M3 "First hole in iRacing", build step 3, IT-03; SR-01, SR-07,
// SR-11, SR-14; IF-01, IF-02). Mode mask only: in modes passthrough and off none of
// these hooks is handed out, and the layer behaves exactly as in M2.
//
// Route: alpha in the game frame (pipeline.json "alpha_in_game_frame", the plan's first
// route to try). The masks (LayerMasks.h; M4: rig.json's, live, through RigMasks.h, or
// the M3 test box when there is no config folder) are cut into the game's own swapchain
// images as one mesh: alpha 1 - real_world inside each, ramping to 1 across its soft
// rings, colour untouched; the frame goes to the runtime with
// XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND and the projection layer flagged
// BLEND_TEXTURE_SOURCE_ALPHA | UNPREMULTIPLIED_ALPHA, so the compositor shows the
// passthrough camera where alpha is 0 and the game where it is 1.
//
// When to draw. The spec gives the application exclusive access to a swapchain image
// only between xrWaitSwapchainImage and xrReleaseSwapchainImage; after the release the
// runtime may already be reading it, so writing to it from xrEndFrame is not allowed.
// So the layer draws inside xrReleaseSwapchainImage, before passing the call down, on
// the game's immediate context: D3D11 orders the draw after the game's own rendering of
// the image. What the release doesn't say is which eye (or eyes) the image holds and
// where: that is only in the projection layer the game submits at xrEndFrame. The layer
// learns that layout from each xrEndFrame and uses it for the next frame's releases.
// The first frame of a session therefore goes unmasked, and so does any frame whose
// layout differs from the one the layer drew with; xrEndFrame checks that both eyes
// were drawn this frame with exactly the submitted swapchain, array index and
// rectangle, and only then submits the masked copy.
//
// Which image. xrAcquireSwapchainImage and xrWaitSwapchainImage are hooked too: the
// mask goes only into the oldest acquired image, and only once it was waited (before
// the wait the runtime may still own it). The image leaves the layer's ring only after
// the downstream release succeeded; a failed release marks the swapchain lost, drops
// what was drawn for its eyes, and masking falls back.
//
// Which views. xrLocateViews is hooked: its latest stereo result in this frame, in the
// space of the previous frame's projection layer, is the pose and field of view the
// game rendered with; locates in another space are ignored. xrEndFrame compares them
// with the views the game submits; a difference beyond pose_match_mm or pose_match_deg
// (MaskSettings) is counted as "pose mismatch" in the mask summary line, the sign of a
// game that locates the next frame's views before it releases this frame's image.
//
// Locking. The mask lock is held through a draw (on the game's render thread, inside
// the release). Acquire, wait and release take it (same thread; the ring must see
// every call). xrLocateViews, xrEndFrame and the summary only try it: a miss leaves
// the frame unmasked (or defers the summary) and counts a lock miss. The frame serial
// advances outside the lock, so a missed xrEndFrame never lets an old draw count.
//
// Recenter and the rig's centre are in FrameHookSpaces.cpp. A request from the launcher
// (RecenterWatcher.h) only raises a counter; the first eye released in a frame sees it and
// puts the rig's centre at the head pose of the views this frame is drawn with. The anchor
// never changes between the two eyes of a frame. The mask switches (FrameHookLayer::maskSwitches) don't touch the test
// box: it belongs to no group.
//
// Errors (SR-11): anything that stops the mask from being right turns masking off for
// the rest of the session with the cause logged once (and shown in every mask summary
// line): no D3D11 graphics binding, ALPHA_BLEND not offered, the renderer failing to
// start or to draw, a projection swapchain the renderer can't draw into, a failed
// release, or the runtime refusing a masked frame (VALIDATION_FAILURE,
// ENVIRONMENT_BLEND_MODE_UNSUPPORTED or LAYER_INVALID, and the game's own frame then
// succeeding; see FrameHookLayer::endFrame). The game's frame then passes through
// unchanged, and the game's calls always get the downstream result. Frames that only
// can't be masked (UnmaskedReason in FrameHookLayer.h) go down unchanged, with the
// reason in the summary line, and masking stays on.

#include "FrameHookMasking.h"
#include "CallNext.h"
#include "Counters.h"
#include "Profiler.h"

#include "ConfigStore.h"
#include "MaskSettingsWatcher.h"
#include "RigMasks.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <exception>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#ifndef XR_USE_GRAPHICS_API_D3D11
#define XR_USE_GRAPHICS_API_D3D11
#endif
#ifndef XR_USE_GRAPHICS_API_D3D12
#define XR_USE_GRAPHICS_API_D3D12
#endif
#include <openxr/openxr_platform.h>
#endif

namespace srxr
{
namespace
{
// The D3D11 and D3D12 structs, mirrored so this file compiles without D3D headers on any
// platform. On Windows they are checked against the real ones.
struct GraphicsBindingD3D11 {
    XrStructureType type;
    const void* next;
    void* device;  // ID3D11Device*
};
struct GraphicsBindingD3D12 {
    XrStructureType type;
    const void* next;
    void* device;  // ID3D12Device*
    void* queue;   // ID3D12CommandQueue*
};
struct SwapchainImage {  // the same for both
    XrStructureType type;
    void* next;
    void* texture;  // ID3D11Texture2D* or ID3D12Resource*
};
#if defined(_WIN32)
static_assert(sizeof(GraphicsBindingD3D11) == sizeof(XrGraphicsBindingD3D11KHR) &&
                  offsetof(GraphicsBindingD3D11, device) == offsetof(XrGraphicsBindingD3D11KHR, device),
    "GraphicsBindingD3D11 must mirror XrGraphicsBindingD3D11KHR");
static_assert(sizeof(GraphicsBindingD3D12) == sizeof(XrGraphicsBindingD3D12KHR) &&
                  offsetof(GraphicsBindingD3D12, device) == offsetof(XrGraphicsBindingD3D12KHR, device) &&
                  offsetof(GraphicsBindingD3D12, queue) == offsetof(XrGraphicsBindingD3D12KHR, queue),
    "GraphicsBindingD3D12 must mirror XrGraphicsBindingD3D12KHR");
static_assert(sizeof(SwapchainImage) == sizeof(XrSwapchainImageD3D11KHR) &&
                  offsetof(SwapchainImage, texture) == offsetof(XrSwapchainImageD3D11KHR, texture) &&
                  sizeof(SwapchainImage) == sizeof(XrSwapchainImageD3D12KHR) &&
                  offsetof(SwapchainImage, texture) == offsetof(XrSwapchainImageD3D12KHR, texture),
    "SwapchainImage must mirror XrSwapchainImageD3D11KHR and XrSwapchainImageD3D12KHR");
#endif

template <typename Handle>
uint64_t handleKey(Handle handle)
{
    uint64_t key = 0;
    static_assert(sizeof(Handle) <= sizeof(key), "handles fit 64 bits");
    std::memcpy(&key, &handle, sizeof(handle));
    return key;
}

bool sameRect(const XrRect2Di& a, const XrRect2Di& b)
{
    return a.offset.x == b.offset.x && a.offset.y == b.offset.y && a.extent.width == b.extent.width && a.extent.height == b.extent.height;
}

const char* stateName(FrameHookLayer::MaskState state)
{
    switch (state) {
    case FrameHookLayer::MaskState::Inactive:
        return "inactive";
    case FrameHookLayer::MaskState::Armed:
        return "armed";
    case FrameHookLayer::MaskState::On:
        return "on";
    case FrameHookLayer::MaskState::FellBack:
        return "off (fell back)";
    }
    return "?";
}

void noteCaught(FrameHookLayer::EntryPoint where) noexcept
{
    try {
        activeLayer().noteCaughtException(where);
    } catch (...) {
    }
}

// The functions handed to the game in mode mask. As in FrameHookLayer.cpp, the methods
// keep their own work from throwing past a downstream call; these are the last guard.
XrResult XRAPI_CALL hookCreateSession(XrInstance instance, const XrSessionCreateInfo* createInfo, XrSession* session)
{
    SRXR_ZONE("xrCreateSession");
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::CreateSession);
    try {
        return activeLayer().createSession(instance, createInfo, session);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::CreateSession);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookDestroySession(XrSession session)
{
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::DestroySession);
    try {
        return activeLayer().destroySession(session);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::DestroySession);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookCreateSwapchain(XrSession session, const XrSwapchainCreateInfo* createInfo, XrSwapchain* swapchain)
{
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::CreateSwapchain);
    try {
        return activeLayer().createSwapchain(session, createInfo, swapchain);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::CreateSwapchain);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookDestroySwapchain(XrSwapchain swapchain)
{
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::DestroySwapchain);
    try {
        return activeLayer().destroySwapchain(swapchain);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::DestroySwapchain);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookAcquireSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo* acquireInfo, uint32_t* index)
{
    SRXR_ZONE("xrAcquireSwapchainImage");
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::AcquireSwapchainImage);
    try {
        return activeLayer().acquireSwapchainImage(swapchain, acquireInfo, index);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::AcquireSwapchainImage);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookWaitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo* waitInfo)
{
    SRXR_ZONE("xrWaitSwapchainImage");
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::WaitSwapchainImage);
    try {
        return activeLayer().waitSwapchainImage(swapchain, waitInfo);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::WaitSwapchainImage);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookReleaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo* releaseInfo)
{
    SRXR_ZONE("xrReleaseSwapchainImage");
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::ReleaseSwapchainImage);
    try {
        return activeLayer().releaseSwapchainImage(swapchain, releaseInfo);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::ReleaseSwapchainImage);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookLocateViews(XrSession session, const XrViewLocateInfo* viewLocateInfo, XrViewState* viewState, uint32_t viewCapacityInput,
    uint32_t* viewCountOutput, XrView* views)
{
    SRXR_ZONE("xrLocateViews");
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::LocateViews);
    try {
        return activeLayer().locateViews(session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::LocateViews);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

template <typename Pfn>
Pfn resolveMask(PFN_xrGetInstanceProcAddr next, XrInstance instance, const char* name)
{
    PFN_xrVoidFunction function = nullptr;
    if (XR_FAILED(next(instance, name, &function))) {
        return nullptr;
    }
    return reinterpret_cast<Pfn>(function);
}
}  // namespace

GameGraphics gameGraphicsOf(const XrSessionCreateInfo& createInfo) noexcept
{
    GameGraphics out;
    for (auto* item = static_cast<const XrBaseInStructure*>(createInfo.next); item != nullptr; item = item->next) {
        if (item->type == XR_TYPE_GRAPHICS_BINDING_D3D11_KHR) {
            out.device = reinterpret_cast<const GraphicsBindingD3D11*>(item)->device;
            return out;
        }
        if (item->type == XR_TYPE_GRAPHICS_BINDING_D3D12_KHR) {
            const auto* const binding = reinterpret_cast<const GraphicsBindingD3D12*>(item);
            out.device = binding->device;
            out.queue = binding->queue;
            out.d3d12 = true;
            return out;
        }
        if (item->type == XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR || item->type == XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR) {
            out.otherBinding = static_cast<int>(item->type);
        }
    }
    return out;
}

// --- Setup ------------------------------------------------------------------------------

void FrameHookLayer::clearMaskHooks() noexcept
{
    m_mode.store(LayerMode::PassThrough, std::memory_order_release);
    m_nextCreateSession.store(nullptr, std::memory_order_release);
    m_nextDestroySession.store(nullptr, std::memory_order_release);
    m_nextCreateSwapchain.store(nullptr, std::memory_order_release);
    m_nextDestroySwapchain.store(nullptr, std::memory_order_release);
    m_nextEnumerateSwapchainImages.store(nullptr, std::memory_order_release);
    m_nextAcquireSwapchainImage.store(nullptr, std::memory_order_release);
    m_nextWaitSwapchainImage.store(nullptr, std::memory_order_release);
    m_nextReleaseSwapchainImage.store(nullptr, std::memory_order_release);
    m_nextLocateViews.store(nullptr, std::memory_order_release);
    m_nextEnumerateEnvironmentBlendModes.store(nullptr, std::memory_order_release);
    clearSpaceHooks();
}

LayerMode FrameHookLayer::configureMasking(PFN_xrGetInstanceProcAddr next, XrInstance instance) noexcept
{
    clearMaskHooks();
    stopMaskWatcher();  // none runs here (teardown and stepAside join it); kept for safety
    std::snprintf(m_noMasksReason, sizeof(m_noMasksReason), "Masking is set to off.");
    try {
        if (!m_settings.loadMaskSettings) {
            return LayerMode::PassThrough;  // no settings source (unit tests): M2's behaviour, no log lines
        }
        const MaskSettingsLoad load = m_settings.loadMaskSettings();
        for (const std::string& line : load.logLines) {
            m_log.writeOutsideFrame("%s", line.c_str());
        }
        m_maskSettings = load.settings;
        if (load.settings.mode == LayerMode::Off) {
            return LayerMode::Off;
        }
        if (load.settings.mode == LayerMode::PassThrough) {
            m_log.writeOutsideFrame("Mode passthrough: frames are timed and pass through unchanged; set mode = mask to cut the test box");
            return LayerMode::PassThrough;
        }

        // Mode mask only (MaskStatus::boxPublishes stays 0 in the other modes): the masks and
        // their mesh, and for the test box its start box, before any hook or watcher can
        // read or write either.
        prepareMasks();
        m_nextCreateSession.store(resolveMask<PFN_xrCreateSession>(next, instance, "xrCreateSession"));
        m_nextDestroySession.store(resolveMask<PFN_xrDestroySession>(next, instance, "xrDestroySession"));
        m_nextCreateSwapchain.store(resolveMask<PFN_xrCreateSwapchain>(next, instance, "xrCreateSwapchain"));
        m_nextDestroySwapchain.store(resolveMask<PFN_xrDestroySwapchain>(next, instance, "xrDestroySwapchain"));
        m_nextEnumerateSwapchainImages.store(resolveMask<PFN_xrEnumerateSwapchainImages>(next, instance, "xrEnumerateSwapchainImages"));
        m_nextAcquireSwapchainImage.store(resolveMask<PFN_xrAcquireSwapchainImage>(next, instance, "xrAcquireSwapchainImage"));
        m_nextWaitSwapchainImage.store(resolveMask<PFN_xrWaitSwapchainImage>(next, instance, "xrWaitSwapchainImage"));
        m_nextReleaseSwapchainImage.store(resolveMask<PFN_xrReleaseSwapchainImage>(next, instance, "xrReleaseSwapchainImage"));
        m_nextLocateViews.store(resolveMask<PFN_xrLocateViews>(next, instance, "xrLocateViews"));
        m_nextEnumerateEnvironmentBlendModes.store(
            resolveMask<PFN_xrEnumerateEnvironmentBlendModes>(next, instance, "xrEnumerateEnvironmentBlendModes"));
        const char* missing = nullptr;
        if (m_nextCreateSession.load() == nullptr) {
            missing = "xrCreateSession";
        } else if (m_nextDestroySession.load() == nullptr) {
            missing = "xrDestroySession";
        } else if (m_nextCreateSwapchain.load() == nullptr) {
            missing = "xrCreateSwapchain";
        } else if (m_nextDestroySwapchain.load() == nullptr) {
            missing = "xrDestroySwapchain";
        } else if (m_nextEnumerateSwapchainImages.load() == nullptr) {
            missing = "xrEnumerateSwapchainImages";
        } else if (m_nextAcquireSwapchainImage.load() == nullptr) {
            missing = "xrAcquireSwapchainImage";
        } else if (m_nextWaitSwapchainImage.load() == nullptr) {
            missing = "xrWaitSwapchainImage";
        } else if (m_nextReleaseSwapchainImage.load() == nullptr) {
            missing = "xrReleaseSwapchainImage";
        } else if (m_nextLocateViews.load() == nullptr) {
            missing = "xrLocateViews";
        } else if (m_nextEnumerateEnvironmentBlendModes.load() == nullptr) {
            missing = "xrEnumerateEnvironmentBlendModes";
        }
        if (missing != nullptr) {
            clearMaskHooks();
            m_log.writeOutsideFrame("Masking unavailable: %s not found downstream; frames pass through unchanged", missing);
            std::snprintf(m_noMasksReason, sizeof(m_noMasksReason), "Masking can't start in this game: the headset software has no %s.", missing);
            return LayerMode::PassThrough;
        }
        m_handFunctions = {};
        if (m_handTracking) {
            m_handFunctions.create = resolveMask<PFN_xrCreateHandTrackerEXT>(next, instance, "xrCreateHandTrackerEXT");
            m_handFunctions.destroy = resolveMask<PFN_xrDestroyHandTrackerEXT>(next, instance, "xrDestroyHandTrackerEXT");
            m_handFunctions.locate = resolveMask<PFN_xrLocateHandJointsEXT>(next, instance, "xrLocateHandJointsEXT");
        }
        if (!m_settings.makeMaskRenderer) {
            clearMaskHooks();
            m_log.writeOutsideFrame("Masking unavailable: no mask renderer in this build; frames pass through unchanged");
            std::snprintf(m_noMasksReason, sizeof(m_noMasksReason), "Masking can't start in this game: this build has no mask renderer.");
            return LayerMode::PassThrough;
        }
        m_log.writeOutsideFrame(
            "Mode mask: also hooking xrCreateSession, xrDestroySession, xrCreateSwapchain, xrDestroySwapchain, xrAcquireSwapchainImage, "
            "xrWaitSwapchainImage, xrReleaseSwapchainImage and xrLocateViews; masking starts with a D3D11 or D3D12 session, from its second frame");
        if (m_settings.makeWheelShareOs && !m_wheel) {
            panel::PanelError error;
            m_wheelOs = m_settings.makeWheelShareOs(error);
            if (m_wheelOs) {
                m_wheel = std::make_unique<wheel::WheelShareReader>(*m_wheelOs, m_settings.wheelLookupIntervalNs);
            } else {
                m_log.writeOutsideFrame("The wheel's masks stay straight: %s", error.text);
            }
        }
        startMaskWatcher();  // never throws out: a watcher that can't start leaves the start box
        m_mode.store(LayerMode::Mask, std::memory_order_release);
        return LayerMode::Mask;
    } catch (...) {
        clearMaskHooks();
        std::snprintf(m_noMasksReason, sizeof(m_noMasksReason), "Masking can't start in this game: setting it up failed.");
        noteCaughtException(EntryPoint::CreateApiLayerInstance);
        try {
            m_log.writeOutsideFrame("Mask settings failed with an exception; mode passthrough, frames pass through unchanged");
        } catch (...) {
        }
        return LayerMode::PassThrough;
    }
}

void FrameHookLayer::prepareMasks()
{
    m_rigMasks = false;
    m_rigReader.reset();
    m_rigStartStamp.reset();
    m_rigStartMasks.clear();
    std::vector<LayerMask> masks;
    if (m_settings.rigMaskSource) {
        const RigMaskSource source = m_settings.rigMaskSource();
        if (!source.available) {
            m_log.writeOutsideFrame("Masks: no config folder (%s); the M3 test box from the mask settings is used instead of rig.json", source.why.c_str());
        } else {
            m_log.writeOutsideFrame("Masks from rig.json: config folder %s", config::pathToUtf8(source.folder).c_str());
            m_rigStartStamp = source.stat ? source.stat() : std::nullopt;
            auto reader = std::make_unique<RigMaskReader>(source);
            RigMaskLoad load = reader->loadFromSource();
            for (const std::string& line : load.logLines) {
                m_log.writeOutsideFrame("%s", line.c_str());
            }
            if (load.usable) {
                masks = std::move(load.masks);
                m_rigStartOutline = load.outline;
                m_rigStartHands = load.hands;
                m_rigStartLight = load.light;
                m_rigMasks = true;
                m_rigReader = std::move(reader);
                m_log.writeOutsideFrame("Masks from rig.json (%s): test-mask.cfg's box_center_m, box_size_m and box_rotation_deg are ignored, so the "
                                        "launcher's Test mask sliders don't move them; box_anchor, near_m, far_m, force_alpha_one, pose_match_* and "
                                        "live_reload_ms still apply",
                    config::toString(load.source));
            } else {
                m_log.writeOutsideFrame("Masks: rig.json gave no usable rig (%s); the M3 test box from the mask settings is used",
                    load.error.empty() ? "no active rig" : load.error.c_str());
            }
        }
    }
    const MaskMeshLimits limits;
    if (m_rigMasks) {
        m_meshStore->reserve(limits.maxVertices, limits.maxIndices);  // later meshes from the watcher fit without allocating
        m_rigStartMasks = masks;  // built with every switch on; applyStartMaskSwitches follows once they are read
    } else {
        masks = layerMasksFromSettings(m_maskSettings);
        m_liveBox.publish(maskBoxValues(m_maskSettings, m_maskSettings));
    }
    detection::Mesh mesh;
    std::vector<float> alphas;
    std::vector<std::string> lines;
    MaskMeshCounts counts = buildLayerMesh(masks, limits, mesh, alphas, lines, m_rigMasks ? "Rig masks" : "Test box mask");
    if (m_rigMasks) {
        counts.hands = m_rigStartHands;
        counts.light = m_rigStartLight;
    }
    for (const std::string& line : lines) {
        m_log.writeOutsideFrame("%s", line.c_str());
    }
    m_meshStore->publish(mesh, alphas, counts);
}

void FrameHookLayer::startMaskWatcher()
{
    try {
        if (m_rigMasks) {
            if (!m_rigReader) {
                return;
            }
            if (m_maskSettings.liveReloadMs == 0) {
                m_log.writeOutsideFrame("Live rig.json off (live_reload_ms = 0): the masks stay as read now until the game restarts");
                return;
            }
            const std::string path = m_rigReader->source().pathForLog;
            auto watcher = std::make_unique<RigMaskWatcher>(std::move(m_rigReader), m_rigStartStamp, *m_meshStore, MaskMeshLimits{},
                m_settings.maskReloadLogIntervalNs);
            watcher->setMaskSwitches([this]() { return m_maskSwitches.load(std::memory_order_acquire); }, m_rigStartMasks, 0u, m_rigStartOutline,
                m_rigStartHands, m_rigStartLight);
            watcher->setPeriod(m_maskSettings.liveReloadMs, m_settings.menuRigCheckMs, [this]() { return m_menuShown.load(std::memory_order_relaxed); },
                m_settings.buttonCheckMs);
            if (m_settings.makeWheelShareOs) {
                // A reader of the watcher's own: m_wheel belongs to the frame path.
                struct Buttons {
                    std::unique_ptr<wheel::WheelShareOs> os;
                    std::optional<wheel::WheelShareReader> reader;
                };
                const auto buttons = std::make_shared<Buttons>();
                panel::PanelError why;
                buttons->os = m_settings.makeWheelShareOs(why);
                if (buttons->os) {
                    buttons->reader.emplace(*buttons->os, m_settings.wheelLookupIntervalNs);
                    watcher->setButtons([buttons, clock = m_clock]() { return buttons->reader->buttons(clock()); });
                } else {
                    m_log.writeOutsideFrame("No button lights a mask: %s", why.text);
                }
            }
            if (m_settings.maskWatcherThread) {
                if (!m_settings.pinModule()) {
                    m_log.writeOutsideFrame("Live rig.json off (the layer's DLL can't be kept loaded, so the watcher thread is not started); the masks stay as read now");
                    return;
                }
                const ClockNs clock = m_clock;
                std::string error;
                if (!watcher->start([clock]() { return clock(); },
                        [this](const std::string& line) { m_log.writeOutsideFrame("%s", line.c_str()); }, error)) {
                    m_log.writeOutsideFrame("Live rig.json unavailable (the watcher thread did not start: %s); the masks stay as read now", error.c_str());
                    return;
                }
            }
            m_log.writeOutsideFrame("Live rig.json on: %s is checked every %u ms; a change is applied without a game restart", path.c_str(),
                m_maskSettings.liveReloadMs);
            if (m_settings.menuRigCheckMs > 0 && m_settings.menuRigCheckMs < m_maskSettings.liveReloadMs) {
                m_log.writeOutsideFrame("Live rig.json: every %u ms while the headset menu is shown", m_settings.menuRigCheckMs);
            }
            std::lock_guard<std::mutex> lock(m_watcherMutex);
            m_rigWatcher = std::move(watcher);
            return;
        }
        if (!m_settings.maskSettingsFile) {
            return;  // no live reload source (unit tests unless they set one)
        }
        if (m_maskSettings.liveReloadMs == 0) {
            m_log.writeOutsideFrame("Live box off (live_reload_ms = 0): the box stays as read now until the game restarts");
            return;
        }
        auto watcher = std::make_unique<MaskSettingsWatcher>(m_settings.maskSettingsFile(), m_maskSettings, m_liveBox, m_settings.maskReloadLogIntervalNs);
        if (m_settings.maskWatcherThread) {
            if (!m_settings.pinModule()) {
                m_log.writeOutsideFrame("Live box off (the layer's DLL can't be kept loaded, so the watcher thread is not started); the box stays as read now");
                return;
            }
            const ClockNs clock = m_clock;
            std::string error;
            if (!watcher->start(m_maskSettings.liveReloadMs, [clock]() { return clock(); },
                    [this](const std::string& line) { m_log.writeOutsideFrame("%s", line.c_str()); }, error)) {
                m_log.writeOutsideFrame("Live box unavailable (the watcher thread did not start: %s); the box stays as read now", error.c_str());
                return;
            }
        }
        m_log.writeOutsideFrame("Live box on: box_center_m, box_size_m and box_rotation_deg follow the settings file, checked every %u ms; "
                                "the other keys need a game restart",
            m_maskSettings.liveReloadMs);
        std::lock_guard<std::mutex> lock(m_watcherMutex);
        m_watcher = std::move(watcher);
    } catch (...) {
        noteCaughtException(EntryPoint::CreateApiLayerInstance);
        try {
            m_log.writeOutsideFrame("Live box unavailable (setting up the watcher failed with an exception); the box stays as read now");
        } catch (...) {
        }
    }
}

void FrameHookLayer::stopMaskWatcher() noexcept
{
    std::unique_ptr<MaskSettingsWatcher> watcher;
    std::unique_ptr<RigMaskWatcher> rigWatcher;
    try {
        std::lock_guard<std::mutex> lock(m_watcherMutex);
        watcher = std::move(m_watcher);
        rigWatcher = std::move(m_rigWatcher);
    } catch (...) {
        // Locking failed: nothing to take. The watchers' own destructors still join them.
    }
    if (watcher) {
        watcher->stop();  // wakes and joins the thread outside m_watcherMutex
    }
    if (rigWatcher) {
        rigWatcher->stop();
    }
}

void FrameHookLayer::applyStartMaskSwitches() noexcept
{
    try {
        if (m_mode.load(std::memory_order_acquire) != LayerMode::Mask || !m_rigMasks) {
            return;
        }
        const uint32_t bits = m_maskSwitches.load(std::memory_order_acquire);
        if (bits == 0) {
            return;  // every switch on: the first mesh already has every mask
        }
        std::vector<std::string> lines;
        {
            std::lock_guard<std::mutex> lock(m_watcherMutex);
            if (m_rigWatcher) {
                m_rigWatcher->poll(m_clock(), lines);  // rebuilds for the switches (and a rig.json changed since, if any)
            } else {
                // No rig.json watcher (live_reload_ms 0, say): these switches hold for the instance.
                uint32_t hidden = 0;
                const std::vector<LayerMask> on = switchedOnMasks(m_rigStartMasks, bits, &hidden);
                detection::Mesh mesh;
                std::vector<float> alphas;
                std::vector<std::string> build;
                MaskMeshCounts counts = buildLayerMesh(on, MaskMeshLimits{}, mesh, alphas, build, "Rig masks now (mask switches)",
                    wantedOutline(m_rigStartOutline, bits));
                counts.hands = wantedHands(m_rigStartHands, bits);
                counts.light = m_rigStartLight;
                std::string why;
                if (m_meshStore->publish(mesh, alphas, counts, &why)) {
                    lines.push_back("Mask switches " + describeMaskSwitches(unpackMaskSwitches(bits)) + ": " + std::to_string(hidden) + " of " +
                                    std::to_string(m_rigStartMasks.size()) + " rig.json masks hidden; later changes need a game restart (no rig.json watcher)");
                    lines.push_back(build.back());
                } else {
                    lines.push_back("Mask switches: the mesh could not be handed to the renderer (" + why + "); every mask is drawn");
                }
            }
        }
        for (const std::string& line : lines) {
            m_log.writeOutsideFrame("%s", line.c_str());
        }
    } catch (...) {
        noteCaughtException(EntryPoint::CreateApiLayerInstance);
    }
}

void FrameHookLayer::pollRigMasks()
{
    std::lock_guard<std::mutex> lock(m_watcherMutex);
    if (!m_rigWatcher) {
        return;
    }
    std::vector<std::string> lines;
    m_rigWatcher->poll(m_clock(), lines);
    for (const std::string& line : lines) {
        m_log.writeOutsideFrame("%s", line.c_str());
    }
}

void FrameHookLayer::pollMaskSettings()
{
    std::lock_guard<std::mutex> lock(m_watcherMutex);
    if (!m_watcher) {
        return;
    }
    std::vector<std::string> lines;
    m_watcher->poll(m_clock(), lines);
    for (const std::string& line : lines) {
        m_log.writeOutsideFrame("%s", line.c_str());
    }
}

PFN_xrVoidFunction FrameHookLayer::maskHook(const char* name) const
{
    // The session calls: for the masks, and in every mode for the launcher and its menu.
    const bool mask = m_mode.load(std::memory_order_acquire) == LayerMode::Mask;
    if (name == nullptr || (!mask && !m_sessionHooks.load(std::memory_order_acquire))) {
        return nullptr;
    }
    if (std::strcmp(name, "xrCreateSession") == 0 && m_nextCreateSession.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookCreateSession);
    }
    if (std::strcmp(name, "xrDestroySession") == 0 && m_nextDestroySession.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookDestroySession);
    }
    // For the panel too, which must know which thread draws (ReleaseWatch.h); else nullptr here.
    if (std::strcmp(name, "xrReleaseSwapchainImage") == 0 && m_nextReleaseSwapchainImage.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookReleaseSwapchainImage);
    }
    if (!mask) {
        return nullptr;
    }
    if (std::strcmp(name, "xrCreateSwapchain") == 0 && m_nextCreateSwapchain.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookCreateSwapchain);
    }
    if (std::strcmp(name, "xrDestroySwapchain") == 0 && m_nextDestroySwapchain.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookDestroySwapchain);
    }
    if (std::strcmp(name, "xrAcquireSwapchainImage") == 0 && m_nextAcquireSwapchainImage.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookAcquireSwapchainImage);
    }
    if (std::strcmp(name, "xrWaitSwapchainImage") == 0 && m_nextWaitSwapchainImage.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookWaitSwapchainImage);
    }
    if (std::strcmp(name, "xrLocateViews") == 0 && m_nextLocateViews.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookLocateViews);
    }
    return nullptr;
}

// --- Session ------------------------------------------------------------------------------

XrResult FrameHookLayer::createSession(XrInstance instance, const XrSessionCreateInfo* createInfo, XrSession* session)
{
    const PFN_xrCreateSession next = m_nextCreateSession.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, instance, createInfo, session);
    }
    const XrResult result = callNext(next, instance, createInfo, session);
    if (XR_FAILED(result) || createInfo == nullptr || session == nullptr) {
        return result;
    }
    bool stageListed = false;
    try {
        // In every mode: whether a game can be masked at all shows before masks are tried (M15).
        const GameGraphics graphics = gameGraphicsOf(*createInfo);
        m_log.writeOutsideFrame("Session: the game gives OpenXR %s", graphics.device != nullptr ? (graphics.d3d12 ? "D3D12" : "D3D11")
                : graphics.otherBinding == XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR                  ? "Vulkan"
                : graphics.otherBinding != 0                                                    ? "OpenGL"
                                                                                                : "no graphics device the layer knows");
        stageListed = listReferenceSpaces(*session);
    } catch (...) {
        noteCaughtException(EntryPoint::CreateSession);
    }
    if (m_mode.load(std::memory_order_acquire) == LayerMode::Mask) {
        try {
            startMaskSession(instance, *createInfo, *session, stageListed);
        } catch (...) {
            noteCaughtException(EntryPoint::CreateSession);
            try {
                std::lock_guard<std::mutex> lock(m_maskMutex);
                if (m_mask->session == *session) {
                    maskFallback("setting up the mask failed with an exception", false);
                }
            } catch (...) {
            }
        }
    }
    try {
        std::lock_guard<std::mutex> lock(m_recorderMutex);
        if (m_recorder) {
            m_recorder->useDevice(gameGraphicsOf(*createInfo).device);  // the card whose memory is sampled
        }
    } catch (...) {
        noteCaughtException(EntryPoint::CreateSession);
    }
    std::optional<MenuState> menu;
    try {
        menu = startPanelSession(instance, *createInfo, *session);
    } catch (...) {
        menu.emplace();
        menu->on = false;
        std::snprintf(menu->reason, sizeof(menu->reason), "The headset menu can't start in this game: setting it up failed.");
        noteCaughtException(EntryPoint::CreateSession);
    }
    try {
        tellLauncherAtStart(*session, menu);
    } catch (...) {
        noteCaughtException(EntryPoint::CreateSession);
    }
    return result;
}

void FrameHookLayer::startMaskSession(XrInstance instance, const XrSessionCreateInfo& createInfo, XrSession session, bool stageListed)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    MaskSession& m = *m_mask;
    if (m.session != XR_NULL_HANDLE) {
        m_log.writeOutsideFrame("Another OpenXR session was created while one is masked; it is passed through unmasked");
        return;
    }
    m.reset();
    m.session = session;
    m.state = MaskState::Armed;
    m.recenterHandled = m_recenterRequests.load(std::memory_order_acquire);  // earlier requests are not this session's
    m.changesHandled = m_spaces.changeCount();                               // nor are earlier recentres

    const GameGraphics graphics = gameGraphicsOf(createInfo);
    if (graphics.device == nullptr) {
        char cause[160];
        if (graphics.otherBinding != 0) {
            std::snprintf(cause, sizeof(cause), "the game's graphics API is neither D3D11 nor D3D12 (binding type %d), the two the layer can mask",
                graphics.otherBinding);
        } else {
            std::snprintf(cause, sizeof(cause), "no D3D11 or D3D12 device in the session's graphics binding");
        }
        maskFallback(cause, false);
        return;
    }

    // The runtime must offer ALPHA_BLEND for the session's system (primary stereo).
    const PFN_xrEnumerateEnvironmentBlendModes enumerateModes = m_nextEnumerateEnvironmentBlendModes.load();
    uint32_t modeCount = 0;
    std::vector<XrEnvironmentBlendMode> modes;  // session start only
    XrResult modeResult = enumerateModes(instance, createInfo.systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &modeCount, nullptr);
    if (XR_SUCCEEDED(modeResult) && modeCount > 0) {
        modes.resize(modeCount);
        modeResult = enumerateModes(instance, createInfo.systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, modeCount, &modeCount, modes.data());
    }
    bool alphaBlend = false;
    if (XR_SUCCEEDED(modeResult)) {
        for (uint32_t i = 0; i < modeCount && i < modes.size(); ++i) {
            alphaBlend = alphaBlend || modes[i] == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
        }
    }
    if (!alphaBlend) {
        char cause[160];
        std::snprintf(cause, sizeof(cause), "the runtime does not offer XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND for primary stereo (XrResult %d, %u modes)",
            static_cast<int>(modeResult), modeCount);
        maskFallback(cause, false);
        return;
    }

    // The masks: the newest mesh in the store, in anchor space (built at instance creation
    // from rig.json or the test box, or by the rig.json watcher since).
    const MaskSettings& s = m_maskSettings;
    m.anchor = detection::identityPose();
    m.anchorSet = s.anchor == BoxAnchor::ReferenceSpace;

    m.imageType = graphics.d3d12 ? XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR : XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;
    const MaskRendererFactory& makeRenderer = graphics.d3d12 ? m_settings.makeMaskRendererD3D12 : m_settings.makeMaskRenderer;
    m.renderer = makeRenderer ? makeRenderer() : nullptr;
    if (!m.renderer) {
        maskFallback("no mask renderer for this platform", false);
        return;
    }
    MaskSessionDesc desc;
    desc.nativeDevice = graphics.device;
    desc.nativeQueue = graphics.queue;
    desc.forceAlphaOne = s.forceAlphaOne;
    if (m_rigMasks) {
        // rig.json may change while the game runs: room for any mesh within the cap, and an
        // empty mesh (every mask off) is fine; frames then go unmasked until one is on.
        desc.vertexCapacity = static_cast<uint32_t>(kMaxMaskVertices);
        desc.indexCapacity = static_cast<uint32_t>(kMaxMaskIndices);
    }
    MaskMeshCounts counts;
    bool started = false;
    bool empty = true;
    MaskRendererError error;
    const uint64_t generation = m_meshStore->read([&](const MaskMeshView& view) {
        counts = view.counts;
        empty = view.indexCount == 0;
        if (empty && !m_rigMasks) {
            return;  // the test box always has a mesh; without one there is nothing to start
        }
        const MaskMeshData data = meshDataOf(view);
        desc.positions = data.positions;
        desc.vertexCount = data.vertexCount;
        desc.indices = data.indices;
        desc.indexCount = data.indexCount;
        desc.alphas = data.alphas;
        desc.coreIndexCount = data.coreIndexCount;
        desc.lineIndexCount = data.lineIndexCount;
        std::memcpy(desc.lineColor, data.lineColor, sizeof(desc.lineColor));
        desc.turningVertexCount = data.turningVertexCount;
        started = m.renderer->startSession(desc, error);
    });
    if (generation == 0 || (empty && !m_rigMasks)) {
        char cause[160];
        std::snprintf(cause, sizeof(cause), "no mask could be drawn (%u refused; the log names each and why)", counts.refused);
        maskFallback(cause, false);
        return;
    }
    if (!started) {
        char cause[224];
        std::snprintf(cause, sizeof(cause), "the mask renderer did not start: %s", error.text);
        maskFallback(cause, false);
        return;
    }
    m.meshGeneration = generation;
    m.meshVertices = desc.vertexCount;
    m.meshIndices = desc.indexCount;
    m.meshTurning = counts.turningVertices;
    m.hub = counts.hub;
    m.handSettings = counts.hands;
    m.lightSettings = counts.light;
    if (m_rigMasks && m_settings.wantHandTracking) {
        if (!m.hands) {
            m.hands = std::make_unique<detection::HandMask>();
        }
        m.hands->reset();
        const std::vector<uint32_t>& indices = m.hands->indices();
        MaskRendererError handError;
        m.handsReady = m.renderer->startHands(indices.data(), static_cast<uint32_t>(indices.size()), detection::HandMask::kMaxVertices, handError);
        m_log.writeOutsideFrame("%s", m.handsReady ? m.tracking.start(session, m_handFunctions).c_str()
                                                   : (std::string("Hands: no masks for them, ") + handError.text).c_str());
    }
    m_log.writeOutsideFrame(
        "Masking armed: %s session, ALPHA_BLEND offered, masks from %s, %u masks drawn (%u refused), %u shells, mesh %u vertices %u indices "
        "(room for %u, %u), anchor %s, force_alpha_one %s",
        graphics.d3d12 ? "D3D12" : "D3D11", m_rigMasks ? "rig.json" : "the test box", counts.masks, counts.refused, counts.shells, desc.vertexCount, desc.indexCount,
        desc.vertexCapacity > desc.vertexCount ? desc.vertexCapacity : desc.vertexCount,
        desc.indexCapacity > desc.indexCount ? desc.indexCapacity : desc.indexCount, toString(s.anchor), s.forceAlphaOne ? "true" : "false");
    startRigCentre(session, stageListed);
}

XrResult FrameHookLayer::destroySession(XrSession session)
{
    const PFN_xrDestroySession next = m_nextDestroySession.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    // After a fault too: what the session holds on the graphics card has to go with it.
    try {
        bool ours = false;
        {
            std::lock_guard<std::mutex> lock(m_maskMutex);
            ours = m_mask->session != XR_NULL_HANDLE && m_mask->session == session;
        }
        if (ours) {
            endMaskSession("the game destroyed it", true);  // before the session's swapchains go
        }
    } catch (...) {
        noteCaughtException(EntryPoint::DestroySession);
    }
    try {
        if (session != XR_NULL_HANDLE && session == m_panelSession.load(std::memory_order_acquire)) {
            endPanelSession(true);
        }
    } catch (...) {
        noteCaughtException(EntryPoint::DestroySession);
    }
    try {
        if (session != XR_NULL_HANDLE) {
            endPlainSession(session);
        }
    } catch (...) {
        noteCaughtException(EntryPoint::DestroySession);
    }
    return callNext(next, session);
}

void FrameHookLayer::endMaskSession(const char* why, bool sessionExists)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    MaskSession& m = *m_mask;
    if (m.session == XR_NULL_HANDLE) {
        return;
    }
    m.tracking.stop(sessionExists);
    if (m.renderer) {
        m.renderer->endSession();
    }
    endRigCentre(sessionExists);
    m_log.writeOutsideFrame("Masking session ended (%s): %llu frames masked, %llu passed through unchanged, state %s%s%s", why,
        static_cast<unsigned long long>(m.maskedFrames), static_cast<unsigned long long>(m.unmaskedFrames), stateName(m.state),
        m.cause[0] != '\0' ? ": " : "", m.cause);
    m.reset();
}

void FrameHookLayer::maskFallback(const char* cause, bool onFramePath)
{
    MaskSession& m = *m_mask;
    if (m.state == MaskState::FellBack) {
        return;  // logged once already
    }
    m.state = MaskState::FellBack;
    diagnostics::count(diagnostics::Count::Fallbacks);
    diagnostics::stamp(diagnostics::Moment::MaskFallback, m_clock());
    std::snprintf(m.cause, sizeof(m.cause), "%s", cause);
    std::snprintf(m.offReason, sizeof(m.offReason), "Masking is off in this game: %s.", m.cause);
    const char* format = "Masking off for this session: %s; frames pass through unchanged";
    if (onFramePath) {
        m_log.write(format, m.cause);  // never waits on the frame path; the summary line repeats the cause
    } else {
        m_log.writeOutsideFrame(format, m.cause);
    }
}

FrameHookLayer::MaskStatus FrameHookLayer::maskStatus()
{
    MaskStatus status;
    status.mode = m_mode.load(std::memory_order_acquire);
    std::unique_lock<std::mutex> lock(m_maskMutex);
    status.state = m_mask->state;
    status.maskedFrames = m_mask->maskedFrames;
    status.unmaskedFrames = m_mask->unmaskedFrames + m_mask->lockMissFrames.load();
    status.lockMisses = m_mask->lockMisses.load();
    status.unmaskedReasons = m_mask->sessionReasons.load();
    status.recenters = m_mask->recenters;
    status.stageSpace = m_mask->stage != XR_NULL_HANDLE;
    status.centreSet = m_mask->rig.isSet();
    status.centreLoaded = m_mask->centreLoaded;
    status.spaceChanges = m_mask->spaceChanges;
    std::snprintf(status.cause, sizeof(status.cause), "%s", m_mask->cause);
    status.meshUploads = m_mask->meshUploads;
    status.meshVertices = m_mask->meshVertices;
    status.meshIndices = m_mask->meshIndices;
    status.meshTurning = m_mask->meshTurning;
    status.wheelAngleRad = m_mask->wheelAngleRad;
    lock.unlock();
    status.rigMasks = m_rigMasks;
    status.meshPublishes = m_meshStore->generation();
    MaskBoxValues box;
    for (int attempt = 0; attempt < 1000 && m_liveBox.publishes() > 0 && !m_liveBox.tryRead(box); ++attempt) {
        std::this_thread::yield();  // a publish in progress; not the frame path, so wait a little
    }
    for (int k = 0; k < 3; ++k) {
        status.boxCenterM[k] = box.centerM[k];
        status.boxSizeM[k] = box.sizeM[k];
        status.boxRotationDeg[k] = box.rotationDeg[k];
    }
    status.boxPublishes = m_liveBox.publishes();
    std::lock_guard<std::mutex> watcherLock(m_watcherMutex);
    status.boxReloads = m_watcher ? m_watcher->appliedChanges() : 0;
    status.rigReloads = m_rigWatcher ? m_rigWatcher->appliedChanges() : 0;
    status.rigCheckMs = m_rigWatcher ? m_rigWatcher->periodMs() : 0;
    status.switchReloads = m_rigWatcher ? m_rigWatcher->switchChanges() : 0;
    return status;
}

// --- Swapchains ------------------------------------------------------------------------------

XrResult FrameHookLayer::createSwapchain(XrSession session, const XrSwapchainCreateInfo* createInfo, XrSwapchain* swapchain)
{
    const PFN_xrCreateSwapchain next = m_nextCreateSwapchain.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, session, createInfo, swapchain);
    }
    const XrResult result = callNext(next, session, createInfo, swapchain);
    if (XR_FAILED(result) || createInfo == nullptr || swapchain == nullptr) {
        return result;
    }
    try {
        registerSwapchain(session, *createInfo, *swapchain);
    } catch (...) {
        noteCaughtException(EntryPoint::CreateSwapchain);
        try {
            std::lock_guard<std::mutex> lock(m_maskMutex);
            if (m_mask->session == session) {
                maskFallback("registering a swapchain failed with an exception", false);
            }
        } catch (...) {
        }
    }
    return result;
}

void FrameHookLayer::registerSwapchain(XrSession session, const XrSwapchainCreateInfo& createInfo, XrSwapchain swapchain)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    MaskSession& m = *m_mask;
    if (m.session == XR_NULL_HANDLE || m.session != session) {
        return;
    }
    MaskSession::Swapchain* slot = nullptr;
    for (MaskSession::Swapchain& candidate : m.swapchains) {
        if (candidate.handle == XR_NULL_HANDLE) {
            slot = &candidate;
            break;
        }
    }
    if (slot == nullptr) {
        if (!m.reportedSwapchainOverflow) {
            m.reportedSwapchainOverflow = true;
            m_log.writeOutsideFrame("More than %u swapchains in the session; the extra ones are not tracked, and a frame that uses one is not masked",
                MaskSession::kMaxSwapchains);
        }
        return;
    }
    *slot = MaskSession::Swapchain{};
    slot->handle = swapchain;

    const bool colour = (createInfo.usageFlags & XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT) != 0 &&
                        (createInfo.usageFlags & XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) == 0;
    if (!colour || m.state == MaskState::FellBack || !m.renderer) {
        return;  // depth and other swapchains are only tracked, never drawn into
    }

    // The images, enumerated by the layer itself (swapchain creation, not per frame).
    const PFN_xrEnumerateSwapchainImages enumerate = m_nextEnumerateSwapchainImages.load();
    uint32_t count = 0;
    XrResult result = enumerate(swapchain, 0, &count, nullptr);
    std::vector<SwapchainImage> images;
    if (XR_SUCCEEDED(result) && count > 0) {
        images.assign(count, SwapchainImage{m.imageType, nullptr, nullptr});
        result = enumerate(swapchain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()));
    }
    if (XR_FAILED(result) || count == 0) {
        slot->refused = true;
        std::snprintf(slot->cause, sizeof(slot->cause), "xrEnumerateSwapchainImages failed (XrResult %d, %u images)", static_cast<int>(result), count);
        m_log.writeOutsideFrame("Swapchain not maskable: %s", slot->cause);
        return;
    }
    std::vector<void*> textures(count);
    for (uint32_t i = 0; i < count; ++i) {
        textures[i] = images[i].texture;
    }
    MaskSwapchainDesc desc;
    desc.format = createInfo.format;
    desc.width = createInfo.width;
    desc.height = createInfo.height;
    desc.arraySize = createInfo.arraySize;
    desc.sampleCount = createInfo.sampleCount;
    desc.mipCount = createInfo.mipCount;
    MaskRendererError error;
    if (!m.renderer->addSwapchain(handleKey(swapchain), desc, textures.data(), count, error)) {
        slot->refused = true;
        std::snprintf(slot->cause, sizeof(slot->cause), "swapchain format %lld %ux%u: %s", static_cast<long long>(createInfo.format), createInfo.width,
            createInfo.height, error.text);
        m_log.writeOutsideFrame("Swapchain not maskable (only a problem if the game submits it as an eye): %s", slot->cause);
        return;
    }
    slot->registered = true;
    m_log.writeOutsideFrame("Swapchain ready for masking: format %lld, %ux%u, array %u, %u images", static_cast<long long>(createInfo.format),
        createInfo.width, createInfo.height, createInfo.arraySize, count);
}

XrResult FrameHookLayer::destroySwapchain(XrSwapchain swapchain)
{
    const PFN_xrDestroySwapchain next = m_nextDestroySwapchain.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    // After a fault too, as in destroySession.
    try {
        std::lock_guard<std::mutex> lock(m_maskMutex);
        MaskSession& m = *m_mask;
        for (MaskSession::Swapchain& slot : m.swapchains) {
            if (slot.handle != XR_NULL_HANDLE && slot.handle == swapchain) {
                if (slot.registered && m.renderer) {
                    m.renderer->removeSwapchain(handleKey(swapchain));
                }
                slot = MaskSession::Swapchain{};
                break;
            }
        }
        for (int e = 0; e < 2; ++e) {
            if (m.eyes[e].swapchain == swapchain) {
                m.eyes[e] = MaskSession::EyeTarget{};
            }
            if (m.drawn[e].swapchain == swapchain) {
                m.drawn[e] = MaskSession::Drawn{};
            }
        }
    } catch (...) {
        noteCaughtException(EntryPoint::DestroySwapchain);
    }
    return callNext(next, swapchain);
}

XrResult FrameHookLayer::acquireSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo* acquireInfo, uint32_t* index)
{
    const PFN_xrAcquireSwapchainImage next = m_nextAcquireSwapchainImage.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, swapchain, acquireInfo, index);
    }
    const XrResult result = callNext(next, swapchain, acquireInfo, index);
    if (XR_FAILED(result) || index == nullptr) {
        return result;
    }
    try {
        // A blocking take: the acquired ring must see every acquire. Held only briefly
        // here; the game acquires and releases on its render thread, where draws run too.
        std::lock_guard<std::mutex> lock(m_maskMutex);
        for (MaskSession::Swapchain& slot : m_mask->swapchains) {
            if (slot.handle != XR_NULL_HANDLE && slot.handle == swapchain) {
                if (slot.count < MaskSession::kMaxAcquired) {
                    slot.acquired[(slot.head + slot.count) % MaskSession::kMaxAcquired] = *index;
                    ++slot.count;
                } else {
                    slot.trackingLost = true;  // which image a release gives back is unknown from here on
                }
                break;
            }
        }
    } catch (...) {
        noteCaughtException(EntryPoint::AcquireSwapchainImage);
    }
    return result;
}

XrResult FrameHookLayer::waitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo* waitInfo)
{
    const PFN_xrWaitSwapchainImage next = m_nextWaitSwapchainImage.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, swapchain, waitInfo);
    }
    const XrResult result = callNext(next, swapchain, waitInfo);
    if (result != XR_SUCCESS) {
        return result;  // XR_TIMEOUT_EXPIRED succeeds but waits for nothing; errors wait for nothing either
    }
    try {
        std::lock_guard<std::mutex> lock(m_maskMutex);
        for (MaskSession::Swapchain& slot : m_mask->swapchains) {
            if (slot.handle != XR_NULL_HANDLE && slot.handle == swapchain) {
                if (slot.waited < slot.count) {
                    ++slot.waited;  // waits come in acquire order: the oldest image not yet waited
                }
                break;
            }
        }
    } catch (...) {
        noteCaughtException(EntryPoint::WaitSwapchainImage);
    }
    return result;
}

XrResult FrameHookLayer::releaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo* releaseInfo)
{
    const PFN_xrReleaseSwapchainImage next = m_nextReleaseSwapchainImage.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, swapchain, releaseInfo);
    }
    // Draw while the game still owns the image: after the release the runtime may read it.
    bool tracked = false;
    try {
        if (m_panelHooks.load(std::memory_order_acquire)) {
            m_releases.note(swapchain);
        }
        if (m_mode.load(std::memory_order_acquire) == LayerMode::Mask) {
            tracked = maskBeforeRelease(swapchain);
        }
    } catch (...) {
        noteCaughtException(EntryPoint::ReleaseSwapchainImage);
    }
    const XrResult result = callNext(next, swapchain, releaseInfo);
    // The image leaves the ring only once the runtime has it back.
    if (tracked) {
        try {
            afterRelease(swapchain, result);
        } catch (...) {
            noteCaughtException(EntryPoint::ReleaseSwapchainImage);
        }
    }
    return result;
}

bool FrameHookLayer::maskBeforeRelease(XrSwapchain swapchain)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    MaskSession& m = *m_mask;
    MaskSession::Swapchain* slot = nullptr;
    for (MaskSession::Swapchain& candidate : m.swapchains) {
        if (candidate.handle != XR_NULL_HANDLE && candidate.handle == swapchain) {
            slot = &candidate;
            break;
        }
    }
    if (slot == nullptr || slot->count == 0) {
        return false;  // not tracked, or released without an acquire this layer saw
    }
    // The release gives back the oldest acquired image (OpenXR swapchain image order).
    // Peek only: it leaves the ring in afterRelease, once the release succeeded.
    const uint32_t imageIndex = slot->acquired[slot->head];

    if (m.state != MaskState::Armed && m.state != MaskState::On) {
        return true;
    }
    // The eyes this swapchain held in the previous frame's projection layer.
    MaskEyeDraw eyes[2];
    int eyeIndex[2] = {};
    uint32_t eyeCount = 0;
    for (int e = 0; e < 2; ++e) {
        if (m.eyes[e].valid && m.eyes[e].swapchain == swapchain) {
            eyeIndex[eyeCount++] = e;
        }
    }
    if (eyeCount == 0) {
        return true;  // not an eye swapchain (depth, a quad layer), or the first frame
    }
    if (slot->refused) {
        maskFallback(slot->cause, true);
        return true;
    }
    // Each of these leaves this frame unmasked; xrEndFrame sees nothing drawn.
    if (!slot->registered) {
        return true;
    }
    if (slot->trackingLost) {
        noteUnmasked(UnmaskedReason::SwapchainUntracked);
        return true;
    }
    if (slot->waited == 0) {
        noteUnmasked(UnmaskedReason::ImageNotWaited);  // the game may not own it yet: never draw
        return true;
    }
    if (!m.viewsValid) {
        noteUnmasked(UnmaskedReason::ViewsInvalid);
        return true;
    }
    const uint64_t frame = m.serial.load();
    if (m.viewsSerial != frame) {
        noteUnmasked(UnmaskedReason::ViewsStale);
        return true;
    }
    // Where the masks are this frame, decided once, by its first eye. Before the mesh, so the
    // recenter key also works while every mask is off.
    if (m.anchorSerial != frame) {
        m.anchorSerial = frame;
        latchRigCentre();
    }
    if (!m.anchorReady) {
        // No mask is better than one in the wrong place.
        noteUnmasked(m.rig.isSet() ? UnmaskedReason::RigNotLocated : UnmaskedReason::CentreNeeded);
        return true;
    }

    // A newer mesh (rig.json changed), uploaded in steps by the first draw of each frame
    // (at most maskUploadBytesPerFrame a frame, into GPU buffers the draws don't use) and
    // switched to by the first draw of the frame its last step runs in, so both eyes of
    // a frame use the same mesh. Each step runs under the store's lock, which is only
    // tried: when the watcher holds it, this frame keeps the mesh in use and does no
    // step. The store keeps a mesh while it is uploading, so one published between two
    // steps waits for the next upload and can't hold this one up. The store checked the
    // mesh in full when it was published; here only counts are checked.
    // No allocation, no waiting.
    if (m.meshSerial != frame) {
        m.meshSerial = frame;
        if (m.uploadGeneration != 0 || m_meshStore->latestGeneration() != m.meshGeneration) {
            bool uploadFailed = false;
            bool stepped = false;
            MaskRendererError meshError;
            const int64_t uploadStart = m_clock();
            m_meshStore->tryUse(m.uploadGeneration, [&](const MaskMeshView& view, uint64_t generation) {
                if (generation == m.meshGeneration) {
                    m.uploadGeneration = 0;  // the mesh in use: nothing to upload
                    return false;
                }
                stepped = true;
                if (generation != m.uploadGeneration) {
                    m.uploadGeneration = 0;
                    if (!m.renderer->beginMeshUpload(meshDataOf(view), meshError)) {
                        uploadFailed = true;
                        return false;
                    }
                    m.uploadGeneration = generation;
                }
                const MaskUploadStep step = m.renderer->stepMeshUpload(m_settings.maskUploadBytesPerFrame, meshError);
                if (step == MaskUploadStep::InProgress) {
                    return true;
                }
                m.uploadGeneration = 0;
                if (step == MaskUploadStep::Failed || !m.renderer->finishMeshUpload(meshError)) {
                    uploadFailed = true;
                    return false;
                }
                m.meshGeneration = generation;
                m.meshVertices = view.vertexCount;
                m.meshIndices = view.indexCount;
                m.meshTurning = view.counts.turningVertices;
                m.hub = view.counts.hub;
                m.handSettings = view.counts.hands;
                m.lightSettings = view.counts.light;
                ++m.meshUploads;
                return false;
            });
            if (stepped) {
                const int64_t took = m_clock() - uploadStart;
                ++m.windowUploadSteps;
                m.windowUploadNsSum += took;
                m.windowUploadNsMax = took > m.windowUploadNsMax ? took : m.windowUploadNsMax;
            }
            if (uploadFailed) {
                m.uploadGeneration = 0;
                char cause[224];
                std::snprintf(cause, sizeof(cause), "the new mask mesh could not be uploaded: %s", meshError.text);
                maskFallback(cause, true);
                return true;
            }
        }
    }
    if (m.handSerial != frame) {
        m.handSerial = frame;
        updateHands(m);
    }
    if (m.meshIndices == 0 && !m.handsShown) {
        noteUnmasked(UnmaskedReason::NoMasks);  // every mask off or refused: the game's frame as it is
        return true;
    }

    if (m.lightSerial != frame) {
        m.lightSerial = frame;
        updateLight(m);
    }

    // The live box, decided once per frame by its first draw, so both eyes always see the
    // same one. A publish in progress keeps the previous box for this whole frame; the next
    // frame reads again. Never waits or allocates.
    if (m.boxSerial != frame) {
        MaskBoxValues box;
        if (m_liveBox.tryRead(box)) {
            std::memcpy(m.liveFromStart.m, box.liveFromStart, sizeof(m.liveFromStart.m));
        }
        m.boxSerial = frame;
        if (m.meshTurning > 0) {
            ++m.windowTurningFrames;
            if (m_wheel) {
                if (const std::optional<wheel::WheelAngle> angle = m_wheel->read(m_clock())) {
                    m.wheelAngleRad = angle->angleRad;
                    ++m.windowWheelFrames;
                    m.windowWheelAgeNsMax = std::max(m.windowWheelAgeNsMax, angle->ageNs);
                }
            }
        }
    }
    // Anchor space from mesh space: the anchor, then start box to live box.
    const mask::Mat4 spaceFromMesh = mask::multiply(mask::fromPose(m.anchor), m.liveFromStart);
    const mask::Mat4 turn = m.meshTurning > 0 ? mask::fromPose(detection::wheelTurn(m.hub, m.wheelAngleRad)) : mask::Mat4{};

    for (uint32_t k = 0; k < eyeCount; ++k) {
        const int e = eyeIndex[k];
        const MaskSession::EyeTarget& target = m.eyes[e];
        MaskEyeDraw& eye = eyes[k];
        eye.x = target.rect.offset.x;
        eye.y = target.rect.offset.y;
        eye.width = target.rect.extent.width;
        eye.height = target.rect.extent.height;
        eye.arraySlice = target.arrayIndex;
        const mask::Mat4 matrix = mask::clipFromMeshMatrix(m.eyeFov[e], m.eyePose[e], spaceFromMesh, m_maskSettings.nearM, m_maskSettings.farM);
        std::memcpy(eye.clipFromMesh, matrix.m, sizeof(eye.clipFromMesh));
        std::memcpy(eye.clipFromTurned, mask::multiply(matrix, turn).m, sizeof(eye.clipFromTurned));
        if (m.handsShown) {  // the hands are in the game's space already
            const mask::Mat4 hands = mask::clipFromMeshMatrix(m.eyeFov[e], m.eyePose[e], mask::Mat4{}, m_maskSettings.nearM, m_maskSettings.farM);
            std::memcpy(eye.clipFromHands, hands.m, sizeof(eye.clipFromHands));
        }
    }

    const int64_t start = m_clock();
    MaskRendererError error;
    const bool drawnOk = [&] {
        SRXR_ZONE("draw the masks");
        return m.renderer->draw(handleKey(swapchain), imageIndex, eyes, eyeCount, error);
    }();
    const int64_t took = m_clock() - start;
    ++m.windowDraws;
    m.windowDrawNsSum += took;
    m.windowDrawNsMax = took > m.windowDrawNsMax ? took : m.windowDrawNsMax;
    if (!drawnOk) {
        char cause[224];
        std::snprintf(cause, sizeof(cause), "the mask draw failed: %s", error.text);
        maskFallback(cause, true);
        return true;
    }
    diagnostics::count(diagnostics::Count::MasksDrawn);
    diagnostics::stamp(diagnostics::Moment::MaskDrawn, start + took);
    for (uint32_t k = 0; k < eyeCount; ++k) {
        const int e = eyeIndex[k];
        MaskSession::Drawn& d = m.drawn[e];
        d.serial = frame;
        d.swapchain = swapchain;
        d.arrayIndex = m.eyes[e].arrayIndex;
        d.rect = m.eyes[e].rect;
        d.space = m.viewSpace;
        d.eyePose = m.eyePose[e];
        d.premultiplied = m.lit;
    }
    return true;
}

void FrameHookLayer::updateHands(MaskSession& m)
{
    const bool before = m.handsShown;
    m.handsShown = false;
    if (!m.handsReady) {
        return;
    }
    if (m.handSpace != m.viewSpace) {
        m.handSpace = m.viewSpace;
        m.hands->reset();  // the last places were in another space
    }
    if (m.handSettings.enabled) {
        const int64_t start = m_clock();
        m.tracking.locate(m.viewSpace, m.viewsTime, m.handJoints);
        bool still = false;
        if (m_wheel && m.handSettings.stillMarginM > 0.0f) {
            const std::optional<wheel::CarState> car = m_wheel->car(start);
            still = car && (car->inPits || car->speedMps < m.handSettings.stillBelowMps);
        }
        m.handsShown = m.hands->update(m.handSettings, m.handJoints, m.viewsTime, m.anchor, still);
        const int64_t took = m_clock() - start;
        ++m.windowHandFrames;
        m.windowHandNsSum += took;
        m.windowHandNsMax = std::max(m.windowHandNsMax, took);
        for (std::size_t h = 0; h < 2; ++h) {
            m.windowHandSeen[h] += m.hands->handShown(h) ? 1u : 0u;
        }
        m.windowRimFrames += m.hands->rimShown() ? 1u : 0u;
        m.windowWideFrames += m.hands->widened() ? 1u : 0u;
    }
    if (!m.handsShown && !before) {
        return;
    }
    MaskMeshData mesh;  // empty: nothing to draw
    if (m.handsShown) {
        mesh.positions = reinterpret_cast<const float*>(m.hands->positions().data());
        mesh.alphas = m.hands->alphas().data();
        mesh.vertexCount = m.hands->vertexCount();
        mesh.indexCount = m.hands->indexCount();
        mesh.coreIndexCount = m.hands->coreIndexCount();
    }
    MaskRendererError error;
    if (!m.renderer->updateHands(mesh, error)) {
        m.handsShown = false;
        m.handsReady = false;  // the rig's masks go on without them
        m_log.write("Hands: no masks for them for the rest of this session, %s", error.text);
    }
}

void FrameHookLayer::updateLight(MaskSession& m)
{
    const bool on = m.lightSettings.enabled && m.renderer->canLight();
    if (!on && !m.lit) {
        return;  // as without this feature
    }
    MaskLight next;
    next.on = on;
    if (on) {
        if (!m.lit) {
            m.light.reset();
            m.lightTime = m.viewsTime;
        }
        std::array<float, 3> rgb{};
        if (m.renderer->takeLight(rgb.data())) {
            m.light.measured(rgb);
            m.lightBrightness = 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
        }
        const detection::LightVeil veil = m.light.update(m.lightSettings, static_cast<float>(m.viewsTime - m.lightTime) * 1.0e-9f);
        m.lightTime = m.viewsTime;
        std::copy(veil.color.begin(), veil.color.end(), next.veil);
        next.veil[3] = veil.alpha;
        std::copy(m.lightSettings.area.begin(), m.lightSettings.area.end(), next.area);
    }
    m.renderer->setLight(next);
    m.lit = on;
}

void FrameHookLayer::afterRelease(XrSwapchain swapchain, XrResult result)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    MaskSession& m = *m_mask;
    for (MaskSession::Swapchain& slot : m.swapchains) {
        if (slot.handle == XR_NULL_HANDLE || slot.handle != swapchain || slot.count == 0) {
            continue;
        }
        if (XR_SUCCEEDED(result)) {
            slot.head = (slot.head + 1) % MaskSession::kMaxAcquired;
            --slot.count;
            slot.waited -= slot.waited > 0 ? 1 : 0;
            return;
        }
        // The runtime kept or lost the image: which one the game holds from now on is
        // unknown, so never draw into this swapchain again, and nothing drawn for it counts.
        slot.trackingLost = true;
        for (int e = 0; e < 2; ++e) {
            if (m.drawn[e].swapchain == swapchain) {
                m.drawn[e] = MaskSession::Drawn{};
            }
        }
        char cause[128];
        std::snprintf(cause, sizeof(cause), "xrReleaseSwapchainImage failed (XrResult %d); the layer no longer knows which image the game holds",
            static_cast<int>(result));
        maskFallback(cause, true);
        return;
    }
}

// --- Views ------------------------------------------------------------------------------

XrResult FrameHookLayer::locateViews(XrSession session, const XrViewLocateInfo* viewLocateInfo, XrViewState* viewState, uint32_t viewCapacityInput,
    uint32_t* viewCountOutput, XrView* views)
{
    const PFN_xrLocateViews next = m_nextLocateViews.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
    }
    const XrResult result = callNext(next, session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
    if (XR_FAILED(result) || viewLocateInfo == nullptr || viewState == nullptr || viewCountOutput == nullptr) {
        return result;
    }
    if (views == nullptr || viewCapacityInput == 0) {
        return result;  // the count query of the two-call idiom
    }
    try {
        // Never wait here: a draw may hold the lock. A miss keeps the older views, so
        // this frame's release sees them as stale and leaves the frame unmasked.
        std::unique_lock<std::mutex> lock(m_maskMutex, std::try_to_lock);
        MaskSession& m = *m_mask;
        if (!lock.owns_lock()) {
            m.lockMisses.fetch_add(1, std::memory_order_relaxed);
            m.windowLockMisses.fetch_add(1, std::memory_order_relaxed);
            noteUnmasked(UnmaskedReason::LockBusy);
            return result;
        }
        if (m.session == XR_NULL_HANDLE || m.session != session) {
            return result;
        }
        if (viewLocateInfo->viewConfigurationType != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO || *viewCountOutput != 2 || viewCapacityInput < 2) {
            noteUnmasked(UnmaskedReason::LocateNotStereo);  // e.g. Varjo quad views
            return result;
        }
        // Only views in the space the game submits its projection layer in place the box
        // right. Others (a culling locate in another space, say) are ignored.
        if (m.projectionSpace != XR_NULL_HANDLE && viewLocateInfo->space != m.projectionSpace) {
            noteUnmasked(UnmaskedReason::LocateSpace);
            return result;
        }
        const XrViewStateFlags needed = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
        if ((viewState->viewStateFlags & needed) != needed) {
            m.viewsValid = false;  // tracking lost: no mask until the views are valid again
            return result;
        }
        m.viewsValid = true;
        m.viewsSerial = m.serial.load();
        m.viewsTime = viewLocateInfo->displayTime;
        m.viewSpace = viewLocateInfo->space;
        for (int e = 0; e < 2; ++e) {
            m.eyePose[e] = toPose(views[e].pose);
            m.eyeFov[e] = {views[e].fov.angleLeft, views[e].fov.angleRight, views[e].fov.angleUp, views[e].fov.angleDown};
        }
        if (!m.anchorSet && !m.rig.isSet() && m.state != MaskState::FellBack) {
            // BoxAnchor::FirstHeadPose: the box sits relative to this first head pose, level.
            m.anchor = mask::levelHeadPose(m.eyePose[0], m.eyePose[1]);
            m.anchorSet = true;
            m_log.write("Box anchored at the first head pose: position %.3f, %.3f, %.3f m in the game's space", m.anchor.position.x, m.anchor.position.y,
                m.anchor.position.z);
        }
    } catch (...) {
        noteCaughtException(EntryPoint::LocateViews);
    }
    return result;
}

// --- Unmasked frames ----------------------------------------------------------------------

const char* FrameHookLayer::unmaskedReasonName(uint32_t bit)
{
    switch (bit) {
    case UnmaskedReason::NotDrawn:
        return "not_drawn";
    case UnmaskedReason::NoProjectionLayer:
        return "no_projection_layer";
    case UnmaskedReason::ViewCount:
        return "view_count_not_2";
    case UnmaskedReason::TooManyLayers:
        return "too_many_layers";
    case UnmaskedReason::ViewsInvalid:
        return "views_invalid";
    case UnmaskedReason::LocateNotStereo:
        return "locate_not_stereo";
    case UnmaskedReason::LocateSpace:
        return "locate_space";
    case UnmaskedReason::ViewsStale:
        return "views_stale";
    case UnmaskedReason::LockBusy:
        return "lock_busy";
    case UnmaskedReason::NoMasks:
        return "no_masks";
    case UnmaskedReason::ImageNotWaited:
        return "image_not_waited";
    case UnmaskedReason::SwapchainUntracked:
        return "swapchain_untracked";
    case UnmaskedReason::RigNotLocated:
        return "rig_not_located";
    case UnmaskedReason::CentreNeeded:
        return "centre_needed";
    default:
        return "?";
    }
}

void FrameHookLayer::noteUnmasked(uint32_t reasons) noexcept
{
    m_mask->frameReasons.fetch_or(reasons, std::memory_order_relaxed);
}

// The frame went down unmasked for these reasons: into the window, and each reason's
// first time in the session into the log. Lock-free; never allocates or waits.
void FrameHookLayer::recordUnmaskedReasons(uint32_t reasons) noexcept
{
    MaskSession& m = *m_mask;
    m.windowReasons.fetch_or(reasons, std::memory_order_relaxed);
    const uint32_t fresh = reasons & ~m.sessionReasons.fetch_or(reasons, std::memory_order_relaxed);
    for (uint32_t k = 0; k < UnmaskedReason::Count; ++k) {
        const uint32_t bit = 1u << k;
        if ((fresh & bit) != 0) {
            try {
                m_log.write("Frame not masked: %s (first time this session; the mask summary line names each second's reasons)", unmaskedReasonName(bit));
            } catch (...) {
            }
        }
    }
}

namespace
{
// "a,b,c" into a fixed buffer, or "-" for none.
void formatReasons(uint32_t reasons, char* out, size_t size)
{
    size_t used = 0;
    out[0] = '\0';
    for (uint32_t k = 0; k < FrameHookLayer::UnmaskedReason::Count && used + 1 < size; ++k) {
        const uint32_t bit = 1u << k;
        if ((reasons & bit) != 0) {
            const int n = std::snprintf(out + used, size - used, "%s%s", used > 0 ? "," : "", FrameHookLayer::unmaskedReasonName(bit));
            if (n < 0) {
                break;
            }
            used += static_cast<size_t>(n);
        }
    }
    if (used == 0) {
        std::snprintf(out, size, "-");
    }
}
}  // namespace

// --- Frame end ------------------------------------------------------------------------------

const XrFrameEndInfo* FrameHookLayer::prepareSubmit(XrSession session, const XrFrameEndInfo* frameEndInfo)
{
    MaskSession& m = *m_mask;
    if (frameEndInfo == nullptr) {
        return frameEndInfo;
    }
    // Releases from here on belong to the next frame, whether or not the lock is free.
    const uint64_t frame = m.serial.fetch_add(1);
    const uint32_t frameReasons = m.frameReasons.exchange(0, std::memory_order_relaxed);

    // Never wait on the frame path: a draw may hold the lock. A miss sends the game's frame.
    std::unique_lock<std::mutex> lock(m_maskMutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        m.lockMisses.fetch_add(1, std::memory_order_relaxed);
        m.windowLockMisses.fetch_add(1, std::memory_order_relaxed);
        m.lockMissFrames.fetch_add(1, std::memory_order_relaxed);
        m.windowLockMissFrames.fetch_add(1, std::memory_order_relaxed);
        recordUnmaskedReasons(frameReasons | UnmaskedReason::LockBusy);
        return frameEndInfo;
    }
    if (m.session == XR_NULL_HANDLE || m.session != session) {
        return frameEndInfo;
    }
    ++m.windowFrames;
    const bool active = m.state == MaskState::Armed || m.state == MaskState::On;
    auto unmasked = [&](uint32_t reasons) {
        ++m.unmaskedFrames;
        if (active) {
            recordUnmaskedReasons(reasons != 0 ? reasons : static_cast<uint32_t>(UnmaskedReason::NotDrawn));
        }
        noteFrameForLauncher(frameEndInfo->displayTime, false, reasons);
        return frameEndInfo;
    };

    // The game's first projection layer: the one the mask goes into.
    uint32_t projectionIndex = frameEndInfo->layerCount;
    for (uint32_t i = 0; i < frameEndInfo->layerCount && frameEndInfo->layers != nullptr; ++i) {
        if (frameEndInfo->layers[i] != nullptr && frameEndInfo->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            projectionIndex = i;
            break;
        }
    }
    if (projectionIndex == frameEndInfo->layerCount) {
        return unmasked(frameReasons | UnmaskedReason::NoProjectionLayer);  // keep the layout learned so far
    }
    const auto* projection = reinterpret_cast<const XrCompositionLayerProjection*>(frameEndInfo->layers[projectionIndex]);
    if (projection->viewCount != 2 || projection->views == nullptr) {
        for (int e = 0; e < 2; ++e) {
            m.eyes[e] = MaskSession::EyeTarget{};
        }
        return unmasked(frameReasons | UnmaskedReason::ViewCount);
    }

    // Was each eye drawn this frame, with exactly the layout and space the game submits?
    bool masked = active;
    uint32_t reasons = frameReasons;
    bool poseMismatch = false;
    bool premultiplied = true;
    const float poseMatchM = m_maskSettings.poseMatchMm * 0.001f;
    const float poseMatchRad = m_maskSettings.poseMatchDeg * 3.14159265f / 180.0f;
    for (int e = 0; e < 2; ++e) {
        const XrCompositionLayerProjectionView& view = projection->views[e];
        const MaskSession::Drawn& d = m.drawn[e];
        const bool drawnHere = d.serial == frame && d.swapchain == view.subImage.swapchain && d.arrayIndex == view.subImage.imageArrayIndex &&
                               sameRect(d.rect, view.subImage.imageRect);
        if (drawnHere && d.space != projection->space) {
            reasons |= UnmaskedReason::LocateSpace;  // drawn with views in another space: this frame only
            masked = false;
        }
        masked = masked && drawnHere;
        premultiplied = premultiplied && d.premultiplied;
        if (drawnHere) {
            float positionM = 0.0f;
            float angleRad = 0.0f;
            mask::poseDifference(d.eyePose, toPose(view.pose), positionM, angleRad);
            poseMismatch = poseMismatch || positionM > poseMatchM || angleRad > poseMatchRad;
        }
        // The layout for the next frame's releases.
        m.eyes[e].valid = true;
        m.eyes[e].swapchain = view.subImage.swapchain;
        m.eyes[e].arrayIndex = view.subImage.imageArrayIndex;
        m.eyes[e].rect = view.subImage.imageRect;
    }
    m.projectionSpace = projection->space;  // the space the next frame's views must be located in
    if (poseMismatch) {
        ++m.windowPoseMismatch;
    }

    if (active) {
        // An eye swapchain the renderer can't draw into ends masking now, not at its next release.
        for (int e = 0; e < 2 && m.state != MaskState::FellBack; ++e) {
            for (const MaskSession::Swapchain& slot : m.swapchains) {
                if (slot.handle != XR_NULL_HANDLE && slot.handle == m.eyes[e].swapchain && slot.refused) {
                    maskFallback(slot.cause, true);
                    masked = false;
                    break;
                }
            }
        }
    }
    if (masked && frameEndInfo->layerCount > MaskSession::kMaxLayers) {
        masked = false;
        reasons |= UnmaskedReason::TooManyLayers;
    }
    if (!masked) {
        return unmasked(reasons);
    }

    // The masked frame: copies in layer-owned storage; the game's structs stay untouched.
    for (uint32_t i = 0; i < frameEndInfo->layerCount; ++i) {
        m.submitLayers[i] = frameEndInfo->layers[i];
    }
    m.submitProjection = *projection;
    m.submitProjection.layerFlags |= XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT | XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
    if (premultiplied) {  // the light pass multiplied the colour by alpha (both eyes: decided once a frame)
        m.submitProjection.layerFlags &= ~static_cast<XrCompositionLayerFlags>(XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT);
    }
    m.submitLayers[projectionIndex] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&m.submitProjection);
    m.submitInfo = *frameEndInfo;
    m.submitInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
    m.submitInfo.layers = m.submitLayers;

    noteFrameForLauncher(frameEndInfo->displayTime, true, 0);
    ++m.maskedFrames;
    ++m.windowMasked;
    if (m.state != MaskState::On) {
        m.state = MaskState::On;
        m_log.write("Masking on: first masked frame submitted with ALPHA_BLEND and source alpha (box anchor %s)", toString(m_maskSettings.anchor));
    }
    return &m.submitInfo;
}

void FrameHookLayer::writeMaskSummary(diagnostics::FrameWindow& window)
{
    MaskSession& m = *m_mask;
    // Never wait on the frame path: on a miss this window's counts roll into the next one.
    std::unique_lock<std::mutex> lock(m_maskMutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        m.lockMisses.fetch_add(1, std::memory_order_relaxed);
        m.windowLockMisses.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    MaskTiming gpu;
    if (m.renderer && m.state != MaskState::Inactive) {
        m.renderer->takeTiming(gpu);  // accumulators only, under the lock draw() runs under
    }
    // A game with a swapchain for each eye has two draws a frame, each timed apart: together
    // they are at most twice the higher one.
    const uint32_t drawsPerFrame = m.windowMasked > 0 ? (std::max)(1u, (m.windowDraws + m.windowMasked / 2) / m.windowMasked) : 1;
    const double gpuP99Ms = gpu.gpuP99Ms * drawsPerFrame;
    window.maskedFrames = m.windowMasked;
    if (gpu.gpuSamples > 0) {
        window.maskGpuP99Ms = gpuP99Ms;
        SRXR_PLOT("masks, graphics time p99 (ms)", gpuP99Ms);
    }
    window.layerGpuBytes = m.renderer && m.state != MaskState::Inactive ? m.renderer->allocatedBytes() : 0;
    const uint32_t lockMissFrames = m.windowLockMissFrames.exchange(0, std::memory_order_relaxed);
    const uint32_t lockMisses = m.windowLockMisses.exchange(0, std::memory_order_relaxed);
    char reasons[160];
    formatReasons(m.windowReasons.exchange(0, std::memory_order_relaxed), reasons, sizeof(reasons));
    const double drawMeanMs = m.windowDraws > 0 ? static_cast<double>(m.windowDrawNsSum) / m.windowDraws / 1.0e6 : 0.0;
    // The mesh upload's own part, only in windows that had one (rig.json changed): its
    // CPU time is on top of the draw's in those frames (SR-07 counts both).
    char upload[200] = "";
    if (m.windowUploadSteps > 0 || gpu.uploadGpuSamples > 0) {
        std::snprintf(upload, sizeof(upload), " | mesh upload steps %u cpu ms mean %.4f max %.4f gpu ms mean %.4f max %.4f (%u)",
            m.windowUploadSteps,
            m.windowUploadSteps > 0 ? static_cast<double>(m.windowUploadNsSum) / m.windowUploadSteps / 1.0e6 : 0.0,
            static_cast<double>(m.windowUploadNsMax) / 1.0e6, gpu.uploadGpuMeanMs, gpu.uploadGpuMaxMs, gpu.uploadGpuSamples);
    }
    // The angle's age when a frame used it: what the steering adds to the lag (SR-03).
    char steering[112] = "";
    if (m.windowTurningFrames > 0) {
        std::snprintf(steering, sizeof(steering), " | wheel angle in %u of %u frames, age ms max %.1f", m.windowWheelFrames, m.windowTurningFrames,
            static_cast<double>(m.windowWheelAgeNsMax) / 1.0e6);
    }
    char hands[160] = "";
    if (m.windowHandFrames > 0) {
        std::snprintf(hands, sizeof(hands), " | hands left %u right %u wider wheel %u wider hands %u of %u frames, cpu ms mean %.4f max %.4f, failed calls %u",
            m.windowHandSeen[0], m.windowHandSeen[1], m.windowRimFrames, m.windowWideFrames, m.windowHandFrames,
            static_cast<double>(m.windowHandNsSum) / m.windowHandFrames / 1.0e6, static_cast<double>(m.windowHandNsMax) / 1.0e6,
            m.tracking.failedCalls());
    }
    char light[112] = "";
    if (m.lit) {
        const std::array<float, 3>& gains = m.light.gains();
        std::snprintf(light, sizeof(light), " | light measured %.4f shown %.2f %.2f %.2f", m.lightBrightness, gains[0], gains[1], gains[2]);
    }
    m_log.write("mask %s | masked %u of %u frames | unmasked because %s | draw cpu ms mean %.4f max %.4f | gpu ms mean %.4f p99 %.4f max %.4f (%u) | "
                "pose mismatch %u | lock misses %u%s%s%s%s%s%s",
        stateName(m.state), m.windowMasked, m.windowFrames + lockMissFrames, reasons, drawMeanMs, static_cast<double>(m.windowDrawNsMax) / 1.0e6,
        gpu.gpuMeanMs, gpuP99Ms, gpu.gpuMaxMs, gpu.gpuSamples, m.windowPoseMismatch, lockMisses, upload, steering, hands, light, m.cause[0] != '\0' ? " | cause: " : "", m.cause);
    m.windowFrames = 0;
    m.windowMasked = 0;
    m.windowDraws = 0;
    m.windowPoseMismatch = 0;
    m.windowDrawNsSum = 0;
    m.windowDrawNsMax = 0;
    m.windowUploadSteps = 0;
    m.windowUploadNsSum = 0;
    m.windowUploadNsMax = 0;
    m.windowWheelAgeNsMax = 0;
    m.windowWheelFrames = 0;
    m.windowTurningFrames = 0;
    m.windowHandFrames = 0;
    m.windowHandSeen[0] = m.windowHandSeen[1] = 0;
    m.windowRimFrames = 0;
    m.windowWideFrames = 0;
    m.windowHandNsSum = 0;
    m.windowHandNsMax = 0;
}
}  // namespace srxr
