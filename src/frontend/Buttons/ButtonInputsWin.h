// ButtonInputsWin: the buttons of wheels and button boxes through DirectInput 8, and the key
// state (Windows only; M8c, SR-18, IF-11). Owner: frontend-dev. Opened in the background and
// non-exclusive, and the keys are only looked at, so the game gets every press too.
#pragma once

#include "ButtonMapping.h"

#include <memory>
#include <string>

namespace srxr::frontend::buttons {

// hwnd: the launcher's main window, which DirectInput wants. nullptr with the cause.
std::unique_ptr<ButtonInputs> makeWindowsButtonInputs(void* hwnd, std::string& error);

}  // namespace srxr::frontend::buttons
