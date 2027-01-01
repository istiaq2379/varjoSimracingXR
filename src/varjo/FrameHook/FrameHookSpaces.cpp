// FrameHook: the rig's centre in the room, and the headset menu's place in the frame (M5;
// SR-04, SR-07, SR-08, SR-11, SR-19; IF-04, IF-12; UT-15, UT-12, IT-05, IT-18).
//
// The rig's centre (mode mask). When the runtime offers a STAGE reference space, the layer
// creates its own at session start and holds the centre in it (RigAnchor.h). At the first
// mask draw of each frame it locates STAGE, once, in the space the game located its views
// in and for the same display time; STAGE in the game's space times the centre in STAGE is
// where the rig is in the game's space. A recentre moves the game's space and with it
// where STAGE is found, so the masks stay on the rig.
//
// At session start, without any key press:
//   rig-anchor.json is good and there is STAGE: the masks appear at the saved centre in the
//     first frame that has STAGE located, and nowhere else before.
//   The file is damaged, or there is no STAGE (then no centre can be kept, file or not): no
//     masks until the recenter key. A guessed place would cut the wrong part of the picture.
//   There is STAGE but no file (never set up): the masks sit where box_anchor says, as before M5.
// The launcher reads which it was in layer-state.json (LayerState), and also when masking
// can't work at all, so that it doesn't ask for a recenter that wouldn't help.
//
// When STAGE itself moves and the runtime says how far, the centre moves back in it by as
// much (moveCentreWithStage) and is saved again.
//
// Without STAGE, or when the recenter key is pressed after STAGE hasn't been located for
// stageWaitNs, the centre is held in the game's space until the next recenter, and moves back by what the runtime
// says a recentre moved that space (moveCentreBack). It isn't saved then: the game's space
// is usually LOCAL, whose origin is a new one at each start.
//
// The headset menu (every mode but off): HeadsetPanel.h has the calls and their order. All
// of them run under m_panelMutex, which xrEndFrame only tries. The mask code never takes
// it, and the panel's code never takes the mask lock: xrEndFrame tells the launcher that the
// menu is off (tellMenuOff) after it let go of m_panelMutex.

#include "FrameHookMasking.h"
#include "CallNext.h"
#include "Counters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace srxr
{
namespace
{
// A step of STAGE in the game's space between two frames that is worth a log line when no
// event announced it (IT-05). Above tracking noise, well below what a recentre does.
constexpr float kJumpM = 0.01f;
constexpr float kJumpRad = 0.0087f;  // half a degree

// The most one frame adds to the time STAGE wasn't located. A longer step between two frames
// is a tracking loss or a pause of the game, which says nothing about STAGE.
constexpr int64_t kMaxLostStepNs = 100000000;

// For the driver (LayerState::reason). The launcher adds what to do, with the real key.
constexpr const char* kFileUnusable = "The saved rig centre can't be read.";
constexpr const char* kNoStage = "The headset doesn't offer a fixed room position, so the rig centre can't be kept between games.";
constexpr const char* kCentreLost = "The game's view was moved and the headset didn't say how far, so the rig centre is lost.";
constexpr const char* kStageNotLocated = "The headset doesn't know where the room is, so the rig centre can't be placed.";

template <typename Pfn>
Pfn resolveSpaces(PFN_xrGetInstanceProcAddr next, XrInstance instance, const char* name)
{
    PFN_xrVoidFunction function = nullptr;
    if (XR_FAILED(next(instance, name, &function))) {
        return nullptr;
    }
    return reinterpret_cast<Pfn>(function);
}

const char* spaceTypeName(XrReferenceSpaceType type)
{
    switch (type) {
    case XR_REFERENCE_SPACE_TYPE_VIEW:
        return "VIEW";
    case XR_REFERENCE_SPACE_TYPE_LOCAL:
        return "LOCAL";
    case XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR:
        return "LOCAL_FLOOR";
    case XR_REFERENCE_SPACE_TYPE_STAGE:
        return "STAGE";
    default:
        return nullptr;
    }
}

bool sameSpace(const GameSpace& a, const GameSpace& b)
{
    const detection::Pose& p = a.poseInReferenceSpace;
    const detection::Pose& q = b.poseInReferenceSpace;
    return a.type == b.type && p.position.x == q.position.x && p.position.y == q.position.y && p.position.z == q.position.z &&
           p.orientation.x == q.orientation.x && p.orientation.y == q.orientation.y && p.orientation.z == q.orientation.z &&
           p.orientation.w == q.orientation.w;
}

struct PoseText {
    char text[64];
};

PoseText describe(const std::optional<detection::Pose>& pose)
{
    PoseText out;
    if (!pose) {
        std::snprintf(out.text, sizeof(out.text), "not located");
        return out;
    }
    const detection::Vec3 forward = detection::rotate(pose->orientation, {0.0f, 0.0f, -1.0f});
    const float yawDeg = std::atan2(-forward.x, -forward.z) * 180.0f / 3.14159265f;
    std::snprintf(out.text, sizeof(out.text), "%.3f, %.3f, %.3f m yaw %.1f deg", pose->position.x, pose->position.y, pose->position.z, yawDeg);
    return out;
}

void noteCaught(FrameHookLayer::EntryPoint where) noexcept
{
    try {
        activeLayer().noteCaughtException(where);
    } catch (...) {
    }
}

XrResult XRAPI_CALL hookPollEvent(XrInstance instance, XrEventDataBuffer* eventData)
{
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::PollEvent);
    try {
        return activeLayer().pollEvent(instance, eventData);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::PollEvent);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}

XrResult XRAPI_CALL hookCreateReferenceSpace(XrSession session, const XrReferenceSpaceCreateInfo* createInfo, XrSpace* space)
{
    diagnostics::armCrashGuard();
    diagnostics::count(diagnostics::Count::CreateReferenceSpace);
    try {
        return activeLayer().createReferenceSpace(session, createInfo, space);
    } catch (const std::exception&) {
        noteCaught(FrameHookLayer::EntryPoint::CreateReferenceSpace);
        return XR_ERROR_RUNTIME_FAILURE;
    }
}
}  // namespace

