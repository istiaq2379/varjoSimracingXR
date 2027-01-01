// ImGuiContextScope: makes a picture's own Dear ImGui context the current one while it lives; the
// window's comes back after. Windows only, UI thread only. Owner: frontend-dev.
#pragma once

#include "imgui.h"

namespace srxr::frontend::menu {

class CurrentContext {
public:
    explicit CurrentContext(ImGuiContext* context) : before_(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(context); }
    ~CurrentContext() { ImGui::SetCurrentContext(before_); }
    CurrentContext(const CurrentContext&) = delete;
    CurrentContext& operator=(const CurrentContext&) = delete;

private:
    ImGuiContext* before_;
};

}  // namespace srxr::frontend::menu
