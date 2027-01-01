#pragma once

// HandTracking: the joints of both hands from XR_EXT_hand_tracking, for the layer's hand
// masks (M9; SR-05, IF-02). The layer asks for the extension when the game's instance is
// created and has its own two trackers, whatever the game does. Not thread-safe: FrameHook
// uses it under its mask lock. locate never allocates.

#include "HandMask.h"

#define XR_NO_PROTOTYPES
#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <string>

namespace srxr
{
class HandTracking
{
public:
    struct Functions {
        PFN_xrCreateHandTrackerEXT create = nullptr;
        PFN_xrDestroyHandTrackerEXT destroy = nullptr;
        PFN_xrLocateHandJointsEXT locate = nullptr;
    };

    // Session start: one tracker per hand. Returns a line for the log. Without the functions,
    // or when the runtime refuses, every hand counts as not tracked.
    std::string start(XrSession session, const Functions& functions);
    // sessionExists false: the session went, and its trackers with it.
    void stop(bool sessionExists);

    // Where the joints are in space at this time. Changes nothing in the game's session.
    void locate(XrSpace space, XrTime time, std::array<detection::HandJoints, 2>& hands);

    uint32_t failedCalls() const { return m_failedCalls; }  // this session

private:
    Functions m_functions;
    XrHandTrackerEXT m_trackers[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    uint32_t m_failedCalls = 0;
};
}  // namespace srxr