// --- Setup ------------------------------------------------------------------------------

void FrameHookLayer::clearSpaceHooks() noexcept
{
    m_panelHooks.store(false, std::memory_order_release);
    m_sessionHooks.store(false, std::memory_order_release);
    m_nextPollEvent.store(nullptr, std::memory_order_release);
    m_nextCreateReferenceSpace.store(nullptr, std::memory_order_release);
    m_nextEnumerateReferenceSpaces.store(nullptr, std::memory_order_release);
    m_nextDestroySpace.store(nullptr, std::memory_order_release);
    m_nextLocateSpace.store(nullptr, std::memory_order_release);
    m_nextGetSystemProperties.store(nullptr, std::memory_order_release);
}

void FrameHookLayer::configureSpaces(PFN_xrGetInstanceProcAddr next, XrInstance instance, LayerMode mode) noexcept
{
    try {
        const bool mask = mode == LayerMode::Mask;
        bool panel = preparePanel();
        startRigAnchorStore(mask);
        bool store = false;
        {
            std::lock_guard<std::mutex> lock(m_maskMutex);
            store = m_rigAnchorStore != nullptr;
        }
        if (!mask && (panel || store)) {
            m_nextCreateSession.store(resolveSpaces<PFN_xrCreateSession>(next, instance, "xrCreateSession"));
            m_nextDestroySession.store(resolveSpaces<PFN_xrDestroySession>(next, instance, "xrDestroySession"));
            if (m_nextCreateSession.load() == nullptr || m_nextDestroySession.load() == nullptr) {
                panel = false;
                store = false;
                m_log.writeOutsideFrame("Headset menu unavailable: xrCreateSession or xrDestroySession not found downstream");
            }
        }
        if (!mask && !panel && !store) {
            return;
        }
        m_sessionHooks.store(!mask, std::memory_order_release);
        if (!mask && panel) {
            // Passed on at once; only the thread is noted. Missing: the thread check says unknown.
            m_nextReleaseSwapchainImage.store(resolveSpaces<PFN_xrReleaseSwapchainImage>(next, instance, "xrReleaseSwapchainImage"));
        }
        m_nextPollEvent.store(resolveSpaces<PFN_xrPollEvent>(next, instance, "xrPollEvent"));
        m_nextCreateReferenceSpace.store(resolveSpaces<PFN_xrCreateReferenceSpace>(next, instance, "xrCreateReferenceSpace"));
        m_nextEnumerateReferenceSpaces.store(resolveSpaces<PFN_xrEnumerateReferenceSpaces>(next, instance, "xrEnumerateReferenceSpaces"));
        m_nextDestroySpace.store(resolveSpaces<PFN_xrDestroySpace>(next, instance, "xrDestroySpace"));
        m_nextLocateSpace.store(resolveSpaces<PFN_xrLocateSpace>(next, instance, "xrLocateSpace"));
        if (panel) {
            m_nextGetSystemProperties.store(resolveSpaces<PFN_xrGetSystemProperties>(next, instance, "xrGetSystemProperties"));
            m_panelXr.enumerateSwapchainFormats = resolveSpaces<PFN_xrEnumerateSwapchainFormats>(next, instance, "xrEnumerateSwapchainFormats");
            m_panelXr.createSwapchain = resolveSpaces<PFN_xrCreateSwapchain>(next, instance, "xrCreateSwapchain");
            m_panelXr.destroySwapchain = resolveSpaces<PFN_xrDestroySwapchain>(next, instance, "xrDestroySwapchain");
            m_panelXr.enumerateSwapchainImages = resolveSpaces<PFN_xrEnumerateSwapchainImages>(next, instance, "xrEnumerateSwapchainImages");
            m_panelXr.acquireSwapchainImage = resolveSpaces<PFN_xrAcquireSwapchainImage>(next, instance, "xrAcquireSwapchainImage");
            m_panelXr.waitSwapchainImage = resolveSpaces<PFN_xrWaitSwapchainImage>(next, instance, "xrWaitSwapchainImage");
            m_panelXr.releaseSwapchainImage = resolveSpaces<PFN_xrReleaseSwapchainImage>(next, instance, "xrReleaseSwapchainImage");
            m_panelHooks.store(true, std::memory_order_release);
            m_log.writeOutsideFrame("Headset menu on: the session calls, xrReleaseSwapchainImage and xrPollEvent are hooked too; the launcher is looked for every %.1f s",
                static_cast<double>(m_settings.panelLookupIntervalNs) / 1.0e9);
        }
    } catch (...) {
        // Masking goes on without STAGE, and there is no menu.
        noteCaughtException(EntryPoint::CreateApiLayerInstance);
        clearSpaceHooks();
    }
}

bool FrameHookLayer::preparePanel()
{
    m_panelMissing = panel::PanelError{};
    if (!m_settings.makePanelShareOs || !m_settings.makePanelPicture) {
        m_panelMissing.set("this build has no menu");
        return false;
    }
    if (m_panel) {
        return true;  // the instance before this one made it
    }
    panel::PanelError error;
    std::unique_ptr<panel::PanelShareOs> os = m_settings.makePanelShareOs(error);
    std::unique_ptr<panel::PanelPicture> picture = os ? m_settings.makePanelPicture() : nullptr;
    if (!os || !picture) {
        m_panelMissing.set("%s", error.text[0] != '\0' ? error.text : "this build or platform has no menu");
        m_log.writeOutsideFrame("Headset menu unavailable: %s", m_panelMissing.text);
        return false;
    }
    panel::PanelOptions options;
    options.lookupIntervalNs = m_settings.panelLookupIntervalNs;
    m_panel = std::make_unique<panel::HeadsetPanel>(options, std::move(os), std::move(picture), [this](const char* line) {
        if (m_panelLogWaits) {
            m_log.writeOutsideFrame("%s", line);
        } else {
            m_log.write("%s", line);
        }
    });
    return true;
}

