#include "HandTracking.h"

namespace srxr
{
static_assert(detection::kHandJoints == XR_HAND_JOINT_COUNT_EXT, "HandMask's joints are the runtime's");

std::string HandTracking::start(XrSession session, const Functions& functions)
{
    stop(true);
    m_functions = functions;
    m_failedCalls = 0;
    if (functions.create == nullptr || functions.destroy == nullptr || functions.locate == nullptr) {
        return "Hands: the headset software has no hand tracking for this game; the wheel's wider mask stands in for them";
    }
    for (int h = 0; h < 2; ++h) {
        XrHandTrackerCreateInfoEXT info{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
        info.hand = h == 0 ? XR_HAND_LEFT_EXT : XR_HAND_RIGHT_EXT;
        info.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT;
        const XrResult result = functions.create(session, &info, &m_trackers[h]);
        if (XR_FAILED(result)) {
            m_trackers[h] = XR_NULL_HANDLE;
            stop(true);
            return "Hands: hand tracking did not start (XrResult " + std::to_string(static_cast<int>(result)) +
                   "); the wheel's wider mask stands in for them";
        }
    }
    return "Hands: tracking both";
}

void HandTracking::stop(bool sessionExists)
{
    for (XrHandTrackerEXT& tracker : m_trackers) {
        if (tracker != XR_NULL_HANDLE && sessionExists && m_functions.destroy != nullptr) {
            m_functions.destroy(tracker);
        }
        tracker = XR_NULL_HANDLE;
    }
}

void HandTracking::locate(XrSpace space, XrTime time, std::array<detection::HandJoints, 2>& hands)
{
    for (std::size_t h = 0; h < 2; ++h) {
        detection::HandJoints& hand = hands[h];
        hand.tracked = false;
        if (m_trackers[h] == XR_NULL_HANDLE) {
            continue;
        }
        XrHandJointLocationEXT joints[XR_HAND_JOINT_COUNT_EXT] = {};
        XrHandJointLocationsEXT locations{XR_TYPE_HAND_JOINT_LOCATIONS_EXT};
        locations.jointCount = XR_HAND_JOINT_COUNT_EXT;
        locations.jointLocations = joints;
        XrHandJointsLocateInfoEXT info{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT};
        info.baseSpace = space;
        info.time = time;
        if (XR_FAILED(m_functions.locate(m_trackers[h], &info, &locations))) {
            ++m_failedCalls;
            continue;
        }
        hand.tracked = locations.isActive == XR_TRUE;
        for (std::size_t j = 0; j < detection::kHandJoints; ++j) {
            const XrVector3f& p = joints[j].pose.position;
            hand.joints[j] = {{p.x, p.y, p.z}, joints[j].radius, (joints[j].locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) != 0};
        }
    }
}
}  // namespace srxr
