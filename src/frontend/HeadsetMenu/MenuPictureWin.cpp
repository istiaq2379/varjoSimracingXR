// MenuPictureWin: the menu's look, and the shared texture it is drawn into (SR-19, IF-12).
#include "MenuPictureWin.h"

#include "ImGuiContextScope.h"
#include "LauncherLogic.h"  // utf8ToPath

#include "imgui_impl_dx11.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace srxr::frontend::menu {

namespace {

// Sizes in pixels of a 1024 x 768 picture; another size scales them. At 0.8 m wide and
// 1.2 m away that picture has about 28 pixels per degree, so a line's text is 1.4 degrees.
constexpr float kDesignWidth = 1024.0f;
constexpr float kDesignHeight = 768.0f;
constexpr float kLineFont = 40.0f;
constexpr float kSmallFont = 30.0f;
constexpr float kMargin = 28.0f;
constexpr float kRowHeight = 51.0f;
constexpr float kFirstRow = 74.0f;
constexpr std::size_t kRowsShown = 10;  // what fits above the message

constexpr ImU32 kBackground = IM_COL32(16, 19, 24, 255);
constexpr ImU32 kRule = IM_COL32(58, 66, 78, 255);
constexpr ImU32 kText = IM_COL32(240, 243, 247, 255);
constexpr ImU32 kQuiet = IM_COL32(172, 182, 196, 255);
constexpr ImU32 kSelected = IM_COL32(255, 200, 60, 255);
constexpr ImU32 kSelectedText = IM_COL32(12, 12, 12, 255);
constexpr ImU32 kOn = IM_COL32(96, 220, 130, 255);
constexpr ImU32 kOff = IM_COL32(255, 150, 110, 255);
constexpr ImU32 kFailed = IM_COL32(255, 130, 120, 255);

// The layer holds the texture only while it copies it, on the game's render thread.
constexpr DWORD kBusyTimeoutMs = 5;

// Segoe UI Semibold, else Segoe UI, else ImGui's own font.
ImFont* loadFont(const std::string& folder, float pixels)
{
    ImFontAtlas& fonts = *ImGui::GetIO().Fonts;
    for (const char* name : {"\\seguisb.ttf", "\\segoeui.ttf"}) {
        const std::string file = folder + name;
        std::error_code ec;
        if (!folder.empty() && std::filesystem::is_regular_file(utf8ToPath(file), ec)) {
            if (ImFont* font = fonts.AddFontFromFileTTF(file.c_str(), pixels, nullptr, fonts.GetGlyphRangesDefault())) {
                return font;
            }
        }
    }
    ImFontConfig config;
    config.SizePixels = pixels;
    return fonts.AddFontDefault(&config);
}

// The value in at most this many pixels. A long name is cut, then its owner, and never the
// end.
std::string valueText(const MenuView::Row& row, ImFont& font, float pixels)
{
    const auto widthOf = [&font](const std::string& s) { return font.CalcTextSizeA(font.FontSize, 1.0e6f, 0.0f, s.c_str()).x; };
    if (row.selected && row.kind == LineKind::Button) {
        return "Press Enter";
    }
    const std::string before = row.selected ? "<  " : "";
    const std::string after = row.valueEnd + (row.selected ? "  >" : "");
    const float room = pixels - widthOf(before) - widthOf(after);
    const std::string owner = shortened(row.valueOwner, [&](const std::string& s) { return widthOf(s) <= room * 0.6f; });
    const float nameRoom = room - widthOf(owner);
    return before + shortened(row.value, [&](const std::string& s) { return widthOf(s) <= nameRoom; }) + owner + after;
}

void drawView(ImDrawList& list, const MenuView& view, ImFont* lineFont, ImFont* smallFont, float width, float height)
{
    const float unit = std::min(width / kDesignWidth, height / kDesignHeight);
    const float margin = kMargin * unit;
    const float rowHeight = kRowHeight * unit;
    const float lineSize = lineFont->FontSize;
    const float smallSize = smallFont->FontSize;
    const auto text = [&list](ImFont* font, float x, float y, ImU32 color, const std::string& s, float wrap = 0.0f) {
        list.AddText(font, font->FontSize, ImVec2(x, y), color, s.c_str(), s.c_str() + s.size(), wrap);
    };

    text(smallFont, margin, (kFirstRow * unit - smallSize) * 0.5f, kQuiet, "SimRacingXR");

    float y = kFirstRow * unit;
    const std::size_t first = firstShownRow(view, kRowsShown);
    const std::size_t end = std::min(first + kRowsShown, view.rows.size());
    const char* const more = end == view.rows.size() ? "More above" : first == 0 ? "More below" : "More above and below";
    if (view.rows.size() > kRowsShown) {
        const float moreWidth = smallFont->CalcTextSizeA(smallSize, 1.0e6f, 0.0f, more).x;
        text(smallFont, width - margin - moreWidth, (kFirstRow * unit - smallSize) * 0.5f, kQuiet, more);
    }
    for (std::size_t i = first; i < end; ++i) {
        const MenuView::Row& row = view.rows[i];
        if (row.selected) {
            list.AddRectFilled(ImVec2(margin * 0.5f, y), ImVec2(width - margin * 0.5f, y + rowHeight), kSelected, 8.0f * unit);
        } else {
            list.AddLine(ImVec2(margin, y + rowHeight), ImVec2(width - margin, y + rowHeight), kRule, std::max(1.0f, unit));
        }
        const float textY = y + (rowHeight - lineSize) * 0.5f;
        text(lineFont, margin, textY, row.selected ? kSelectedText : kText, row.label);
        const float labelWidth = lineFont->CalcTextSizeA(lineSize, 1.0e6f, 0.0f, row.label.c_str()).x;
        const std::string value = valueText(row, *lineFont, width - 3.0f * margin - labelWidth);
        const float valueWidth = lineFont->CalcTextSizeA(lineSize, 1.0e6f, 0.0f, value.c_str()).x;
        const ImU32 color = row.selected ? kSelectedText : !row.on ? kText : *row.on ? kOn : kOff;
        text(lineFont, width - margin - valueWidth, textY, color, value);
        y += rowHeight;
    }

    const float keysTop = height - smallSize * 1.6f;
    list.AddLine(ImVec2(margin, keysTop - smallSize * 0.3f), ImVec2(width - margin, keysTop - smallSize * 0.3f), kRule, std::max(1.0f, unit));
    // Smaller when a long hotkey or a wider font doesn't fit.
    const float keysWidth = smallFont->CalcTextSizeA(smallSize, 1.0e6f, 0.0f, view.keys.c_str()).x;
    const float keysSize = smallSize * std::min(1.0f, (width - 2.0f * margin) / keysWidth);
    list.AddText(smallFont, keysSize, ImVec2(margin, keysTop), kQuiet, view.keys.c_str());

    // Between the lines and the keys; what doesn't fit is cut there.
    const float messageTop = y + smallSize * 0.3f;
    list.PushClipRect(ImVec2(0.0f, messageTop), ImVec2(width, keysTop - smallSize * 0.4f));
    text(smallFont, margin, messageTop, view.message.failed ? kFailed : kText, view.message.text, width - 2.0f * margin);
    list.PopClipRect();
}

std::string failedCall(const char* what, HRESULT hr)
{
    char text[128];
    std::snprintf(text, sizeof(text), "%s failed, hr 0x%08lX", what, static_cast<unsigned long>(hr));
    return text;
}

}  // namespace