void FrameHookLayer::startRigAnchorStore(bool mask)
{
    if (!m_settings.rigAnchorFile) {
        return;  // no file (unit tests unless they set one)
    }
    RigAnchorFile file = m_settings.rigAnchorFile();
    if (!file.read || !file.write) {
        return;
    }
    LayerStateFile state = m_settings.layerStateFile ? m_settings.layerStateFile() : LayerStateFile{};
    if (!mask && !state.write) {
        return;
    }
    auto store = std::make_unique<RigAnchorStore>(std::move(file), std::move(state), [this](const std::string& line) { m_log.writeOutsideFrame("%s", line.c_str()); });
    if (m_settings.rigAnchorThread) {
        std::string error = "the layer's DLL can't be kept loaded";
        if (!m_settings.pinModule() || !store->start(error)) {
            // Without the thread the store still writes when it is stopped.
            m_log.writeOutsideFrame("Rig centre: written only when the game closes OpenXR (no writer thread: %s)", error.c_str());
        }
    }
    std::lock_guard<std::mutex> lock(m_maskMutex);
    m_rigAnchorStore = std::move(store);
}

void FrameHookLayer::stopRigAnchorStore() noexcept
{
    std::unique_ptr<RigAnchorStore> store;
    try {
        std::lock_guard<std::mutex> lock(m_maskMutex);  // the frame path uses it under this lock
        store = std::move(m_rigAnchorStore);
    } catch (...) {
        // Locking failed: nothing to take. The store's own destructor still stops it.
    }
    if (store) {
        store->stop();
    }
}

void FrameHookLayer::pollRigAnchor()
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    if (m_rigAnchorStore) {
        m_rigAnchorStore->poll();
    }
}

PFN_xrVoidFunction FrameHookLayer::spaceHook(const char* name) const
{
    const bool mask = m_mode.load(std::memory_order_acquire) == LayerMode::Mask;
    if (name == nullptr || (!mask && !m_panelHooks.load(std::memory_order_acquire))) {
        return nullptr;
    }
    if (std::strcmp(name, "xrPollEvent") == 0 && m_nextPollEvent.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookPollEvent);
    }
    // Which space the game draws in only matters to the masks.
    if (mask && std::strcmp(name, "xrCreateReferenceSpace") == 0 && m_nextCreateReferenceSpace.load() != nullptr) {
        return reinterpret_cast<PFN_xrVoidFunction>(&hookCreateReferenceSpace);
    }
    return nullptr;
}

// --- What the game's calls say ----------------------------------------------------------------

XrResult FrameHookLayer::pollEvent(XrInstance instance, XrEventDataBuffer* eventData)
{
    const PFN_xrPollEvent next = m_nextPollEvent.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, instance, eventData);
    }
    const XrResult result = callNext(next, instance, eventData);
    // The game gets the event as it is; the layer only looks at it. XR_EVENT_UNAVAILABLE is
    // a success code that leaves the buffer alone.
    if (result != XR_SUCCESS || eventData == nullptr || eventData->type != XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
        return result;
    }
    try {
        XrEventDataReferenceSpaceChangePending event;
        std::memcpy(&event, eventData, sizeof(event));
        SpaceChange change;
        change.session = event.session;
        change.type = event.referenceSpaceType;
        change.changeTime = event.changeTime;
        change.poseValid = event.poseValid == XR_TRUE;
        if (change.poseValid) {
            change.poseInPreviousSpace = toPose(event.poseInPreviousSpace);
        }
        m_spaces.noteChange(change);
    } catch (...) {
        noteCaughtException(EntryPoint::PollEvent);
    }
    return result;
}

XrResult FrameHookLayer::createReferenceSpace(XrSession session, const XrReferenceSpaceCreateInfo* createInfo, XrSpace* space)
{
    const PFN_xrCreateReferenceSpace next = m_nextCreateReferenceSpace.load(std::memory_order_acquire);
    if (next == nullptr) {
        return XR_ERROR_FUNCTION_UNSUPPORTED;  // unreachable: handed out only when next exists
    }
    if (diagnostics::layerFaulted()) {
        return callNext(next, session, createInfo, space);
    }
    const XrResult result = callNext(next, session, createInfo, space);
    if (XR_FAILED(result) || createInfo == nullptr || space == nullptr) {
        return result;
    }
    try {
        m_spaces.noteCreated(*space, GameSpace{createInfo->referenceSpaceType, toPose(createInfo->poseInReferenceSpace)});
    } catch (...) {
        noteCaughtException(EntryPoint::CreateReferenceSpace);
    }
    return result;
}

// --- The layer's own spaces ---------------------------------------------------------------------

bool FrameHookLayer::listReferenceSpaces(XrSession session)
{
    const PFN_xrEnumerateReferenceSpaces enumerate = m_nextEnumerateReferenceSpaces.load(std::memory_order_acquire);
    if (enumerate == nullptr) {
        m_log.writeOutsideFrame("Reference spaces: xrEnumerateReferenceSpaces not found downstream");
        return false;
    }
    uint32_t count = 0;
    std::vector<XrReferenceSpaceType> types;  // session start only
    XrResult result = enumerate(session, 0, &count, nullptr);
    if (XR_SUCCEEDED(result) && count > 0) {
        types.assign(count, XR_REFERENCE_SPACE_TYPE_MAX_ENUM);
        result = enumerate(session, count, &count, types.data());
    }
    if (XR_FAILED(result)) {
        m_log.writeOutsideFrame("Reference spaces: xrEnumerateReferenceSpaces failed (XrResult %d)", static_cast<int>(result));
        return false;
    }
    if (count < types.size()) {
        types.resize(count);
    }
    std::string names;
    bool stage = false;
    for (const XrReferenceSpaceType type : types) {
        const char* name = spaceTypeName(type);
        names += names.empty() ? "" : ", ";
        names += name != nullptr ? std::string(name) : std::to_string(static_cast<int>(type));
        stage = stage || type == XR_REFERENCE_SPACE_TYPE_STAGE;
    }
    m_log.writeOutsideFrame("Reference spaces the runtime offers: %s", names.empty() ? "none" : names.c_str());
    return stage;
}

