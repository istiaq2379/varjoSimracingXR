#pragma once

// FrameHook: the OpenXR API layer core (IF-01). This skeleton sits between the
// game and the next layer or runtime, passes every call through unchanged, and
// times the game's xrWaitFrame and xrEndFrame calls. It hooks only
// xrGetInstanceProcAddr, xrWaitFrame, xrEndFrame and xrDestroyInstance; every
// other function goes straight to the next layer or the runtime.
//
// Written from the OpenXR loader specification ("API layer interaction"). No code
// from OpenXR-Layer-Template is copied. XR_NO_PROTOTYPES is defined for this code,
// so it can never call the loader directly: every downstream call goes through a
// function pointer from the next layer.
//
// Once per timing window (a second) the layer writes one line to its log:
//   frames <n> in <span> ms | wait ms mean <a> p99 <b> max <c> | end ms mean <a> p99 <b> max <c> |
//   layer ms per frame mean <a> p99 <b> max <c> | missed <n> | dropped <n>, lock misses <n>, log lines <n>, exceptions <n>
// wait and end are the downstream xrWaitFrame and xrEndFrame. "layer" is this layer's
// own time per frame: each xrEndFrame call's time plus that of the latest xrWaitFrame
// call before it, downstream time excluded. Its p99 is the statistic of the SR-07 CPU
// budget (hook time per frame). A frame whose xrWaitFrame missed the timer lock
// counts only its xrEndFrame time.
// dropped: samples this window couldn't keep because a buffer was full.
// lock misses: hooked calls so far whose timing was skipped because the other hook
// held the timer; each such call loses all of its samples (wait or end, and own time).
// log lines: log lines lost so far because the log queue was full or busy.
// exceptions: exceptions the layer caught so far. The first in each entry point is
// also reported once, with the entry point's name: in the log, and for the entry
// points off the frame path also in the debugger output (never from xrWaitFrame or
// xrEndFrame, where OutputDebugString could stall the frame).
//
// Masking (M3, build step 3, IT-03; SR-01, SR-07, SR-11): in mode mask
// (MaskSettings.h) the layer also hooks xrCreateSession, xrDestroySession,
// xrCreateSwapchain, xrDestroySwapchain, xrAcquireSwapchainImage,
// xrWaitSwapchainImage, xrReleaseSwapchainImage and xrLocateViews, and cuts one hard-coded box into the
// game's frame: alpha 0 inside it, submitted with XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND
// and source alpha, so the Varjo video passthrough shows there. FrameHookMasking.cpp
// has the design; in short:
//   - xrCreateSession: the game's ID3D11Device from XrGraphicsBindingD3D11KHR, a check
//     that the system offers ALPHA_BLEND, the box mesh, MaskRenderer::startSession.
//   - xrCreateSwapchain: the images (the layer enumerates them itself), one render
//     target view each. xrAcquireSwapchainImage and xrWaitSwapchainImage: which image
//     the game holds; the mask only goes into an image acquired and waited.
//   - xrLocateViews: the eye poses and fields of view the game renders this frame with,
//     kept only when located in the space of the previous frame's projection layer.
//   - xrReleaseSwapchainImage: the mask is drawn here, just before the image goes back
//     to the runtime, while the game still owns it. The spec doesn't allow writing to
//     an image after its release, so xrEndFrame is too late. Which eye sits where in
//     which swapchain comes from the previous xrEndFrame's projection layer, so the
//     first frame of a session (and the first after the game changes its layout)
//     passes unmasked.
//   - xrEndFrame: when both eyes of the projection layer were masked this frame with
//     the layout it submits, the layer submits a copy of the game's frame info in
//     layer-owned storage with ALPHA_BLEND and the projection layer's flags plus
//     BLEND_TEXTURE_SOURCE_ALPHA and UNPREMULTIPLIED_ALPHA (colour is left as the game
//     wrote it; with the game's light on, M21, it is multiplied by alpha and the second flag is
//     cleared). Every other frame goes down exactly as the game sent it.
// Any masking error (no D3D11 device, ALPHA_BLEND not offered, a swapchain format
// without alpha, a D3D11 failure, a failed release of a masked image, the runtime
// refusing the masked frame) turns masking off for the rest of the session, logs the
// cause once, and frames pass through unchanged. A frame that merely can't be masked
// (first frame, views not valid, another view configuration, a busy mask lock, ...)
// goes down unchanged and its reason shows in the mask summary line ("unmasked
// because"). The mask lock is held through a draw, so xrLocateViews, xrEndFrame and the
// summary only try it: a miss leaves that frame unmasked and counts a lock miss.
// In modes passthrough (the default) and off none of these calls is hooked, except the
// session calls and xrReleaseSwapchainImage in mode passthrough for the headset menu (below).
//
// Live box (M3): in mode mask the box's centre, size and rotation follow test-mask.cfg
// while the game runs, so the launcher's sliders move the hole without a restart. A
// MaskSettingsWatcher thread (started with masking at instance creation, stopped and
// joined when the instance is destroyed or the layer steps aside) checks the file every
// live_reload_ms and publishes a changed box to a LiveMaskBox (a sequence lock). The
// release hook latches the box once per frame with a non-blocking read and multiplies
// its liveFromStart matrix into clipFromMesh; the mesh uploaded at session start never
// changes, so a new box needs no GPU resource and no allocation. The other settings
// stay as read at instance creation.
// Recenter (SR-01, SR-04): for the instance it times, the layer also runs a RecenterWatcher
// thread that counts and logs the launcher's recenter requests (changes of the file
// recenter.request; the layer reads no keyboard), in every mode but off. The thread starts
// once the log runs and is joined before the log stops. If it can't start, only recenter is
// lost.
//   In mode mask the release hook compares the count with the one its session has handled,
// at the same once-per-frame point where it latches the live box. When they differ, the
// rig's centre becomes the head pose of that frame's views, yaw only, for either box_anchor,
// so both eyes of a frame always use one anchor. A request made while no frame can be masked
// (tracking lost, say) waits for the next that can; several between two frames move the box
// once. Requests counted before a session starts are not applied to it, and each session
// starts from the saved centre, or without one from the configured anchor.
//
// The rig's centre (M5; SR-04, IF-04; FrameHookSpaces.cpp): a recenter request sets it. With
// a STAGE space it is held there, kept in rig-anchor.json and read again at the next session
// start; the masks then follow it instead of box_anchor, also through a recentre of the
// headset. A damaged file or no STAGE means no masks until the next request, and the
// launcher is told in layer-state.json. The layer sees those in the events the game polls (xrPollEvent).
// That file is written in mode passthrough too, with the centre "off", and also says
// whether the headset menu can be shown in this session.
//
// The headset menu (M5; SR-19, IF-12; HeadsetPanel.h): in every mode but off, xrEndFrame adds
// the launcher's menu as one more layer to the frame it submits, the masked copy or the
// game's own. A frame the runtime refuses goes down again without the menu first, and only
// then without the mask, so neither is blamed for the other.
//
// Mask switches (SR-01): a MaskSwitchWatcher runs the same way beside it. It reads the
// launcher's mask-switches.cfg when the instance is created and again when it changes, and
// publishes the switches for maskSwitches(). In mode mask with rig.json's masks, a mask is
// drawn only when it is enabled in rig.json and its group's switch is on (cabin: the rig's
// own masks; wheel: the active wheel's; button box: the active button box's). The mesh is
// built again off the frame path when a switch changes: right after the switches are first
// read at instance creation, then by the rig.json watcher at its next check (live_reload_ms),
// so the new mesh starts at a frame's first draw and both eyes agree. Every mask off is
// no_masks, not a fallback. With live_reload_ms 0 (no rig.json watcher) only the switches
// at instance creation count. The M3 test box (no config folder) belongs to no group, so
// the switches never touch it. If the watcher can't be set up, only later changes, or at
// worst all the switches, are lost (every mask then counts as on); the game and recenter go on.
//
// The DLL stays loaded until the process ends once a watcher thread is about to start: it
// is pinned first (ModulePin.h), so it can't be unloaded under a running thread when the
// xrDestroyInstance hook that joins the threads never runs. If it can't be pinned, neither thread
// starts: recenter is off, and the mask switches are read only when the instance is created.
// The live box's thread follows the same rule: the box then stays as read at instance creation.
//
// Masks from rig.json (M4): when the config folder resolves (FrameHookSettings::
// rigMaskSource), the masks come from rig.json through srxr_config at instance creation
// (RigMasks.h) and the test box's box_* keys are ignored; the live box above then stays
// off. A RigMaskWatcher thread reloads rig.json every live_reload_ms and publishes the
// rebuilt mesh to a MaskMeshStore (LayerMasks.h), which checks it in full. The release
// hook uploads a newer mesh in steps of at most maskUploadBytesPerFrame, one per frame at
// its first draw under a try-lock, into the renderer's second set of buffers (both made at
// session start at the mesh cap), and the draws switch to it at the first draw of the
// frame its last step runs in; nothing is allocated or waited for per frame.
// An empty mesh (every mask off) leaves frames unmasked with reason no_masks. Without a
// config folder (or in unit tests that set no source) the M3 test box and its live box
// are used as before.
//
// SR-11: the game's calls and results always pass through unchanged. If the
// layer's own setup fails (the log can't be opened, xrDestroyInstance can't be
// found downstream, or anything throws), it steps aside for that instance and
// hooks nothing, so every call goes straight to the next layer. A failure while
// a second instance is created leaves the first, timed instance as it was. On Windows the
// cause goes to the debugger output (OutputDebugString; DebugView shows it), since
// the log may be what failed. No exception ever leaves the layer into the loader or
// the game: each is caught, counted and reported, and the downstream result stands.

