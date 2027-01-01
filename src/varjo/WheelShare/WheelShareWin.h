#pragma once

// The Windows side of WheelShare.h: a section named Local\SimRacingXR.Wheel.<SID>, for this
// user and Windows session only, as the headset menu's (PanelShareWin.h).

#include "WheelShare.h"

#include <memory>

namespace srxr::wheel
{
// nullptr with the cause (no SID, out of memory, another platform). nameSuffix is for tests
// only, so that a test never meets a launcher that is really running.
std::unique_ptr<WheelShareOs> makeWindowsWheelShareOs(PanelError& error, const wchar_t* nameSuffix = L"") noexcept;
}  // namespace srxr::wheel