XrSpace FrameHookLayer::createOwnSpace(XrSession session, XrReferenceSpaceType type, XrResult& result)
{
    const PFN_xrCreateReferenceSpace create = m_nextCreateReferenceSpace.load(std::memory_order_acquire);
    if (create == nullptr || m_nextDestroySpace.load() == nullptr || m_nextLocateSpace.load() == nullptr) {
        result = XR_ERROR_FUNCTION_UNSUPPORTED;
        return XR_NULL_HANDLE;
    }
    XrReferenceSpaceCreateInfo info{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    info.referenceSpaceType = type;
    info.poseInReferenceSpace.orientation.w = 1.0f;
    XrSpace space = XR_NULL_HANDLE;
    result = create(session, &info, &space);
    return XR_SUCCEEDED(result) ? space : XR_NULL_HANDLE;
}

void FrameHookLayer::destroyOwnSpace(XrSpace& space, bool sessionExists) noexcept
{
    const PFN_xrDestroySpace destroy = m_nextDestroySpace.load(std::memory_order_acquire);
    if (space != XR_NULL_HANDLE && sessionExists && destroy != nullptr) {
        destroy(space);  // a failure can't be helped: the session's end frees it
    }
    space = XR_NULL_HANDLE;
}

std::optional<detection::Pose> FrameHookLayer::locate(XrSpace space, XrSpace base, XrTime time) const
{
    const PFN_xrLocateSpace next = m_nextLocateSpace.load(std::memory_order_acquire);
    if (next == nullptr || space == XR_NULL_HANDLE || base == XR_NULL_HANDLE) {
        return std::nullopt;
    }
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    constexpr XrSpaceLocationFlags kNeeded = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if (XR_FAILED(next(space, base, time, &location)) || (location.locationFlags & kNeeded) != kNeeded) {
        return std::nullopt;
    }
    detection::Pose pose = toPose(location.pose);
    if (!detection::isFinite(pose) || !detection::normalized(pose.orientation, pose.orientation)) {
        return std::nullopt;
    }
    return pose;
}

// --- The rig's centre (all under the mask lock) -----------------------------------------------------

void FrameHookLayer::startRigCentre(XrSession session, bool stageListed)
{
    MaskSession& m = *m_mask;
    XrResult result = XR_SUCCESS;
    if (stageListed) {
        m.stage = createOwnSpace(session, XR_REFERENCE_SPACE_TYPE_STAGE, result);
    }
    const RigAnchorStore::Loaded saved = m_rigAnchorStore ? m_rigAnchorStore->load() : RigAnchorStore::Loaded{};
    if (m.stage == XR_NULL_HANDLE) {
        if (stageListed) {
            m_log.writeOutsideFrame("Rig centre: STAGE could not be created (XrResult %d)", static_cast<int>(result));
        }
        m_log.writeOutsideFrame("Rig centre: held in the game's space, because the layer has no STAGE space; it isn't kept after a restart, so press the "
                                "recenter key once in each session");
        m.centreInGame = true;
        m.centreNeeded = kNoStage;
    } else {
        m.centreLoaded = saved.anchor.has_value() && m.rig.set(*saved.anchor);
        m.centreNeeded = saved.unusable ? kFileUnusable : nullptr;
        m_log.writeOutsideFrame("Rig centre: held in STAGE, %s%s", m.centreLoaded ? "the saved one at " : "not set yet",
            m.centreLoaded ? describe(saved.anchor).text : "");
    }
    if (m.centreNeeded != nullptr) {
        m_log.writeOutsideFrame("No masks until the recenter key is pressed: %s", m.centreNeeded);
    }
}

LayerState FrameHookLayer::centreState() const
{
    const MaskSession& m = *m_mask;
    LayerState state;
    state.running = true;
    if (m.state == MaskState::FellBack) {
        state.centre = LayerState::Centre::Off;
        state.reason = m.offReason;
    } else if (m_settings.maskOffWaitNs > 0 && m.unmaskableNs >= m_settings.maskOffWaitNs) {
        state.centre = LayerState::Centre::Off;
        state.reason = m.unmaskableReason;
    } else if (!m.rig.isSet()) {
        state.centre = m.centreNeeded != nullptr ? LayerState::Centre::Needed : LayerState::Centre::Default;
        state.reason = m.centreNeeded != nullptr ? m.centreNeeded : "";
    } else if (m.stageLost && !m.anchorReady && m.stageLostNs >= m_settings.stageWaitNs) {
        state.centre = LayerState::Centre::Needed;
        state.reason = kStageNotLocated;
    } else {
        state.centre = m.recenters > 0 ? LayerState::Centre::Set : LayerState::Centre::Restored;
    }
    return state;
}

void FrameHookLayer::reportCentre(bool onFramePath)
{
    MaskSession& m = *m_mask;
    const LayerState state = centreState();
    // Reasons are literals or m.offReason, so the pointers tell them apart.
    if (!m_rigAnchorStore || (m.reported.running && state.centre == m.reported.centre && state.reason == m.reported.reason)) {
        return;
    }
    if (!onFramePath) {
        m_rigAnchorStore->report(state);
    } else if (!m_rigAnchorStore->tryReport(state)) {
        return;  // next frame
    } else if (state.centre == LayerState::Centre::Needed || (state.centre == LayerState::Centre::Off && m.state != MaskState::FellBack)) {
        m_log.write("No masks for now: %s", state.reason);  // a fallback has its own line
    } else if (m.reported.centre == LayerState::Centre::Off) {
        m_log.write("Frames can be masked again");
    }
    m.reported = state;
}

void FrameHookLayer::noteFrameForLauncher(XrTime displayTime, bool masked, uint32_t reasons)
{
    MaskSession& m = *m_mask;
    // Got as far as the centre or the mesh: with those, this frame would have its masks.
    constexpr uint32_t kMaskable = UnmaskedReason::RigNotLocated | UnmaskedReason::CentreNeeded | UnmaskedReason::NoMasks;
    // Says nothing about the game: tracking is lost, the layer was busy, or there is no 3D
    // view now (the game is loading, or nobody wears the headset).
    constexpr uint32_t kNoAnswer = UnmaskedReason::ViewsInvalid | UnmaskedReason::LockBusy | UnmaskedReason::NoProjectionLayer;
    if (masked || (reasons & kMaskable) != 0) {
        m.unmaskableNs = 0;
    } else if ((reasons & kNoAnswer) == 0) {
        if (m.endedTime != 0) {  // the first frame has none to count from
            m.unmaskableNs += std::clamp<int64_t>(displayTime - m.endedTime, 0, kMaxLostStepNs);
        }
        if (m.reported.centre != LayerState::Centre::Off) {  // then fixed, so mixed causes don't rewrite the file every frame
            if ((reasons & (UnmaskedReason::ViewCount | UnmaskedReason::LocateNotStereo)) != 0) {
                m.unmaskableReason = "Masking is off in this game: it draws more than one picture per eye (quad views or foveated rendering).";
            } else if ((reasons & UnmaskedReason::TooManyLayers) != 0) {
                m.unmaskableReason = "Masking is off in this game: it shows too many layers at once.";
            } else {
                m.unmaskableReason = "Masking is off in this game: its eye pictures can't be masked.";
            }
        }
    }
    m.endedTime = displayTime;
    reportCentre(true);
}

void FrameHookLayer::endRigCentre(bool sessionExists)
{
    MaskSession& m = *m_mask;
    if (m.saveCentre && m_rigAnchorStore && m.rig.anchor()) {
        m_rigAnchorStore->save(*m.rig.anchor());  // the frame path never got the lock
    }
    for (; m.stageNoteCount > 0; m.dropFirstStageNote()) {
        writeStageNote(m.stageNotes[0], false);
    }
    if (m_rigAnchorStore && m.reported.running) {
        LayerState ended = centreState();
        ended.running = false;
        m_rigAnchorStore->report(ended);
        m_rigAnchorStore->poll();  // now: a game may exit right after its session, before the thread runs
    }
    destroyOwnSpace(m.stage, sessionExists);
}

// A centre held in the game's space, when that space was moved, so the centre moves the other way in it and
// stays where it was in the room.
//
// OpenXR 1.1, section 7.1 (XrEventDataReferenceSpaceChangePending): poseInPreviousSpace is
// "the position and orientation of the new reference space's natural origin within the
// natural reference frame of its previous space", and it "must not incorporate any origin
// offsets specified by the application during calls to xrCreateReferenceSpace". So with
//   P: poseInPreviousSpace,     a point in the old space = P * the same point in the new one
//   O: the game's own offset,   a point in the reference space = O * the point in the game's space
// the centre goes from A to inverse(O) * inverse(P) * O * A.
void FrameHookLayer::moveCentreBack(const SpaceChange& change)
{
    MaskSession& m = *m_mask;
    if (!m.rig.isSet() || (m.gameSpace && m.gameSpace->type != change.type)) {
        return;  // nothing to hold, or another space than the one the game draws in
    }
    const char* name = spaceTypeName(change.type);
    name = name != nullptr ? name : "a reference space";
    if (m.gameSpace && change.poseValid) {
        detection::Pose offset = m.gameSpace->poseInReferenceSpace;
        detection::Pose moved = change.poseInPreviousSpace;
        if (detection::normalized(offset.orientation, offset.orientation) && detection::normalized(moved.orientation, moved.orientation) &&
            m.rig.set(detection::compose(detection::inverse(offset),
                detection::compose(detection::inverse(moved), detection::compose(offset, *m.rig.anchor()))))) {
            m_log.write("Reference space change: %s moved, new origin in the old one %s; the rig's centre was moved back by as much", name,
                describe(moved).text);
            return;
        }
    }
    loseCentre("Rig centre lost: the game's space moved, and how far isn't known; no masks until the recenter key");
}

// STAGE itself moved (a new room setup, say): the same rule for a centre held in it. The
// layer's own STAGE has no offset, so the centre goes from A to inverse(P) * A.
void FrameHookLayer::moveCentreWithStage(const SpaceChange& change)
{
    MaskSession& m = *m_mask;
    if (!m.rig.isSet() || change.type != XR_REFERENCE_SPACE_TYPE_STAGE) {
        return;
    }
    detection::Pose moved = change.poseInPreviousSpace;
    if (change.poseValid && detection::normalized(moved.orientation, moved.orientation) &&
        m.rig.set(detection::compose(detection::inverse(moved), *m.rig.anchor()))) {
        m.saveCentre = true;
        m_log.write("Rig centre: STAGE moved, new origin in the old one %s; the centre was moved back by as much and is saved", describe(moved).text);
        return;
    }
    m_log.write("Rig centre: STAGE moved, and how far isn't known; the centre may be off, press the recenter key");
}

void FrameHookLayer::loseCentre(const char* line)
{
    MaskSession& m = *m_mask;
    m.rig = detection::RigAnchor{};
    m.saveCentre = false;
    m.centreNeeded = kCentreLost;
    m_log.write("%s", line);
}

// What the game draws in, looked up again when it uses another handle, or when it created a
// space since: the runtime may give a new space the handle of one the game destroyed.
void FrameHookLayer::followGameSpace()
{
    MaskSession& m = *m_mask;
    const uint64_t created = m_spaces.createdCount();
    bool moved = m.viewSpace != m.centreSpace;
    std::optional<GameSpace> now;
    bool known = false;
    if (moved || !m.gameSpaceKnown || created != m.spacesSeen) {
        known = m_spaces.tryDescribe(m.viewSpace, now);
    }
    if (known && !moved && m.gameSpaceKnown) {
        moved = now && (!m.gameSpace || !sameSpace(*now, *m.gameSpace));  // the same handle, another space
        if (!moved) {
            now = m.gameSpace;  // SpaceWatch may have forgotten it since
        }
    }
    if (moved) {
        if (m.centreInGame && m.rig.isSet() && !m.carryPending) {
            m.carryPending = true;
            m.carryFrom = m.gameSpaceKnown ? m.gameSpace : std::nullopt;
        }
        m.centreSpace = m.viewSpace;
        m.gameSpaceKnown = false;
        m.gameSpace.reset();
        m.stageInGame.reset();
        m.rig.forgetHeldPose();  // a pose held in the old space is wrong here
    }
    if (known) {
        m.gameSpaceKnown = true;
        m.gameSpace = now;
        m.spacesSeen = created;
    }
    if (!m.carryPending || !m.gameSpaceKnown) {
        return;
    }
    // Two spaces of one type differ only by the game's offsets: a point in the reference
    // space = O * the point in the game's space, for the old O and for the new.
    m.carryPending = false;
    if (m.carryFrom && m.gameSpace && m.carryFrom->type == m.gameSpace->type) {
        detection::Pose from = m.carryFrom->poseInReferenceSpace;
        detection::Pose to = m.gameSpace->poseInReferenceSpace;
        if (detection::normalized(from.orientation, from.orientation) && detection::normalized(to.orientation, to.orientation) &&
            m.rig.set(detection::compose(detection::inverse(to), detection::compose(from, *m.rig.anchor())))) {
            m_log.write("Rig centre: the game draws in another space of the same type; the centre was carried over");
            return;
        }
    }
    loseCentre("Rig centre lost: the game draws in another space, and how the two lie isn't known; no masks until the recenter key");
}

void FrameHookLayer::latchRigCentre()
{
    MaskSession& m = *m_mask;
    const bool inStage = m.stage != XR_NULL_HANDLE;
    followGameSpace();

    // Recentres this frame's display time has reached. xrLocateSpace respects them from
    // their change time on, so the held pose goes at the same frame.
    SpaceChange due[SpaceWatch::kChanges];
    const uint32_t dueCount = m.gameSpaceKnown ? m_spaces.takeDue(m.changesHandled, m.session, m.viewsTime, due) : 0;
    for (uint32_t i = 0; i < dueCount; ++i) {
        ++m.spaceChanges;
        diagnostics::stamp(diagnostics::Moment::SpaceChanged, m_clock());
        if (inStage) {
            m.rig.forgetHeldPose();
            m.addStageNote({StageNote::Kind::Change, due[i], m.stageInGame, std::nullopt});
        }
        if (m.centreInGame) {
            moveCentreBack(due[i]);
        } else {
            moveCentreWithStage(due[i]);
        }
    }

    const std::optional<detection::Pose> stage = inStage ? locate(m.stage, m.viewSpace, m.viewsTime) : std::nullopt;
    if (inStage) {
        noteStage(stage, dueCount > 0);
        if (stage) {
            m.stageLostNs = 0;
        } else if (m.stageLost) {
            m.stageLostNs += std::clamp<int64_t>(m.viewsTime - std::max(m.latchedTime, m.endedTime), 0, kMaxLostStepNs);
        }
        m.stageLost = !stage.has_value();
        m.latchedTime = m.viewsTime;
    }

    const uint32_t requests = m_recenterRequests.load(std::memory_order_acquire);
    bool recentered = false;
    if (requests != m.recenterHandled) {
        // The head of this frame's views (valid and fresh: the caller checked), midway
        // between the eyes and turned as eye 0. RigAnchor levels it.
        const detection::Pose head{m.eyePose[0].orientation, (m.eyePose[0].position + m.eyePose[1].position) * 0.5f};
        // STAGE whenever it is there. The game's space only without one, or once STAGE has
        // been lost for so long that waiting on would leave the key dead.
        const bool inGame = !stage && (!inStage || m.stageLostNs >= m_settings.stageWaitNs);
        if ((stage || inGame) && m.rig.recenter(head, inGame ? detection::identityPose() : *stage)) {
            m.recenterHandled = requests;
            ++m.recenters;
            m.centreInGame = inGame;
            m.carryPending = false;  // the new one is in the space of now
            m.saveCentre = !inGame;  // an earlier one still waiting is replaced either way
            recentered = true;
        } else if (m.recenterWaitLogged != requests &&
                   m_log.write("Recenter request %u waits: the runtime doesn't say where STAGE is; the masks move once it does, or after %.0f s in the game's space", requests,
                       static_cast<double>(m_settings.stageWaitNs) / 1.0e9)) {
            m.recenterWaitLogged = requests;
        }
    }

    if (m.carryPending) {
        m.anchorReady = false;  // the space couldn't be looked up in this frame
    } else if (m.rig.isSet()) {
        const std::optional<detection::Pose> pose = m.rig.rigPoseInGame(m.centreInGame ? detection::identityPose() : stage);
        m.anchorReady = pose.has_value();
        if (pose) {
            m.anchor = *pose;
            m.anchorSet = true;
        }
    } else {
        m.anchorReady = m.anchorSet && m.centreNeeded == nullptr;  // box_anchor's place
    }
    if (recentered) {
        m_log.write("Masks recentered on the driver: position %s in the game's space%s", describe(m.anchor).text, !m.centreInGame ? ", held in STAGE"
            : inStage         ? ", held there and not saved: STAGE isn't located; press the recenter key again once it is"
                              : "");
    }
    if (m.saveCentre && (!m_rigAnchorStore || m_rigAnchorStore->trySave(*m.rig.anchor()))) {
        m.saveCentre = false;
    }
    // One line a frame: the log drops lines that come too fast, and IT-05 needs these.
    if (m.stageNoteCount > 0 && (m.stageNotes[0].kind != StageNote::Kind::Change || m.stageNotes[0].after) && writeStageNote(m.stageNotes[0], true)) {
        m.dropFirstStageNote();
    }
}

// What IT-05 reads: where STAGE is in the game's space, first and around each recentre.
void FrameHookLayer::noteStage(const std::optional<detection::Pose>& stage, bool announced)
{
    MaskSession& m = *m_mask;
    if (!stage) {
        return;  // a change waits for the next located frame
    }
    bool explained = announced;
    for (uint32_t i = 0; i < m.stageNoteCount; ++i) {
        StageNote& note = m.stageNotes[i];
        if (note.kind == StageNote::Kind::Change && !note.after) {
            note.after = stage;
            explained = true;
        }
    }
    if (!m.stageInGame) {
        m.addStageNote({StageNote::Kind::Located, {}, std::nullopt, stage});
    } else if (!explained) {
        float movedM = 0.0f;
        float turnedRad = 0.0f;
        mask::poseDifference(*m.stageInGame, *stage, movedM, turnedRad);
        if (movedM > kJumpM || turnedRad > kJumpRad) {
            m.addStageNote({StageNote::Kind::Jump, {}, m.stageInGame, stage});
        }
    }
    m.stageInGame = stage;
}

bool FrameHookLayer::writeStageNote(const StageNote& note, bool onFramePath)
{
    const PoseText before = describe(note.before);
    const PoseText after = describe(note.after);
    char line[LayerLog::kLineBytes];
    if (note.kind == StageNote::Kind::Change) {
        const char* name = spaceTypeName(note.change.type);
        const PoseText origin = describe(note.change.poseInPreviousSpace);
        std::snprintf(line, sizeof(line), "Reference space change: %s (type %d), new origin in the old one %s | STAGE in the game's space: before %s, after %s",
            name != nullptr ? name : "another", static_cast<int>(note.change.type), note.change.poseValid ? origin.text : "not given", before.text, after.text);
    } else if (note.kind == StageNote::Kind::Jump) {
        std::snprintf(line, sizeof(line), "STAGE jumped in the game's space without a reference space change event: before %s, after %s", before.text, after.text);
    } else {
        std::snprintf(line, sizeof(line), "STAGE in the game's space: %s", after.text);
    }
    if (onFramePath) {
        return m_log.write("%s", line);
    }
    m_log.writeOutsideFrame("%s", line);
    return true;
}

// --- The headset menu ---------------------------------------------------------------------------

std::optional<MenuState> FrameHookLayer::startPanelSession(XrInstance instance, const XrSessionCreateInfo& createInfo, XrSession session)
{
    MenuState menu;
    std::lock_guard<std::mutex> lock(m_panelMutex);
    if (m_panelSession.load() != XR_NULL_HANDLE) {
        return std::nullopt;  // a second session while one runs has no menu
    }
    if (!m_panel || !m_panelHooks.load()) {
        menu.on = false;
        std::snprintf(menu.reason, sizeof(menu.reason), "The headset menu can't start in this game: %.180s.", m_panelMissing.text);
        return menu;
    }
    XrResult result = XR_SUCCESS;
    m_panelView = createOwnSpace(session, XR_REFERENCE_SPACE_TYPE_VIEW, result);
    if (m_panelView == XR_NULL_HANDLE) {
        m_log.writeOutsideFrame("Headset menu off for this session: the VIEW space could not be created (XrResult %d)", static_cast<int>(result));
        menu.on = false;
        std::snprintf(menu.reason, sizeof(menu.reason), "The headset menu can't start in this game: the VIEW space could not be created (XrResult %d).",
            static_cast<int>(result));
        return menu;
    }
    panel::PanelSessionDesc desc;
    const GameGraphics graphics = gameGraphicsOf(createInfo);
    desc.picture.nativeDevice = graphics.device;
    desc.picture.nativeQueue = graphics.queue;
    m_panelAnyThread = graphics.d3d12;
    desc.picture.session = session;
    desc.picture.xr = m_panelXr;
    XrSystemProperties system{XR_TYPE_SYSTEM_PROPERTIES};
    const PFN_xrGetSystemProperties properties = m_nextGetSystemProperties.load(std::memory_order_acquire);
    if (properties != nullptr && XR_SUCCEEDED(properties(instance, createInfo.systemId, &system))) {
        desc.maxLayerCount = system.graphicsProperties.maxLayerCount;
    }
    m_panelThread = PanelThread::Unchecked;
    m_panelThreadLogged = false;
    m_panelThreadId = std::thread::id{};
    m_panelChangesHandled = m_spaces.changeCount();  // earlier ones are not this session's
    m_panelLogWaits = true;
    const bool on = m_panel->startSession(desc);
    m_panelLogWaits = false;
    if (!on) {
        destroyOwnSpace(m_panelView, true);
        menu.on = false;
        std::snprintf(menu.reason, sizeof(menu.reason), "%s", m_panel->offReason().text);
        return menu;
    }
    m_panelSession.store(session, std::memory_order_release);
    m_log.writeOutsideFrame("Headset menu ready: the runtime takes %u layers", desc.maxLayerCount);
    return menu;
}

void FrameHookLayer::tellLauncherAtStart(XrSession session, const std::optional<MenuState>& menu)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    if (!m_rigAnchorStore) {
        return;
    }
    const bool mask = m_mode.load(std::memory_order_acquire) == LayerMode::Mask;
    if (mask ? m_mask->session != session : m_plainSession != XR_NULL_HANDLE) {
        return;  // a second session while one runs: the file stays about the first
    }
    // The menu first: it is written with the centre, as one text.
    if (menu) {
        m_menuOffTold.store(!menu->on, std::memory_order_relaxed);
        m_rigAnchorStore->reportMenu(*menu);
    }
    if (mask) {
        reportCentre(false);  // also when masking fell back before there was a centre
        return;
    }
    m_plainSession = session;
    LayerState state;
    state.running = true;
    state.centre = LayerState::Centre::Off;
    state.reason = m_noMasksReason;
    m_rigAnchorStore->report(state);
}

