#pragma once

// FrameHookLayer's masking state (mode mask; FrameHookMasking.cpp). Internal to the
// FrameHook sources: FrameHookLayer.h only forward-declares it.
//
// Everything here is sized when the layer is constructed or when the session and its
// swapchains are created; the per-frame hooks only read and write fixed fields.

#include "FrameHookLayer.h"
#include "GameLight.h"
#include "LayerMasks.h"
#include "MaskGeometry.h"
#include "MaskMath.h"
#include "MaskRenderer.h"
#include "RigAnchor.h"
#include "SpaceWatch.h"

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace srxr
{
// What the game draws with, from the session's graphics binding.
struct GameGraphics {
    void* device = nullptr;  // ID3D11Device* or ID3D12Device*; nullptr: neither
    void* queue = nullptr;   // ID3D12CommandQueue* of a D3D12 game, else nullptr
    bool d3d12 = false;
    int otherBinding = 0;  // the structure type of another graphics API's binding
};
GameGraphics gameGraphicsOf(const XrSessionCreateInfo& createInfo) noexcept;

// Where STAGE was found in the game's space, for the log (IT-05).
struct FrameHookLayer::StageNote {
    enum class Kind { Located, Change, Jump };  // the first time in a space; around an announced change; a step no event announced
    Kind kind = Kind::Located;
    SpaceChange change;                     // Change only
    std::optional<detection::Pose> before;  // empty: not located
    std::optional<detection::Pose> after;   // a Change waits for this before it is written
};

struct FrameHookLayer::MaskSession {
    XrStructureType imageType = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;  // of the game's swapchain images
    static constexpr uint32_t kMaxSwapchains = 16;  // swapchains tracked per session; more are passed through unmasked
    static constexpr uint32_t kMaxAcquired = 8;     // images one swapchain may hold acquired at once
    static constexpr uint32_t kMaxStageNotes = 8;   // notes waiting for the log
    static constexpr uint32_t kSessionStageNotes = 64;  // a bound on what a runtime can put in one session's log
    static constexpr uint32_t kMaxLayers = 16;      // composition layers in one masked frame; more: the frame goes unmasked

    struct Swapchain {
        XrSwapchain handle = XR_NULL_HANDLE;
        bool registered = false;    // the renderer can draw into it
        bool refused = false;       // a colour swapchain the renderer can't draw into (cause says why)
        bool trackingLost = false;  // too many acquired, or a release failed: which image is released is unknown
        char cause[192] = {};
        uint32_t acquired[kMaxAcquired] = {};  // acquired image indices, oldest first (a ring)
        uint32_t head = 0;
        uint32_t count = 0;   // acquired, not yet released
        uint32_t waited = 0;  // of those, the oldest ones the game has waited on (waits come in acquire order)
    };

    // Where one eye sits: the projection layer view's sub-image.
    struct EyeTarget {
        bool valid = false;
        XrSwapchain swapchain = XR_NULL_HANDLE;
        uint32_t arrayIndex = 0;
        XrRect2Di rect{};
    };

    // What the layer drew for one eye, and in which frame.
    struct Drawn {
        uint64_t serial = 0;  // the frame it was drawn in; 0: never
        XrSwapchain swapchain = XR_NULL_HANDLE;
        uint32_t arrayIndex = 0;
        XrRect2Di rect{};
        XrSpace space = XR_NULL_HANDLE;  // the space of the views it was drawn with
        detection::Pose eyePose;         // the eye pose it was drawn with
        bool premultiplied = false;      // the light was on
    };

    XrSession session = XR_NULL_HANDLE;
    MaskState state = MaskState::Inactive;
    char cause[192] = {};
    std::unique_ptr<MaskRenderer> renderer;
    // The mesh the renderer draws (FrameHookLayer::m_meshStore's generation it came from),
    // latched by the first draw of each frame, so both eyes of a frame use the same mesh.
    uint64_t meshGeneration = 0;
    uint64_t meshSerial = 0;  // the frame the mesh was last checked in; 0: not yet
    uint32_t meshVertices = 0;
    uint32_t meshIndices = 0;  // 0: no mask to draw (frames go unmasked, reason no_masks)
    uint64_t meshUploads = 0;  // new meshes switched to this session
    // The part that turns with the steering wheel, and the turn, read once per frame with
    // the mesh. Straight until the launcher gives an angle.
    uint32_t meshTurning = 0;
    detection::WheelHub hub;
    float wheelAngleRad = 0.0f;
    int64_t windowWheelAgeNsMax = 0;  // the oldest angle a frame used
    uint32_t windowWheelFrames = 0;   // frames with an angle
    uint32_t windowTurningFrames = 0; // frames with turning masks
    // The hands (M9), built anew by the first draw of each frame.
    HandTracking tracking;
    std::unique_ptr<detection::HandMask> hands;  // made by the first session with hands, then kept
    detection::HandMaskSettings handSettings;    // came with the mesh
    std::array<detection::HandJoints, 2> handJoints;
    bool handsReady = false;  // the renderer takes them
    bool handsShown = false;  // it has some to draw this frame
    uint64_t handSerial = 0;  // the frame they were built in
    XrSpace handSpace = XR_NULL_HANDLE;
    uint32_t windowHandFrames = 0;
    uint32_t windowHandSeen[2] = {};
    uint32_t windowRimFrames = 0;
    uint32_t windowWideFrames = 0;  // the hands had more margin: the car was still
    int64_t windowHandNsSum = 0;
    int64_t windowHandNsMax = 0;
    // The shade by the game's light (M21), decided once a frame, so both eyes have the same.
    detection::GameLightSettings lightSettings;  // came with the mesh
    detection::GameLight light;
    bool lit = false;          // this frame's images are premultiplied, with the shade in them
    uint64_t lightSerial = 0;  // the frame it was decided in
    XrTime lightTime = 0;
    float lightBrightness = -1.0f;  // the latest measurement, for the log; below 0: none yet
    // The mesh being uploaded in steps (MaskRenderer::beginMeshUpload); 0: none.
    uint64_t uploadGeneration = 0;

    Swapchain swapchains[kMaxSwapchains];
    bool reportedSwapchainOverflow = false;

    // The latest stereo views the game located, in the previous projection layer's space.
    bool viewsValid = false;
    uint64_t viewsSerial = 0;  // the frame they were located in
    XrTime viewsTime = 0;      // the display time they were located for
    XrSpace viewSpace = XR_NULL_HANDLE;
    detection::Pose eyePose[2];
    mask::Fov eyeFov[2];

    // Where the masks are in the game's space: box_anchor's place until the rig has a
    // centre, from then on the rig's pose, new each frame. Latched by the first eye of each
    // frame (latchRigCentre), so both eyes of a frame use the same one.
    uint64_t anchorSerial = 0;  // the frame it was latched in; 0: not yet
    bool anchorReady = false;   // this frame has one; false: the rig has a centre, but STAGE isn't located
    bool anchorSet = false;
    detection::Pose anchor;

    // The rig's centre (FrameHookSpaces.cpp), held in STAGE, or without it in the game's space.
    XrSpace stage = XR_NULL_HANDLE;  // the layer's own
    detection::RigAnchor rig;
    bool centreLoaded = false;        // it came from rig-anchor.json
    // Why there are no masks until a recenter: the saved centre or STAGE can't be used, or
    // the centre was lost. Until rig is set.
    const char* centreNeeded = nullptr;
    bool centreInGame = false;        // rig is held in the game's space, not in STAGE
    bool stageLost = false;           // STAGE exists, but wasn't located in the latest frame
    int64_t stageLostNs = 0;          // for how long, counted over frames with valid views
    XrTime latchedTime = 0;           // the display time of the latest latch
    LayerState reported;              // what the store last took for the launcher
    char offReason[288] = {};         // for the launcher, once masking has fallen back
    int64_t unmaskableNs = 0;         // for how long no frame could be masked, whatever the centre
    const char* unmaskableReason = "";
    XrTime endedTime = 0;             // the display time of the latest xrEndFrame
    bool saveCentre = false;          // a new one the store hasn't taken yet
    uint32_t recenterWaitLogged = 0;  // the request the log said is waiting for STAGE
    XrSpace centreSpace = XR_NULL_HANDLE;        // the game's space the next three are about
    bool gameSpaceKnown = false;                 // gameSpace has been looked up
    std::optional<GameSpace> gameSpace;          // empty: not a reference space the layer saw created
    uint64_t spacesSeen = 0;                     // m_spaces' created count at that lookup
    // A centre held in the game's space has to be carried over from the space before
    // (carryFrom, empty: unknown). No masks until that is done.
    bool carryPending = false;
    std::optional<GameSpace> carryFrom;
    std::optional<detection::Pose> stageInGame;  // as last located
    uint64_t changesHandled = 0;                 // of m_spaces
    uint32_t spaceChanges = 0;                   // changes reached this session
    StageNote stageNotes[kMaxStageNotes];        // oldest first
    uint32_t stageNoteCount = 0;
    uint32_t stageNotesTotal = 0;

    void addStageNote(const StageNote& note)
    {
        if (stageNoteCount < kMaxStageNotes && stageNotesTotal < kSessionStageNotes) {
            stageNotes[stageNoteCount++] = note;
            ++stageNotesTotal;
        }
    }
    void dropFirstStageNote()
    {
        for (uint32_t i = 1; i < stageNoteCount; ++i) {
            stageNotes[i - 1] = stageNotes[i];
        }
        --stageNoteCount;
    }

    uint32_t recenterHandled = 0;  // the layer's request count this session has acted on; set at session start
    uint32_t recenters = 0;        // anchors set by a request, this session

    // The live box, latched by the first draw of each frame (LiveMaskBox.h): both eyes
    // of a frame use the same box. Identity: the box the mesh was built from.
    uint64_t boxSerial = 0;  // the frame liveFromStart was latched in; 0: not yet
    mask::Mat4 liveFromStart;

    EyeTarget eyes[2];  // learned from the previous xrEndFrame
    XrSpace projectionSpace = XR_NULL_HANDLE;  // the previous projection layer's space
    Drawn drawn[2];
    // The frame in progress; advanced by each xrEndFrame before it tries the lock, so a
    // missed lock can never let an older frame's draw count for a newer frame.
    std::atomic<uint64_t> serial{1};

    // The masked frame info, in storage the layer owns (the game's structs are const).
    XrFrameEndInfo submitInfo{};
    XrCompositionLayerProjection submitProjection{};
    const XrCompositionLayerBaseHeader* submitLayers[kMaxLayers] = {};

    // Counters: the session's, and the current summary window's.
    uint64_t maskedFrames = 0;
    uint64_t unmaskedFrames = 0;
    uint32_t windowFrames = 0;
    uint32_t windowMasked = 0;
    uint32_t windowDraws = 0;
    uint32_t windowPoseMismatch = 0;
    int64_t windowDrawNsSum = 0;
    int64_t windowDrawNsMax = 0;
    uint32_t windowUploadSteps = 0;  // frames that ran an upload step
    int64_t windowUploadNsSum = 0;
    int64_t windowUploadNsMax = 0;

    // Lock-free counters: written where the mask lock may be missed.
    std::atomic<uint32_t> frameReasons{0};     // UnmaskedReason bits noted in the frame in progress
    std::atomic<uint32_t> windowReasons{0};    // bits of the window's unmasked frames
    std::atomic<uint32_t> sessionReasons{0};   // bits seen this session (each is logged once)
    std::atomic<uint32_t> windowLockMisses{0};
    std::atomic<uint32_t> windowLockMissFrames{0};  // frames sent unchanged because xrEndFrame missed the lock
    std::atomic<uint64_t> lockMisses{0};
    std::atomic<uint64_t> lockMissFrames{0};

    // Back to the state before a session.
    void reset()
    {
        session = XR_NULL_HANDLE;
        state = MaskState::Inactive;
        cause[0] = '\0';
        renderer.reset();
        meshGeneration = 0;
        meshSerial = 0;
        meshVertices = 0;
        meshIndices = 0;
        meshTurning = 0;
        hub = detection::WheelHub{};
        wheelAngleRad = 0.0f;
        windowWheelAgeNsMax = 0;
        windowWheelFrames = 0;
        windowTurningFrames = 0;
        handSettings = detection::HandMaskSettings{};
        handsReady = false;
        handsShown = false;
        handSerial = 0;
        handSpace = XR_NULL_HANDLE;
        windowHandFrames = 0;
        windowHandSeen[0] = windowHandSeen[1] = 0;
        windowRimFrames = 0;
        windowWideFrames = 0;
        windowHandNsSum = 0;
        windowHandNsMax = 0;
        lightSettings = detection::GameLightSettings{};
        light.reset();
        lit = false;
        lightSerial = 0;
        lightTime = 0;
        lightBrightness = -1.0f;
        meshUploads = 0;
        uploadGeneration = 0;
        for (Swapchain& swapchain : swapchains) {
            swapchain = Swapchain{};
        }
        reportedSwapchainOverflow = false;
        viewsValid = false;
        viewsSerial = 0;
        viewsTime = 0;
        viewSpace = XR_NULL_HANDLE;
        projectionSpace = XR_NULL_HANDLE;
        anchorSerial = 0;
        anchorReady = false;
        anchorSet = false;
        anchor = detection::identityPose();
        stage = XR_NULL_HANDLE;
        rig = detection::RigAnchor{};
        centreLoaded = false;
        centreNeeded = nullptr;
        centreInGame = false;
        stageLost = false;
        stageLostNs = 0;
        latchedTime = 0;
        reported = LayerState{};
        offReason[0] = '\0';
        unmaskableNs = 0;
        unmaskableReason = "";
        endedTime = 0;
        saveCentre = false;
        recenterWaitLogged = 0;
        centreSpace = XR_NULL_HANDLE;
        gameSpaceKnown = false;
        gameSpace.reset();
        spacesSeen = 0;
        carryPending = false;
        carryFrom.reset();
        stageInGame.reset();
        changesHandled = 0;
        spaceChanges = 0;
        stageNoteCount = 0;
        stageNotesTotal = 0;
        recenterHandled = 0;
        recenters = 0;
        boxSerial = 0;
        liveFromStart = mask::Mat4{};
        for (int e = 0; e < 2; ++e) {
            eyes[e] = EyeTarget{};
            drawn[e] = Drawn{};
        }
        serial.store(1);
        maskedFrames = 0;
        unmaskedFrames = 0;
        windowFrames = 0;
        windowMasked = 0;
        windowDraws = 0;
        windowPoseMismatch = 0;
        windowDrawNsSum = 0;
        windowDrawNsMax = 0;
        windowUploadSteps = 0;
        windowUploadNsSum = 0;
        windowUploadNsMax = 0;
        frameReasons.store(0);
        windowReasons.store(0);
        sessionReasons.store(0);
        windowLockMisses.store(0);
        windowLockMissFrames.store(0);
        lockMisses.store(0);
        lockMissFrames.store(0);
    }
};
}  // namespace srxr