#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "FrameHookSettings.h"
#include "HandTracking.h"
#include "FrameTimer.h"
#include "HeadsetPanel.h"
#include "LayerLog.h"
#include "LiveMaskBox.h"
#include "MaskSwitchWatcher.h"
#include "MaskSwitches.h"
#include "Recorder.h"
#include "RecenterWatcher.h"
#include "ReleaseWatch.h"
#include "RigAnchorStore.h"
#include "SpaceWatch.h"

namespace srxr
{
class MaskMeshStore;
class MaskSettingsWatcher;
class RigMaskWatcher;

class FrameHookLayer
{
public:
    using ClockNs = int64_t (*)();  // monotonic nanoseconds

    // layerName must match the manifest. Allocates the timer and log queue here,
    // never on the per-frame path.
    FrameHookLayer(std::string layerName, FrameHookSettings settings, ClockNs clock);
    ~FrameHookLayer();

    // The loader entry points, in the order the loader uses them.
    XrResult negotiate(const XrNegotiateLoaderInfo* loaderInfo, const char* layerName, XrNegotiateApiLayerRequest* request);
    XrResult createApiLayerInstance(const XrInstanceCreateInfo* info, const XrApiLayerCreateInfo* layerInfo, XrInstance* instance);
    XrResult getInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function);