void FrameHookLayer::tellMenuOff(const MenuState& menu)
{
    std::unique_lock<std::mutex> lock(m_maskMutex, std::try_to_lock);
    if (lock.owns_lock() && (!m_rigAnchorStore || m_rigAnchorStore->tryReportMenu(menu))) {
        m_menuOffTold.store(true, std::memory_order_relaxed);
    }
}

// XR_NULL_HANDLE: whichever it is; its instance was destroyed.
void FrameHookLayer::endPlainSession(XrSession session)
{
    std::lock_guard<std::mutex> lock(m_maskMutex);
    if (m_plainSession == XR_NULL_HANDLE || (session != XR_NULL_HANDLE && session != m_plainSession)) {
        return;
    }
    m_plainSession = XR_NULL_HANDLE;
    if (m_rigAnchorStore) {
        LayerState state;
        state.centre = LayerState::Centre::Off;
        state.reason = m_noMasksReason;
        m_rigAnchorStore->report(state);
        m_rigAnchorStore->poll();  // now, as in endRigCentre
    }
}

void FrameHookLayer::endPanelSession(bool sessionExists)
{
    std::lock_guard<std::mutex> lock(m_panelMutex);
    if (m_panelSession.load() == XR_NULL_HANDLE) {
        return;
    }
    m_panelSession.store(XR_NULL_HANDLE, std::memory_order_release);
    m_menuShown.store(false, std::memory_order_relaxed);
    const panel::PanelStats stats = m_panel->stats();
    m_panelLogWaits = true;
    m_panel->endSession(sessionExists);
    m_panelLogWaits = false;
    destroyOwnSpace(m_panelView, sessionExists);
    m_log.writeOutsideFrame("Headset menu session ended: shown in %llu frames, %llu pictures copied, %llu frames waited for one",
        static_cast<unsigned long long>(stats.framesShown), static_cast<unsigned long long>(stats.picturesCopied),
        static_cast<unsigned long long>(stats.waitingFrames));
}

