// IracingAngle: what iRacing's telemetry says: the steering angle, the other angle source of
// pipeline.json (M10; SR-03, IF-07; UT-19), and whether the car stands still or is in the pits
// (M12; SR-05). Owner: frontend-dev.
//
// iRacing shares its telemetry in a block of memory that any program may read; this only
// reads. Portable: the Windows part that opens the block is in WheelDeviceWin.cpp.
#pragma once

#include "WheelShare.h"

#include <cstddef>
#include <optional>
#include <string>

namespace srxr::frontend::wheelinput {

inline constexpr const wchar_t* kIracingMemoryName = L"Local\\IRSDKMemMapFileName";

// The steering angle in radians, positive to the right, from the newest complete sample.
// False with the cause: iRacing isn't running, or the block isn't laid out as expected.
bool readIracingAngle(const unsigned char* block, std::size_t size, double& angleRad, std::string& error);

// The car's speed and whether it is on pit road, from the newest complete sample; nullopt
// without iRacing or without a speed in it.
std::optional<wheel::CarState> readIracingCar(const unsigned char* block, std::size_t size);

}  // namespace srxr::frontend::wheelinput