    // The hooked calls.
    XrResult waitFrame(XrSession session, const XrFrameWaitInfo* frameWaitInfo, XrFrameState* frameState);
    XrResult endFrame(XrSession session, const XrFrameEndInfo* frameEndInfo);
    XrResult destroyInstance(XrInstance instance);

    // The calls hooked in mode mask only (FrameHookMasking.cpp), but for the two session
    // calls and xrReleaseSwapchainImage, which the headset menu needs in every mode.
    XrResult createSession(XrInstance instance, const XrSessionCreateInfo* createInfo, XrSession* session);
    XrResult destroySession(XrSession session);
    XrResult createSwapchain(XrSession session, const XrSwapchainCreateInfo* createInfo, XrSwapchain* swapchain);
    XrResult destroySwapchain(XrSwapchain swapchain);
    XrResult acquireSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo* acquireInfo, uint32_t* index);
    XrResult waitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo* waitInfo);
    XrResult releaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo* releaseInfo);
    XrResult locateViews(XrSession session, const XrViewLocateInfo* viewLocateInfo, XrViewState* viewState, uint32_t viewCapacityInput,
        uint32_t* viewCountOutput, XrView* views);
    // FrameHookSpaces.cpp. The first in mode mask and with the headset menu, the second in
    // mode mask only. Both only look at what goes by; the game gets it unchanged.
    XrResult pollEvent(XrInstance instance, XrEventDataBuffer* eventData);
    XrResult createReferenceSpace(XrSession session, const XrReferenceSpaceCreateInfo* createInfo, XrSpace* space);

    // The entry points, for counting and reporting caught exceptions.
    enum class EntryPoint : uint32_t {
        Negotiate,
        CreateApiLayerInstance,
        GetInstanceProcAddr,
        WaitFrame,
        EndFrame,
        DestroyInstance,
        CreateSession,
        DestroySession,
        CreateSwapchain,
        DestroySwapchain,
        AcquireSwapchainImage,
        ReleaseSwapchainImage,
        LocateViews,
        WaitSwapchainImage,
        PollEvent,
        CreateReferenceSpace,
    };
    // Counts a caught exception; the first in each entry point is reported once. Never throws.
    void noteCaughtException(EntryPoint where) noexcept;
    uint64_t caughtExceptions() const { return m_caughtExceptions.load(std::memory_order_relaxed); }

    const LayerLog& log() const { return m_log; }

    // Masking, for the log and for tests (UT-15).
    enum class MaskState : uint32_t {
        Inactive,  // mode is not mask, or no session yet
        Armed,     // a session is set up for masking; no frame masked yet
        On,        // frames are being masked
        FellBack,  // masking failed in this session; frames pass through unchanged
    };
    struct MaskStatus {
        LayerMode mode = LayerMode::PassThrough;  // the mode in effect for the latest instance (Off after a mode-off step-aside)
        MaskState state = MaskState::Inactive;
        uint64_t maskedFrames = 0;    // frames submitted with the mask, this session
        uint64_t unmaskedFrames = 0;  // frames submitted unchanged, this session
        uint64_t lockMisses = 0;      // mask lock misses (a frame left unmasked or a summary deferred), this session
        uint32_t unmaskedReasons = 0; // UnmaskedReason bits seen on unmasked frames, this session
        char cause[192] = {};         // why masking fell back, when it did
        // The live box (MaskSettingsWatcher.h): the values in use now, how many boxes
        // were published (the start box counts as 1; 0 before mode mask was configured)
        // and how many of them came from file changes.
        float boxCenterM[3] = {};
        float boxSizeM[3] = {};
        float boxRotationDeg[3] = {};
        uint32_t boxPublishes = 0;
        uint64_t boxReloads = 0;
        // The masks (M4): from rig.json (else the M3 test box), meshes published to the
        // renderer's hand-over store (the first at instance creation counts as 1), rig.json
        // changes applied by the watcher, how often it checks now (0: no watcher), new meshes
        // switched to in this session, and the mesh the session draws now.
        bool rigMasks = false;
        uint64_t meshPublishes = 0;
        uint64_t rigReloads = 0;
        uint32_t rigCheckMs = 0;
        uint64_t switchReloads = 0;  // meshes the rig.json watcher published for the mask switches, the one at instance creation included
        uint64_t meshUploads = 0;
        uint32_t meshVertices = 0;
        uint32_t meshIndices = 0;
        uint32_t meshTurning = 0;    // vertices of it that turn with the steering wheel
        float wheelAngleRad = 0.0f;  // the angle the latest frame used for them
        uint32_t recenters = 0;  // times a recenter request set the rig's centre, this session
        // The rig's centre (FrameHookSpaces.cpp), this session.
        bool stageSpace = false;    // held in the layer's own STAGE space; false: in the game's space
        bool centreSet = false;     // by a recenter request or from the file; false: the masks sit where box_anchor says
        bool centreLoaded = false;  // it was read from rig-anchor.json at session start
        uint32_t spaceChanges = 0;  // reference space changes (recentres) whose time a frame has reached
    };
    // Why a frame went down unmasked (bits; named in the mask summary line).
    struct UnmaskedReason {
        enum : uint32_t {
            NotDrawn = 1u << 0,            // no other reason: first frame, or the layout changed
            NoProjectionLayer = 1u << 1,   // the frame has no projection layer
            ViewCount = 1u << 2,           // the projection layer doesn't have 2 views (quad views)
            TooManyLayers = 1u << 3,       // more composition layers than the layer copies
            ViewsInvalid = 1u << 4,        // xrLocateViews reported no valid position or orientation
            LocateNotStereo = 1u << 5,     // a locate for another view configuration, or not 2 views
            LocateSpace = 1u << 6,         // views located in another space than the projection layer's
            ViewsStale = 1u << 7,          // no usable xrLocateViews in this frame before the release
            LockBusy = 1u << 8,            // the mask lock was busy
            ImageNotWaited = 1u << 9,      // released an image the layer didn't see waited
            SwapchainUntracked = 1u << 10, // which image is released is unknown (too many acquired, a failed release)
            NoMasks = 1u << 11,            // the mesh in use is empty (every rig.json mask off or refused)
            RigNotLocated = 1u << 12,      // the rig has a centre, but the runtime doesn't say where STAGE is
            CentreNeeded = 1u << 13,       // the saved centre or STAGE can't be used: no masks until a recenter request
            Count = 14,
        };
    };
    static const char* unmaskedReasonName(uint32_t bit);
    MaskStatus maskStatus();
    // One live-reload check of the mask settings file now, its lines to the log. The
    // watcher thread does this every live_reload_ms; with FrameHookSettings::
    // maskWatcherThread false there is no thread and tests call this instead. Does
    // nothing without a watcher (not mode mask, live_reload_ms 0, no maskSettingsFile).
    // Never call it on the frame path.
    void pollMaskSettings();
    // The same for rig.json (RigMaskWatcher): one check now, its lines to the log. Does
    // nothing without a rig watcher (masks not from rig.json, live_reload_ms 0). Never
    // call it on the frame path.
    void pollRigMasks();
    // Timing samples skipped because the wait and end hooks ran at the same moment on two threads.
    uint64_t timerLockMisses() const { return m_timerLockMisses.load(std::memory_order_relaxed); }

    // Recenter requests counted so far, over all instances this layer timed. Lock-free.
    uint32_t recenterRequests() const noexcept { return m_recenterRequests.load(std::memory_order_acquire); }
    // One check of the request file now, a request's line to the log. The watcher thread does
    // this every recenterPollMs; with FrameHookSettings::recenterThread false tests call this
    // instead. Does nothing without a watcher (no timed instance, no recenterFile,
    // recenterPollMs 0). Never call it on the frame path.
    void pollRecenter();

    // The launcher's mask switches for the instance this layer times; every mask on without
    // one. Lock-free, so the frame path can call it: once per frame, for one consistent state.
    MaskSwitches maskSwitches() const noexcept { return unpackMaskSwitches(m_maskSwitches.load(std::memory_order_acquire)); }
    // One check of the switches file now, its lines to the log. As pollRecenter, for
    // FrameHookSettings::maskSwitchThread false. Never call it on the frame path.
    void pollMaskSwitches();

    // Writes a new rig centre that is still waiting to rig-anchor.json now. The writer thread
    // does this by itself; for FrameHookSettings::rigAnchorThread false. Never call it on
    // the frame path.
    void pollRigAnchor();

    // The headset menu in this session, for the log and for tests. All zero without one.
    panel::PanelStats panelStats();