bool FrameHookLayer::panelThreadAllowed(const XrFrameEndInfo& frame)
{
    if (m_panelAnyThread) {
        return true;
    }
    if (m_panelThread == PanelThread::Other) {
        return false;
    }
    const std::thread::id here = std::this_thread::get_id();
    const XrCompositionLayerProjection* projection = nullptr;
    for (uint32_t i = 0; frame.layers != nullptr && i < frame.layerCount && projection == nullptr; ++i) {
        if (frame.layers[i] != nullptr && frame.layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            projection = reinterpret_cast<const XrCompositionLayerProjection*>(frame.layers[i]);
        }
    }
    if (projection == nullptr || projection->views == nullptr || projection->viewCount == 0) {
        return here == m_panelThreadId;  // no eye images to go by: as in the last frame that had them
    }
    PanelThread found = PanelThread::Same;
    for (uint32_t v = 0; v < projection->viewCount && found != PanelThread::Other; ++v) {
        std::optional<std::thread::id> released;
        if (!m_releases.tryFind(projection->views[v].subImage.swapchain, released)) {
            return false;  // busy: this frame goes without the panel
        }
        if (!released) {
            found = PanelThread::Unknown;
        } else if (*released != here) {
            found = PanelThread::Other;
        }
    }
    if (found == PanelThread::Other) {
        m_panel->turnOff("the game ends its frames on another thread than it draws on");
        m_panelThreadLogged = false;  // logged even when an earlier frame was fine
    }
    m_panelThread = found;
    m_panelThreadId = here;
    return found != PanelThread::Other;
}