MenuPictureWin::MenuPictureWin(ID3D11Device* device, ID3D11DeviceContext* context, std::uint32_t widthPixels,
                               std::uint32_t heightPixels, const std::string& fontFolder)
    : device_(device), context_(context), width_(static_cast<float>(widthPixels)), height_(static_cast<float>(heightPixels))
{
    ImGuiContext* const window = ImGui::GetCurrentContext();
    imgui_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(window);  // CreateContext makes a first context the current one
    const CurrentContext current(imgui_);
    ImGui::GetIO().IniFilename = nullptr;
    const float unit = std::min(width_ / kDesignWidth, height_ / kDesignHeight);
    lineFont_ = loadFont(fontFolder, kLineFont * unit);
    smallFont_ = loadFont(fontFolder, kSmallFont * unit);
    backend_ = ImGui_ImplDX11_Init(device, context) && ImGui_ImplDX11_CreateDeviceObjects();
}

MenuPictureWin::~MenuPictureWin()
{
    {
        const CurrentContext current(imgui_);
        if (ImGui::GetIO().BackendRendererUserData != nullptr) {
            ImGui_ImplDX11_Shutdown();
        }
    }
    ImGui::DestroyContext(imgui_);
}

bool MenuPictureWin::create(std::uint32_t textureId, std::uint32_t widthPixels, std::uint32_t heightPixels,
                            std::uint64_t& adapterLuid, std::string& error)
{
    target_.Reset();
    if (!backend_) {
        error = "Dear ImGui could not make its Direct3D 11 objects";
        return false;
    }
    panel::PanelError why;
    if (!panel::createPanelTexture(device_.Get(), widthPixels, heightPixels, textureId, shared_, why)) {
        error = why.text;
        return false;
    }
    const HRESULT hr = device_->CreateRenderTargetView(shared_.texture.Get(), nullptr, target_.GetAddressOf());
    if (FAILED(hr)) {
        error = failedCall("CreateRenderTargetView for the menu's texture", hr);
        shared_.reset();
        return false;
    }
    adapterLuid = shared_.adapterLuid;
    width_ = static_cast<float>(widthPixels);
    height_ = static_cast<float>(heightPixels);
    return true;
}

MenuPicture::DrawResult MenuPictureWin::draw(const MenuView& view, std::string& error)
{
    if (!target_) {
        error = "the menu has no texture";
        return DrawResult::Failed;
    }
    HRESULT hr = shared_.mutex->AcquireSync(panel::kPanelMutexKey, kBusyTimeoutMs);
    if (hr == static_cast<HRESULT>(WAIT_TIMEOUT)) {
        return DrawResult::Busy;
    }
    if (hr != S_OK) {  // WAIT_ABANDONED, a success code, too: the game ended while it had the texture
        error = failedCall("taking the menu's texture", hr);
        return DrawResult::Failed;
    }
    render(view);
    hr = shared_.mutex->ReleaseSync(panel::kPanelMutexKey);
    if (FAILED(hr)) {
        error = failedCall("giving back the menu's texture", hr);
        return DrawResult::Failed;
    }
    return DrawResult::Drawn;
}

void MenuPictureWin::render(const MenuView& view)
{
    const CurrentContext current(imgui_);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(width_, height_);
    io.DeltaTime = 1.0f / 60.0f;  // nothing moves; ImGui wants a time above 0
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    drawView(*ImGui::GetBackgroundDrawList(), view, lineFont_, smallFont_, width_, height_);
    ImGui::Render();

    const ImVec4 clear = ImGui::ColorConvertU32ToFloat4(kBackground);
    ID3D11RenderTargetView* const target = target_.Get();
    context_->OMSetRenderTargets(1, &target, nullptr);
    context_->ClearRenderTargetView(target, &clear.x);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    context_->OMSetRenderTargets(0, nullptr, nullptr);  // the window sets its own for each frame
    context_->Flush();
}

}  // namespace srxr::frontend::menu