private:
    struct MaskSession;  // FrameHookMasking.h
    struct StageNote;    // the same

    // FrameHookSpaces.cpp: the rig's centre in STAGE, and the headset menu.
    void configureSpaces(PFN_xrGetInstanceProcAddr next, XrInstance instance, LayerMode mode) noexcept;  // after configureMasking
    void clearSpaceHooks() noexcept;
    PFN_xrVoidFunction spaceHook(const char* name) const;  // the hook to hand out for name, or nullptr
    bool preparePanel();                                   // true: this layer has a headset menu
    void startRigAnchorStore(bool mask);  // mask false: only when there is a layer-state.json to write
    void stopRigAnchorStore() noexcept;           // writes what is waiting and joins; safe when there is none
    bool listReferenceSpaces(XrSession session);  // to the log; true: STAGE is among them
    XrSpace createOwnSpace(XrSession session, XrReferenceSpaceType type, XrResult& result);
    void destroyOwnSpace(XrSpace& space, bool sessionExists) noexcept;
    std::optional<detection::Pose> locate(XrSpace space, XrSpace base, XrTime time) const;
    // Down to moveCentreWithStage and the two after it: the caller holds the mask lock.
    void startRigCentre(XrSession session, bool stageListed);
    void endRigCentre(bool sessionExists);
    LayerState centreState() const;       // what the launcher should read now, the waits included
    void reportCentre(bool onFramePath);  // to the launcher, when it differs from the last report
    // A frame has ended: whether it could have been masked, for the launcher's "off".
    void noteFrameForLauncher(XrTime displayTime, bool masked, uint32_t reasons);
    void followGameSpace();             // the game may draw in another space than in the frame before
    void loseCentre(const char* line);  // it can't be placed any more: no masks until a recenter
    void latchRigCentre();  // once per frame, before the first draw: where the masks are
    void moveCentreBack(const SpaceChange& change);
    void moveCentreWithStage(const SpaceChange& change);
    void noteStage(const std::optional<detection::Pose>& stage, bool announced);
    bool writeStageNote(const StageNote& note, bool onFramePath);  // false: the log was busy
    // on false: this session has no menu, and why. Empty: another session has it.
    std::optional<MenuState> startPanelSession(XrInstance instance, const XrSessionCreateInfo& createInfo, XrSession session);
    // The launcher's first word of a new session, then the menu going off (xrEndFrame, after
    // it let go of m_panelMutex), then the end of a session in mode passthrough.
    void tellLauncherAtStart(XrSession session, const std::optional<MenuState>& menu);
    void tellMenuOff(const MenuState& menu);
    void endPlainSession(XrSession session);
    void endPanelSession(bool sessionExists);
    // Whether the panel may use the game's immediate context on this thread (ReleaseWatch.h).
    bool panelThreadAllowed(const XrFrameEndInfo& frame);
    // xrEndFrame, holding m_panelMutex: frame itself, or a copy with the menu.
    const XrFrameEndInfo* addPanel(const XrFrameEndInfo& frame, XrSession session, int64_t nowNs);

    bool startLog(const XrInstanceCreateInfo& info);  // false: setup failed, step aside
    // Mask settings and the mask hooks' downstream functions; returns the mode in effect. Never throws.
    LayerMode configureMasking(PFN_xrGetInstanceProcAddr next, XrInstance instance) noexcept;
    void clearMaskHooks() noexcept;
    // configureMasking, mode mask only: the mask list (rig.json, else the test box), its
    // mesh into m_meshStore, and the live box's start value for the test box.
    void prepareMasks();
    // The release hook, once a frame: where the hands are, into the renderer.
    void updateHands(MaskSession& m);
    void updateLight(MaskSession& m);
    void startMaskWatcher();          // configureMasking, mode mask only
    // After startMaskSwitchWatcher, mode mask with rig.json's masks: the mesh again with the
    // switches as first read, when any is off. Never throws.
    void applyStartMaskSwitches() noexcept;
    void stopMaskWatcher() noexcept;  // joins the watcher threads; safe when none runs
    // The hook to hand out for name in mode mask, or nullptr.
    PFN_xrVoidFunction maskHook(const char* name) const;
    void startMaskSession(XrInstance instance, const XrSessionCreateInfo& createInfo, XrSession session, bool stageListed);
    void endMaskSession(const char* why, bool sessionExists);  // takes the mask lock
    void registerSwapchain(XrSession session, const XrSwapchainCreateInfo& createInfo, XrSwapchain swapchain);
    // xrReleaseSwapchainImage: draws into the oldest acquired image if it was waited;
    // true when the layer tracks that image. afterRelease pops it once the release
    // succeeded, or marks the swapchain lost and falls back when it failed.
    bool maskBeforeRelease(XrSwapchain swapchain);
    void afterRelease(XrSwapchain swapchain, XrResult result);
    void noteUnmasked(uint32_t reasons) noexcept;  // this frame can't be masked, and why; lock-free
    void recordUnmaskedReasons(uint32_t reasons) noexcept;  // an unmasked frame's reasons into the window and, first time, the log
    // xrEndFrame: the frame info to send down (the game's, or the layer's masked copy).
    const XrFrameEndInfo* prepareSubmit(XrSession session, const XrFrameEndInfo* frameEndInfo);
    void maskFallback(const char* cause, bool onFramePath);  // caller holds the mask lock
    void writeMaskSummary(diagnostics::FrameWindow& window);
    void startRecenterWatcher() noexcept;  // the timed instance only, once the log runs; a failure costs only recenter
    void stopRecenterWatcher() noexcept;   // joins the thread; safe when none runs
    void startMaskSwitchWatcher() noexcept;  // the same for the mask switches; reads the file once before it returns
    void stopMaskSwitchWatcher() noexcept;   // joins the thread, then every mask is on; safe when none runs
    void stepAside(const char* cause) noexcept;
    bool recordEndFrame(int64_t entered, int64_t before, int64_t after, diagnostics::FrameWindow& window);  // true: a timing window closed
    void startCrashReports(const XrInstanceCreateInfo& info, PFN_xrGetInstanceProcAddr next, XrInstance instance, LayerMode mode) noexcept;
    void tellFault() noexcept;  // after a fault in the layer's own work (CrashReporter.h)