const XrFrameEndInfo* FrameHookLayer::addPanel(const XrFrameEndInfo& frame, XrSession session, int64_t nowNs)
{
    SpaceChange due[SpaceWatch::kChanges];
    if (m_spaces.takeDue(m_panelChangesHandled, session, frame.displayTime, due) > 0) {
        m_panel->spaceJumped();
    }
    const bool allowed = panelThreadAllowed(frame);
    if (!m_panelThreadLogged && m_panelThread != PanelThread::Unchecked) {
        const char* line = m_panelThread == PanelThread::Same    ? "Headset menu thread check: same thread"
                           : m_panelThread == PanelThread::Other ? "Headset menu thread check: other thread"
                                                                 : "Headset menu thread check: unknown";
        m_panelThreadLogged = m_log.write("%s", line);  // IT-18 reads it
    }
    if (!allowed) {
        return &frame;
    }
    const XrSpace space = panel::panelSpaceOf(frame);
    std::optional<detection::Pose> head;
    if (m_panel->beginFrame(nowNs, space)) {
        head = locate(m_panelView, space, frame.displayTime);
    }
    return m_panel->addToFrame(frame, head);
}

panel::PanelStats FrameHookLayer::panelStats()
{
    std::lock_guard<std::mutex> lock(m_panelMutex);
    return m_panel ? m_panel->stats() : panel::PanelStats{};
}
}  // namespace srxr
