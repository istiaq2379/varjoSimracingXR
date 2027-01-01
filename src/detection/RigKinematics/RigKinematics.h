#pragma once

// RigKinematics: how the wheel's masks turn with the steering (M7; SR-03, UT-04, UT-05,
// UT-06). Header only, plain C++17 on top of RigMath.h; nothing allocates or throws, so the
// layer uses it on the frame path.
//
// The hub follows the rim: its centre and axis are the rim torus's, so the wheel's tilt and
// every later change of the rim carry over.

#include "MaskGeometry.h"
#include "RigMath.h"

namespace srxr::detection
{
inline constexpr double kPi = 3.14159265358979323846;

// What the wheel turns about, in rig space.
struct WheelHub {
    Vec3 center;
    Vec3 axis{0.0f, 0.0f, -1.0f};  // unit, away from the driver
};

// The hub of a rim. The torus's axis is its local +Y, either way round; the hub's points away
// from the driver: z < 0, or y < 0 for a wheel that lies flat.
inline WheelHub hubFromRim(const Torus& rim)
{
    Vec3 axis = rotate(rim.pose.orientation, {0.0f, 1.0f, 0.0f});
    constexpr float kFlat = 1e-6f;
    if (axis.z > kFlat || (axis.z >= -kFlat && axis.y > 0.0f)) {
        axis = -axis;
    }
    return {rim.pose.position, axis};
}

// The steering angle in radians, positive to the right, from the wheel's axis (-1 full left,
// 1 full right) and its range lock to lock in degrees.
inline double steeringAngle(double normalised, double rangeDeg) { return normalised * 0.5 * rangeDeg * kPi / 180.0; }

// Takes a point of the straight wheel to where it is at this steering angle, in rig space.
// Right-handed about the axis away from the driver, so a positive angle is clockwise as the
// driver sees it.
inline Pose wheelTurn(const WheelHub& hub, float angleRad)
{
    const Quat turn = fromAxisAngle(hub.axis, angleRad);
    return {turn, hub.center - rotate(turn, hub.center)};
}
}  // namespace srxr::detection