#if defined(SRXR_CRASH_TEST)
    void crashIfAsked();
#endif
    void startRecorder(const XrInstanceCreateInfo& info, LayerMode mode) noexcept;  // without it the game runs the same, unrecorded
    void recordWindow(const diagnostics::FrameWindow& window);                      // frame path, once a window; never waits
    void finishRecorder(bool cleanShutdown) noexcept;                               // joins the thread, writes the run health summary
    void teardown(XrInstance instance, XrResult destroyResult);

    const std::string m_layerName;
    const FrameHookSettings m_settings;
    const ClockNs m_clock;

    std::mutex m_setupMutex;  // instance create and destroy only; never taken per frame

    // The next layer's xrGetInstanceProcAddr for each instance created through this
    // layer, since each instance can have its own chain below this layer. Kept apart
    // from the per-frame path; xrGetInstanceProcAddr takes this lock briefly.
    void rememberChain(XrInstance instance, PFN_xrGetInstanceProcAddr next);
    void forgetChain(XrInstance instance);
    PFN_xrGetInstanceProcAddr nextChain(XrInstance instance);
    std::mutex m_chainMutex;
    std::vector<std::pair<XrInstance, PFN_xrGetInstanceProcAddr>> m_chains;
    PFN_xrGetInstanceProcAddr m_latestNextGetInstanceProcAddr = nullptr;

    // The instance this layer times: set when it is created through this layer,
    // cleared when it is destroyed.
    std::atomic<XrInstance> m_instance{XR_NULL_HANDLE};
    std::atomic<PFN_xrWaitFrame> m_nextWaitFrame{nullptr};
    std::atomic<PFN_xrEndFrame> m_nextEndFrame{nullptr};
    std::atomic<PFN_xrDestroyInstance> m_nextDestroyInstance{nullptr};

    std::mutex m_timerMutex;  // per frame only with try_lock: a busy lock skips the sample
    FrameTimer m_timer;
    std::atomic<uint64_t> m_timerLockMisses{0};

    std::atomic<uint64_t> m_caughtExceptions{0};
    std::atomic<uint32_t> m_reportedEntryPoints{0};  // one bit per EntryPoint already reported

    // Masking (mode mask only). The mode is set at instance creation; the mask hooks'
    // downstream functions are resolved then, and cleared when the instance goes.
    std::atomic<LayerMode> m_mode{LayerMode::PassThrough};
    MaskSettings m_maskSettings;  // written at instance creation, before the hooks are handed out
    std::atomic<PFN_xrCreateSession> m_nextCreateSession{nullptr};
    std::atomic<PFN_xrDestroySession> m_nextDestroySession{nullptr};
    std::atomic<PFN_xrCreateSwapchain> m_nextCreateSwapchain{nullptr};
    std::atomic<PFN_xrDestroySwapchain> m_nextDestroySwapchain{nullptr};
    std::atomic<PFN_xrEnumerateSwapchainImages> m_nextEnumerateSwapchainImages{nullptr};
    std::atomic<PFN_xrAcquireSwapchainImage> m_nextAcquireSwapchainImage{nullptr};
    std::atomic<PFN_xrWaitSwapchainImage> m_nextWaitSwapchainImage{nullptr};
    std::atomic<PFN_xrReleaseSwapchainImage> m_nextReleaseSwapchainImage{nullptr};
    std::atomic<PFN_xrLocateViews> m_nextLocateViews{nullptr};
    std::atomic<PFN_xrEnumerateEnvironmentBlendModes> m_nextEnumerateEnvironmentBlendModes{nullptr};
    // Taken by the mask hooks, briefly (the longest hold is one mask draw, on the game's
    // render thread). Lock order: m_setupMutex before m_maskMutex, never the reverse.
    std::mutex m_maskMutex;
    std::unique_ptr<MaskSession> m_mask;  // allocated in the constructor

    // The live box: written by instance setup (the start box) and the watcher thread,
    // read lock-free by the release hook and maskStatus.
    LiveMaskBox m_liveBox;
    std::mutex m_watcherMutex;  // m_watcher and m_rigWatcher themselves: setup, teardown, the polls; never per frame
    std::unique_ptr<MaskSettingsWatcher> m_watcher;

    // The masks (M4). m_rigMasks and m_rigSource are written at instance creation, before
    // the hooks are handed out. The mesh store is written there and by the rig watcher
    // thread, read by session start and (try_lock only) the release hook.
    bool m_rigMasks = false;
    std::unique_ptr<MaskMeshStore> m_meshStore;  // allocated in the constructor
    std::unique_ptr<RigMaskReader> m_rigReader;  // instance creation until the watcher takes it
    std::optional<MaskFileStamp> m_rigStartStamp;
    std::vector<LayerMask> m_rigStartMasks;  // instance creation: the masks of the first mesh, every group
    MaskOutline m_rigStartOutline;           // and their line, for the outline view
    detection::HandMaskSettings m_rigStartHands;  // and the hands
    detection::GameLightSettings m_rigStartLight;
    bool m_handTracking = false;             // this instance was created with XR_EXT_hand_tracking; as below
    HandTracking::Functions m_handFunctions;  // written at instance creation, before the hooks are handed out
    // The steering angle, for the masks that turn with the wheel. Made at instance creation,
    // then kept; read by the release hook under m_maskMutex.
    std::unique_ptr<wheel::WheelShareOs> m_wheelOs;
    std::unique_ptr<wheel::WheelShareReader> m_wheel;
    // The headset menu is in the game's frames: the rig.json watcher checks more often
    // (FrameHookSettings::menuRigCheckMs). Stored by xrEndFrame, read by that thread,
    // so declared before it.
    std::atomic<bool> m_menuShown{false};
    std::unique_ptr<RigMaskWatcher> m_rigWatcher;
    // Written by the watcher, readable anywhere without a lock. Declared before the
    // watcher, which refers to it.
    std::atomic<uint32_t> m_recenterRequests{0};
    static_assert(std::atomic<uint32_t>::is_always_lock_free, "the frame path must never take a lock to read the request count");
    std::mutex m_recenterMutex;  // m_recenterWatcher itself: setup, teardown, pollRecenter; never per frame
    std::unique_ptr<RecenterWatcher> m_recenterWatcher;

    // The same for the mask switches: packMaskSwitches, where 0 is every mask on.
    std::atomic<uint32_t> m_maskSwitches{0};
    std::mutex m_maskSwitchMutex;  // m_maskSwitchWatcher itself; never per frame
    std::unique_ptr<MaskSwitchWatcher> m_maskSwitchWatcher;
    std::mutex m_recorderMutex;  // m_recorder itself; the frame path only tries it
    std::unique_ptr<diagnostics::Recorder> m_recorder;

    // M5 (FrameHookSpaces.cpp). The functions are resolved and cleared with the mask hooks'.
    std::atomic<PFN_xrPollEvent> m_nextPollEvent{nullptr};
    std::atomic<PFN_xrCreateReferenceSpace> m_nextCreateReferenceSpace{nullptr};
    std::atomic<PFN_xrEnumerateReferenceSpaces> m_nextEnumerateReferenceSpaces{nullptr};
    std::atomic<PFN_xrDestroySpace> m_nextDestroySpace{nullptr};
    std::atomic<PFN_xrLocateSpace> m_nextLocateSpace{nullptr};
    std::atomic<PFN_xrGetSystemProperties> m_nextGetSystemProperties{nullptr};
    SpaceWatch m_spaces;      // what the game's calls said; has its own lock
    ReleaseWatch m_releases;  // the same; written while m_panelHooks

    LayerLog m_log;

    // Below m_log, which both write to until they are gone.
    std::unique_ptr<RigAnchorStore> m_rigAnchorStore;  // under m_maskMutex
    // Mode passthrough: the session layer-state.json is about (under m_maskMutex), and why
    // there are no masks (written at instance creation only).
    XrSession m_plainSession = XR_NULL_HANDLE;
    char m_noMasksReason[160] = {};
    bool m_faultTold = false;  // the frame path's
    std::atomic<bool> m_menuOffTold{false};  // the launcher knows that this session's menu is off

    // The headset menu. m_panelMutex is held through the downstream xrEndFrame; that hook
    // only tries it, session start and end wait for it. Never taken with the mask lock held.
    std::atomic<bool> m_sessionHooks{false};  // mode passthrough: the session calls are hooked
    std::atomic<bool> m_panelHooks{false};  // this instance has the menu and its hooks
    panel::PanelError m_panelMissing;       // why it has none; written at instance creation
    panel::PanelXrFunctions m_panelXr;      // written at instance creation, before the hooks are handed out
    std::mutex m_panelMutex;
    std::atomic<XrSession> m_panelSession{XR_NULL_HANDLE};  // written under the lock; the session with the menu
    XrSpace m_panelView = XR_NULL_HANDLE;                   // the layer's own VIEW space in it
    uint64_t m_panelChangesHandled = 0;                     // of m_spaces
    enum class PanelThread { Unchecked, Same, Unknown, Other };
    PanelThread m_panelThread = PanelThread::Unchecked;  // this session, as last checked
    bool m_panelAnyThread = false;  // a D3D12 game: the menu has its own context, and a queue takes work from any thread
    bool m_panelThreadLogged = false;
    std::thread::id m_panelThreadId;  // the thread the last check allowed
    bool m_panelLogWaits = false;                           // off the frame path: its log lines may wait
    std::unique_ptr<panel::HeadsetPanel> m_panel;           // made with the first instance that has it, then kept
};

// The process-wide layer behind the exported entry points. Created on first use
// with the bootstrap settings and never destroyed, so nothing runs at DLL unload.
FrameHookLayer& activeLayer();

// Tests only: route the entry points to another layer; nullptr goes back to the
// process-wide one. Not thread-safe.
void setActiveLayerForTesting(FrameHookLayer* layer);

// The body of the exported xrNegotiateLoaderApiLayerInterface. Catches everything,
// so no exception crosses into the loader.
XrResult negotiateLoaderApiLayerInterface(const XrNegotiateLoaderInfo* loaderInfo, const char* layerName, XrNegotiateApiLayerRequest* request);
}  // namespace srxr
