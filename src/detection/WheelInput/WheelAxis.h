#pragma once

// WheelAxis: the wheel's raw steering value as -1 to 1 (M7; SR-03, IF-03, UT-07). Header
// only, plain C++17; reading the device is the launcher's (src/frontend/Launcher).

#include <algorithm>

namespace srxr::detection
{
// A device's axis range. centre needn't be the middle: each side is scaled by itself.
struct WheelAxis {
    long min = 0;
    long center = 0;
    long max = 0;
};

inline bool isUsable(const WheelAxis& axis) { return axis.min < axis.center && axis.center < axis.max; }

// min, centre and max give -1, 0 and 1; beyond them it stays there. 0 for an unusable axis.
inline double normalisedAxis(const WheelAxis& axis, long raw)
{
    if (!isUsable(axis)) {
        return 0.0;
    }
    const double off = static_cast<double>(raw) - static_cast<double>(axis.center);
    const double side = off < 0.0 ? static_cast<double>(axis.center) - static_cast<double>(axis.min)
                                  : static_cast<double>(axis.max) - static_cast<double>(axis.center);
    return std::clamp(off / side, -1.0, 1.0);
}
}  // namespace srxr::detection
