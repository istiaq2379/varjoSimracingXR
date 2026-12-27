#pragma once

// Access for the current user only, for the headset menu's named objects (PanelShareWin.h).
// Windows only; include windows.h first.

#include "PanelShareWin.h"

namespace srxr::panel
{
class PanelSecurity
{
public:
    explicit PanelSecurity(const PanelName& sid) noexcept;
    ~PanelSecurity();
    PanelSecurity(const PanelSecurity&) = delete;
    PanelSecurity& operator=(const PanelSecurity&) = delete;

    // nullptr when the descriptor couldn't be made (GetLastError has the cause).
    SECURITY_ATTRIBUTES* attributes() noexcept { return m_descriptor != nullptr ? &m_attributes : nullptr; }

private:
    PSECURITY_DESCRIPTOR m_descriptor = nullptr;
    SECURITY_ATTRIBUTES m_attributes = {};
};
}  // namespace srxr::panel
