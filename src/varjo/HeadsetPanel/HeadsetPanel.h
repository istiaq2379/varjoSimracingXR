#pragma once

// HeadsetPanel: shows the launcher's menu as a panel in the headset (M5; SR-19, SR-11,
// SR-07, SR-08, IF-12, UT-38). The launcher draws the menu (PanelShare.h, PanelTexture.h);
// this adds one XrCompositionLayerQuad to the game's frame while the menu is open. It works
// whether or not masking is on. No interface or keyboard code is here.
//
// Plain C++: shared memory is behind PanelShareOs and D3D11 behind PanelPicture, so a test
// runs every decision with fakes. FrameHook calls it like this:
//
//   xrCreateSession, after it succeeded:   startSession
//   xrDestroySession, before it goes down: endSession(true)
//   the instance is gone:                  endSession(false)
//   the game's space moved (recentre):     spaceJumped, once the change time is reached
//   xrEndFrame, each frame:
//     const XrSpace space = panelSpaceOf(*submit);
//     std::optional<Pose> head;
//     if (panel.beginFrame(nowNs, space)) {
//         head = <the head located in space at submit->displayTime, or nullopt>;
//     }
//     result = submitWithPanel(next, session, *submit, panel.addToFrame(*submit, head), panel);
//   where submit is the masked frame, or the game's own when it isn't masked.
//
// Where the panel sits: at each opening, in front of the driver's level head pose
// (srxr::detection::levelHeadPose: position and yaw), distanceM away, belowEyeM below the
// eyes, upright and facing back. It then keeps that pose in the game's space until the menu
// closes. It is placed again after spaceJumped, and when the game submits its picture in
// another XrSpace; until a head pose is there it isn't shown.
//
// When a picture is copied: whenever pictureNumber differs from the last one copied, open
// or not, so the menu is ready when it opens. The panel isn't shown before the picture that
// was current when it opened (or a later one) is in the swapchain. While open, a picture
// that can't be copied yet leaves the last one in place.
//
// Errors never reach the game's frame or the masks (SR-11):
//   - No launcher: nothing is shown and nothing is logged.
//   - The block is refused, or the launcher stops: no panel until a good block is there.
//   - A texture that can't be used (gone, another adapter, another size or format than
//     announced, abandoned while drawing): no panel until another texture is announced.
//   - A failed OpenXR swapchain call, a removed device or a refused frame: no panel for the
//     rest of the session.
//   - A frame that already has the runtime's maxLayerCount layers goes down without the
//     panel; the next one that has room shows it again.
//   The same cause isn't logged twice in a row, and a session logs a limited number.
// Each opening logs one line at the first frame that has the panel and one when the menu
// closes, whatever closed it (IT-18), for a limited number of openings a session.
//
// Threading: not thread-safe, except spaceJumped, which any thread may call. FrameHook
// holds one lock around every other call, submitWithPanel included.
//
// Per frame it never waits and never allocates, apart from the frames that open a new
// texture or make the swapchain: once per launcher start or picture size, and before the
// menu is first opened when the launcher publishes its texture early.

