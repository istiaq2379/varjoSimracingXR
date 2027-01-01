#pragma once

// PanelPicture: gets the launcher's picture into a swapchain of the layer's own (SR-19,
// SR-11, UT-38). HeadsetPanel decides when; this only carries it out. The D3D11 one is
// D3D11PanelPicture.h; a test hands HeadsetPanel a fake.
//
// Threading: not thread-safe. HeadsetPanel calls prepare, copy and dropTexture from inside
// the game's xrEndFrame, the others while the session is made or ended.
//
// Never waits: whatever is busy gives NotYet, and the caller tries again at the next frame.

#include "PanelShare.h"

#include <openxr/openxr.h>

#include <cstddef>
#include <cstdint>

namespace srxr::panel
{
// The next layer's functions, as the next layer's xrGetInstanceProcAddr gives them. All are
// needed. Never the layer's own hooks: the mask code must not see this swapchain.
struct PanelXrFunctions {
    PFN_xrEnumerateSwapchainFormats enumerateSwapchainFormats = nullptr;
    PFN_xrCreateSwapchain createSwapchain = nullptr;
    PFN_xrDestroySwapchain destroySwapchain = nullptr;
    PFN_xrEnumerateSwapchainImages enumerateSwapchainImages = nullptr;
    PFN_xrAcquireSwapchainImage acquireSwapchainImage = nullptr;
    PFN_xrWaitSwapchainImage waitSwapchainImage = nullptr;
    PFN_xrReleaseSwapchainImage releaseSwapchainImage = nullptr;
};

struct PanelPictureSession {
    void* nativeDevice = nullptr;  // the game's ID3D11Device* or ID3D12Device*
    void* nativeQueue = nullptr;   // a D3D12 game's ID3D12CommandQueue*; nullptr: a D3D11 game
    XrSession session = XR_NULL_HANDLE;
    PanelXrFunctions xr;
};

// The launcher's texture as the block describes it.
struct PanelPictureSource {
    uint32_t launcherPid = 0;
    uint32_t textureId = 0;
    uint32_t widthPixels = 0;
    uint32_t heightPixels = 0;
    uint32_t format = 0;
    uint64_t adapterLuid = 0;  // 0: not known
};

enum class PictureStep : uint32_t {
    Done,
    NotYet,         // busy, or more to do: call again at the next frame
    TextureFailed,  // this texture can't be used; another one may (the error says why)
    SessionFailed,  // no panel any more in this session (the error says why)
};

class PanelPicture
{
public:
    virtual ~PanelPicture() = default;

    // Session start. May allocate. False with the cause: no panel in this session.
    virtual bool startSession(const PanelPictureSession& session, PanelError& error) noexcept = 0;

    // Opens the source's texture and makes a swapchain of its size, at most one of the two
    // per call, so one frame never pays for both. Done, at next to no cost, when both are
    // there already. Another launcherPid or textureId replaces the texture; another size
    // or format also the swapchain.
    virtual PictureStep prepare(const PanelPictureSource& source, PanelError& error) noexcept = 0;

    // Copies the texture into the next swapchain image and releases it, so frames submitted
    // from now on show it. Only after prepare gave Done. Anything but Done leaves the last
    // picture in place.
    virtual PictureStep copy(PanelError& error) noexcept = 0;

    // The swapchain to submit; it has a picture once copy gave Done.
    virtual XrSwapchain swapchain() const noexcept = 0;

    // Lets go of the launcher's texture; the swapchain stays for the next one.
    virtual void dropTexture() noexcept = 0;

    // Session end: releases everything. sessionExists false: the session is gone already,
    // so its swapchain went with it and is not destroyed again. Safe to call twice.
    virtual void endSession(bool sessionExists) noexcept = 0;
};

// The swapchain format for a picture format, or 0 when the runtime doesn't offer it.
// The picture's bytes are sRGB-encoded whatever its own format says, and the runtime
// decodes only an _SRGB swapchain, so only the _SRGB format with the same channel order
// will do: the bytes are then copied as they are, and the colours come out right.
int64_t panelSwapchainFormat(uint32_t pictureFormat, const int64_t* offered, size_t offeredCount) noexcept;
}  // namespace srxr::panel
