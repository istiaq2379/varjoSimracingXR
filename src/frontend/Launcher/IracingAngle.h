// IracingAngle: the steering angle from iRacing's telemetry, the other angle source of
// pipeline.json (M10; SR-03, IF-07; UT-19). Owner: frontend-dev.
//
// iRacing shares its telemetry in a block of memory that any program may read; this only
// reads. Portable: the Windows part that opens the block is in WheelDeviceWin.cpp.
#pragma once

#include <cstddef>
#include <string>

namespace srxr::frontend::wheelinput {

inline constexpr const wchar_t* kIracingMemoryName = L"Local\\IRSDKMemMapFileName";

// The steering angle in radians, positive to the right, from the newest complete sample.
// False with the cause: iRacing isn't running, or the block isn't laid out as expected.
bool readIracingAngle(const unsigned char* block, std::size_t size, double& angleRad, std::string& error);

}  // namespace srxr::frontend::wheelinput
