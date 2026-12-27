#pragma once

// The Windows side of PanelShare.h (IF-12, SR-19): the object names, and the shared memory
// and the launcher's process behind PanelShareOs. No Windows or D3D headers here.
//
// Names are in the session's own namespace (Local\) and end in the user's SID, so another
// Windows session or user never meets them:
//   Local\SimRacingXR.HeadsetPanel.<SID>                             the block
//   Local\SimRacingXR.HeadsetPanel.Texture.<SID>.<pid>.<textureId>   one texture
// The process id is in the texture's name because a game may still hold the texture of a
// launcher that is gone. Both objects are created with access for this user only.

#include "PanelShare.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace srxr::panel
{
inline constexpr size_t kPanelNameChars = 256;  // a SID is at most 184 characters

struct PanelName {
    wchar_t text[kPanelNameChars] = {};
};

// The SID of the user this process runs as, as text. False with the cause on failure and
// on other platforms. Call it at session start, not per frame.
bool panelUserSid(PanelName& sid, PanelError& error) noexcept;

// The names above. False when it would not fit. Neither allocates.
bool panelBlockName(const PanelName& sid, PanelName& name) noexcept;
bool panelTextureName(const PanelName& sid, uint32_t launcherPid, uint32_t textureId, PanelName& name) noexcept;

// The real PanelShareOs, or nullptr with the cause (no SID, out of memory, another
// platform). nameSuffix is for tests only: it is added to the block's name, so a test never
// meets a launcher that is really running.
std::unique_ptr<PanelShareOs> makeWindowsPanelShareOs(PanelError& error, const wchar_t* nameSuffix = L"") noexcept;
}  // namespace srxr::panel