#include "PanelPicture.h"
#include "PanelShare.h"
#include "RigAnchor.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace srxr::panel
{
using srxr::detection::Pose;

struct PanelOptions {
    // The least time between two looks for the launcher's shared memory while there is none.
    // A bootstrap value of FrameHookSettings, like recenterPollMs. 0: look at every frame.
    int64_t lookupIntervalNs = 0;
};

struct PanelSessionDesc {
    PanelPictureSession picture;
    uint32_t maxLayerCount = 0;  // XrSystemGraphicsProperties::maxLayerCount
};

// This session so far, for the log and for tests.
struct PanelStats {
    bool on = false;            // the session has a panel (startSession succeeded, nothing dropped it)
    bool shown = false;         // the last addToFrame added the panel
    bool open = false;          // the menu has been in a frame since it was opened, and wasn't closed since
    uint64_t framesShown = 0;   // frames given the panel, a refused one included
    uint64_t picturesCopied = 0;
    uint64_t waitingFrames = 0;  // frames that left something for the next one: a busy picture, or the swapchain
};

// The panel's pose in the space the head pose is given in. No result when the head pose is
// not finite or has a zero quaternion.
std::optional<Pose> placePanel(const Pose& headInSpace, float distanceM, float belowEyeM) noexcept;

// The space of the frame's first projection layer, or XR_NULL_HANDLE when it has none.
XrSpace panelSpaceOf(const XrFrameEndInfo& frame) noexcept;

class HeadsetPanel
{
public:
    // Takes one line without a newline. It must not block or allocate (LayerLog::write).
    using LogSink = std::function<void(const char* line)>;

    // The most layers a frame can have with the panel, when the runtime takes even more.
    static constexpr uint32_t kMaxLayers = 64;

    // os and picture may be null (not Windows, or making them failed): startSession then
    // logs it and there is never a panel.
    HeadsetPanel(PanelOptions options, std::unique_ptr<PanelShareOs> os, std::unique_ptr<PanelPicture> picture, LogSink log);
    ~HeadsetPanel();  // as endSession(false)
    HeadsetPanel(const HeadsetPanel&) = delete;
    HeadsetPanel& operator=(const HeadsetPanel&) = delete;

    // Not on the frame path. False when this session gets no panel; the cause is logged.
    bool startSession(const PanelSessionDesc& desc) noexcept;
    void endSession(bool sessionExists) noexcept;

    // First call of a frame: reads the launcher's block. True when addToFrame needs the
    // head pose in space (the panel is about to be placed); a pose given at any other time
    // is not used. nowNs is a monotonic clock.
    bool beginFrame(int64_t nowNs, XrSpace space) noexcept;

    // Second call: moves the picture on and gives the frame to submit: &frame itself, or a
    // copy with the panel as its last layer. The copy lives in this object until the next
    // addToFrame, and points at the game's own layers.
    const XrFrameEndInfo* addToFrame(const XrFrameEndInfo& frame, const std::optional<Pose>& headInSpace) noexcept;

    // The game's space moved by a jump: place the open panel again. Any thread.
    void spaceJumped() noexcept { m_jumped.store(true, std::memory_order_release); }

    // No panel for the rest of the session; the cause is logged. Leaves the picture and its
    // D3D11 objects alone until endSession, so it is safe on a thread that must not use them.
    void turnOff(const char* cause) noexcept;

    // The runtime took the frame only without the panel, or ended the one it refused: none for the rest of the session.
    void frameRefused(XrResult result) noexcept;

    const PanelStats& stats() const noexcept { return m_stats; }
    // Why stats().on is false in this session, as a full sentence for the driver.
    const PanelError& offReason() const noexcept { return m_offReason; }

private:
    bool updatePicture() noexcept;  // true: the swapchain has a picture to show
    void hide() noexcept;           // the menu is closed, or there is nothing usable
    void useTexture(const PanelProcess& launcher, uint32_t textureId) noexcept;
    void drop(const char* cause) noexcept;  // no panel for the rest of the session
    void log(const char* format, const char* detail) noexcept;
    void logOpening(const char* what) noexcept;

    const std::unique_ptr<PanelShareOs> m_os;
    const std::unique_ptr<PanelPicture> m_picture;
    std::optional<PanelShareReader> m_reader;  // empty without m_os
    const LogSink m_log;

    uint32_t m_maxLayerCount = 0;
    PanelShareStatus m_share = PanelShareStatus::NoLauncher;

    // The launcher's texture and what of it is in the swapchain.
    PanelProcess m_textureLauncher;
    uint32_t m_textureId = 0;  // 0: none
    bool m_textureFailed = false;
    uint32_t m_copiedPicture = 0;  // 0: none

    // The open menu.
    bool m_open = false;
    uint32_t m_openCount = 0;
    bool m_pictureReady = false;  // the swapchain has a picture from this opening
    std::atomic<bool> m_jumped{false};
    std::optional<Pose> m_pose;  // in m_poseSpace
    XrSpace m_poseSpace = XR_NULL_HANDLE;
    XrSpace m_frameSpace = XR_NULL_HANDLE;

    // What addToFrame hands out.
    XrCompositionLayerQuad m_quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    std::array<const XrCompositionLayerBaseHeader*, kMaxLayers> m_layers{};
    XrFrameEndInfo m_frame{XR_TYPE_FRAME_END_INFO};

    PanelStats m_stats;
    PanelError m_offReason;
    PanelError m_lastLogged;
    uint32_t m_linesLogged = 0;
    uint32_t m_openingsShown = 0;  // this session
};

// Sends the frame down. withPanel is what addToFrame gave; when it is &frame this is just
// next(session, &frame). When the runtime refuses the frame with the panel, frame is sent
// without it; if that goes through, the panel was the cause and frameRefused is called. When
// the second try is out of call order, the runtime had ended the frame it refused: the panel
// is dropped too, or every later frame could be lost, and the first error is returned.
// Returns the result of the last frame sent, so the masks' own handling of a refused frame
// goes on as it does without a panel. Errors a panel can't cause (session or instance lost,
// session not running, call order, time) are returned without a second try. Not noexcept:
// what a next layer throws goes to the caller, whose hook keeps it from the game.
XrResult submitWithPanel(PFN_xrEndFrame next, XrSession session, const XrFrameEndInfo& frame, const XrFrameEndInfo* withPanel,
    HeadsetPanel& panel);
}  // namespace srxr::panel
