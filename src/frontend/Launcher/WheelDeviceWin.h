// WheelDeviceWin: the steering wheel through DirectInput 8 (Windows only; M7, SR-03, IF-03).
// Owner: frontend-dev. Opened in the background and non-exclusive, so the game keeps the
// wheel and its force feedback.
#pragma once

#include "WheelReader.h"

#include <memory>
#include <string>

namespace srxr::frontend::wheelinput {

// hwnd: the launcher's main window, which DirectInput wants. nullptr with the cause.
std::unique_ptr<WheelDevice> makeDirectInputWheel(void* hwnd, std::string& error);

// The angle from iRacing's telemetry instead (pipeline.json's angle_source iracing; M10).
std::unique_ptr<WheelDevice> makeIracingWheel();

}  // namespace srxr::frontend::wheelinput
