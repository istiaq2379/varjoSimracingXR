#include "HeadsetPanel.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace srxr::panel
{
namespace
{
// A bound on what a misbehaving launcher can put in the log of one session.
constexpr uint32_t kMaxLines = 32;
// The same for the lines about openings, counted apart so they never use up the causes' room.
constexpr uint32_t kMaxOpeningsLogged = 100;

bool canBeThePanel(XrResult result) noexcept
{
    switch (result) {
    case XR_ERROR_INSTANCE_LOST:
    case XR_ERROR_SESSION_LOST:
    case XR_ERROR_SESSION_NOT_RUNNING:
    case XR_ERROR_CALL_ORDER_INVALID:
    case XR_ERROR_TIME_INVALID:
        return false;
    default:
        return XR_FAILED(result);
    }
}
}  // namespace

int64_t panelSwapchainFormat(uint32_t pictureFormat, const int64_t* offered, size_t offeredCount) noexcept
{
    int64_t wanted = 0;
    if (pictureFormat == kFormatRgba8 || pictureFormat == kFormatRgba8Srgb) {
        wanted = kFormatRgba8Srgb;
    } else if (pictureFormat == kFormatBgra8 || pictureFormat == kFormatBgra8Srgb) {
        wanted = kFormatBgra8Srgb;
    }
    for (size_t i = 0; wanted != 0 && offered != nullptr && i < offeredCount; ++i) {
        if (offered[i] == wanted) {
            return wanted;
        }
    }
    return 0;
}

std::optional<Pose> placePanel(const Pose& headInSpace, float distanceM, float belowEyeM) noexcept
{
    const std::optional<Pose> level = detection::levelHeadPose(headInSpace);
    if (!level) {
        return std::nullopt;
    }
    // A quad is seen from its +Z side and the head looks along -Z: the same rotation.
    const Pose pose{level->orientation, detection::transformPoint(*level, {0.0f, -belowEyeM, -distanceM})};
    if (!detection::isFinite(pose)) {
        return std::nullopt;
    }
    return pose;
}

XrSpace panelSpaceOf(const XrFrameEndInfo& frame) noexcept
{
    for (uint32_t i = 0; frame.layers != nullptr && i < frame.layerCount; ++i) {
        const XrCompositionLayerBaseHeader* layer = frame.layers[i];
        if (layer != nullptr && layer->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            return layer->space;
        }
    }
    return XR_NULL_HANDLE;
}

HeadsetPanel::HeadsetPanel(PanelOptions options, std::unique_ptr<PanelShareOs> os, std::unique_ptr<PanelPicture> picture, LogSink log)
    : m_os(std::move(os))
    , m_picture(std::move(picture))
    , m_log(std::move(log))
{
    if (m_os) {
        m_reader.emplace(*m_os, options.lookupIntervalNs);
    }
}

HeadsetPanel::~HeadsetPanel() { endSession(false); }

void HeadsetPanel::log(const char* format, const char* detail) noexcept
{
    PanelError line;
    line.set(format, detail);
    if (!m_log || m_linesLogged >= kMaxLines || std::strcmp(line.text, m_lastLogged.text) == 0) {
        return;
    }
    ++m_linesLogged;
    m_lastLogged = line;
    try {
        m_log(line.text);
    } catch (...) {
        // A line lost; the panel goes on.
    }
}

void HeadsetPanel::logOpening(const char* what) noexcept
{
    if (!m_log || m_openingsShown > kMaxOpeningsLogged) {
        return;
    }
    PanelError line;
    line.set("Headset menu %s (opening %u of this session)", what, m_openingsShown);
    try {
        m_log(line.text);
    } catch (...) {
        // A line lost; the panel goes on.
    }
}

bool HeadsetPanel::startSession(const PanelSessionDesc& desc) noexcept
{
    endSession(false);
    m_stats = PanelStats{};
    m_offReason = PanelError{};
    m_lastLogged = PanelError{};
    m_linesLogged = 0;
    m_openingsShown = 0;
    m_jumped.store(false, std::memory_order_relaxed);
    PanelError error;
    if (!m_reader || !m_picture) {
        error.set("its shared memory or picture code couldn't be made");
    } else if (desc.maxLayerCount == 0) {
        error.set("the runtime's layer limit isn't known");
    } else if (m_picture->startSession(desc.picture, error)) {
        m_maxLayerCount = std::min(desc.maxLayerCount, kMaxLayers);
        m_stats.on = true;
        return true;
    }
    log("Headset menu off for this session: %s", error.text);
    m_offReason.set("The headset menu can't start in this game: %s.", error.text);
    return false;
}

void HeadsetPanel::endSession(bool sessionExists) noexcept
{
    hide();
    m_stats.on = false;
    m_share = PanelShareStatus::NoLauncher;
    m_textureLauncher = PanelProcess{};
    m_textureId = 0;
    m_textureFailed = false;
    m_copiedPicture = 0;
    if (m_reader) {
        m_reader->close();
    }
    if (m_picture) {
        m_picture->endSession(sessionExists);
    }
}

void HeadsetPanel::hide() noexcept
{
    if (m_stats.open) {
        m_stats.open = false;
        logOpening("closed");
    }
    m_open = false;
    m_pictureReady = false;
    m_pose.reset();
    m_poseSpace = XR_NULL_HANDLE;
    m_stats.shown = false;
}

// Only called inside xrEndFrame, so the session still exists.
void HeadsetPanel::drop(const char* cause) noexcept
{
    log("Headset menu off for this session: %s", cause);
    m_offReason.set("The headset menu is off in this game: %s.", cause);
    endSession(true);
}

void HeadsetPanel::turnOff(const char* cause) noexcept
{
    if (!m_stats.on) {
        return;
    }
    log("Headset menu off for this session: %s", cause);
    m_offReason.set("The headset menu is off in this game: %s.", cause);
    hide();
    m_stats.on = false;
}

void HeadsetPanel::frameRefused(XrResult result) noexcept
{
    PanelError cause;
    cause.set("the runtime refused the frame with the panel (XrResult %d)", static_cast<int>(result));
    drop(cause.text);
}

// Another launcher or texture (0: none): nothing is copied from it yet, and an earlier
// failure doesn't count for it.
void HeadsetPanel::useTexture(const PanelProcess& launcher, uint32_t textureId) noexcept
{
    if (launcher == m_textureLauncher && textureId == m_textureId) {
        return;
    }
    m_picture->dropTexture();
    m_textureLauncher = launcher;
    m_textureId = textureId;
    m_textureFailed = false;
    m_copiedPicture = 0;
    m_pictureReady = false;
}

bool HeadsetPanel::beginFrame(int64_t nowNs, XrSpace space) noexcept
{
    m_frameSpace = space;
    if (!m_stats.on) {
        return false;
    }
    m_share = m_reader->read(nowNs);
    if (m_share != PanelShareStatus::Ready) {
        if (m_share != PanelShareStatus::NoLauncher) {
            log("Headset menu hidden: %s", m_reader->error());
        }
        hide();
        useTexture(PanelProcess{}, 0);
        return false;
    }

    const PanelState& state = m_reader->state();
    useTexture(state.launcher, state.content.textureId);
    const bool jumped = m_jumped.exchange(false, std::memory_order_acq_rel);
    if (!state.content.open) {
        hide();
        return false;
    }
    if (!m_open || state.openCount != m_openCount) {
        hide();
        m_open = true;
        m_openCount = state.openCount;
        m_pictureReady = m_copiedPicture == state.content.pictureNumber;  // never 0 while open
    }
    if (jumped || (space != XR_NULL_HANDLE && space != m_poseSpace)) {
        m_pose.reset();
    }
    return !m_pose && space != XR_NULL_HANDLE && !m_textureFailed;
}

bool HeadsetPanel::updatePicture() noexcept
{
    const PanelState& state = m_reader->state();
    const PanelContent& content = state.content;
    if (content.textureId == 0 || m_textureFailed) {
        return false;
    }
    PanelPictureSource source;
    source.launcherPid = state.launcher.pid;
    source.textureId = content.textureId;
    source.widthPixels = content.widthPixels;
    source.heightPixels = content.heightPixels;
    source.format = content.format;
    source.adapterLuid = content.adapterLuid;

    PanelError error;
    PictureStep step = m_picture->prepare(source, error);
    if (step == PictureStep::Done && content.pictureNumber != 0 && content.pictureNumber != m_copiedPicture) {
        step = m_picture->copy(error);
        if (step == PictureStep::Done) {
            m_copiedPicture = content.pictureNumber;
            m_pictureReady = true;
            ++m_stats.picturesCopied;
        }
    }
    switch (step) {
    case PictureStep::Done:
        break;
    case PictureStep::NotYet:
        ++m_stats.waitingFrames;
        break;
    case PictureStep::TextureFailed:
        log("Headset menu hidden until the launcher makes a new picture: %s", error.text);
        m_picture->dropTexture();
        m_textureFailed = true;
        m_copiedPicture = 0;
        m_pictureReady = false;
        break;
    case PictureStep::SessionFailed:
        drop(error.text);
        break;
    }
    return m_pictureReady;
}

const XrFrameEndInfo* HeadsetPanel::addToFrame(const XrFrameEndInfo& frame, const std::optional<Pose>& headInSpace) noexcept
{
    m_stats.shown = false;
    if (!m_stats.on || m_share != PanelShareStatus::Ready) {
        return &frame;
    }
    if (!updatePicture() || !m_open || m_frameSpace == XR_NULL_HANDLE) {
        return &frame;
    }
    const PanelContent& content = m_reader->state().content;
    if (!m_pose) {
        if (headInSpace) {
            m_pose = placePanel(*headInSpace, content.distanceM, content.belowEyeM);
        }
        if (!m_pose) {
            return &frame;
        }
        m_poseSpace = m_frameSpace;
    }
    if (frame.layers == nullptr || frame.layerCount >= m_maxLayerCount) {
        log("Headset menu left out: %s", "the game's frame already has as many layers as the runtime takes");
        return &frame;
    }

    m_quad = XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    m_quad.layerFlags = 0;  // no alpha blending: the runtime takes the panel as opaque
    m_quad.space = m_poseSpace;
    m_quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    m_quad.subImage.swapchain = m_picture->swapchain();
    m_quad.subImage.imageRect.extent = {static_cast<int32_t>(content.widthPixels), static_cast<int32_t>(content.heightPixels)};
    m_quad.pose.orientation = {m_pose->orientation.x, m_pose->orientation.y, m_pose->orientation.z, m_pose->orientation.w};
    m_quad.pose.position = {m_pose->position.x, m_pose->position.y, m_pose->position.z};
    m_quad.size = {content.widthM, content.widthM * static_cast<float>(content.heightPixels) / static_cast<float>(content.widthPixels)};

    std::copy(frame.layers, frame.layers + frame.layerCount, m_layers.begin());
    m_layers[frame.layerCount] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&m_quad);
    m_frame = frame;  // next, display time and blend mode as they are
    m_frame.layers = m_layers.data();
    m_frame.layerCount = frame.layerCount + 1;
    m_stats.shown = true;
    if (!m_stats.open) {
        m_stats.open = true;
        ++m_openingsShown;
        logOpening("shown");
    }
    ++m_stats.framesShown;
    return &m_frame;
}

XrResult submitWithPanel(PFN_xrEndFrame next, XrSession session, const XrFrameEndInfo& frame, const XrFrameEndInfo* withPanel,
    HeadsetPanel& panel)
{
    if (withPanel == nullptr || withPanel == &frame) {
        return next(session, &frame);
    }
    const XrResult first = next(session, withPanel);
    if (!canBeThePanel(first)) {
        return first;
    }
    const XrResult second = next(session, &frame);  // a failed xrEndFrame should end no frame
    if (XR_SUCCEEDED(second) || second == XR_ERROR_CALL_ORDER_INVALID) {
        panel.frameRefused(first);
    }
    if (second == XR_ERROR_CALL_ORDER_INVALID) {
        return first;  // this runtime did end it
    }
    return second;
}
}  // namespace srxr::panel
