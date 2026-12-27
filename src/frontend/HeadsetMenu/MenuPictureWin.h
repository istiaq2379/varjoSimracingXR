// MenuPictureWin: draws the headset menu with Dear ImGui into the texture shared with the
// layer (Windows only; M5; SR-19, IF-12). Owner: frontend-dev.
//
// It has its own ImGui context, so the launcher's window doesn't notice it, and uses the
// launcher's D3D11 device on the UI thread.
#pragma once

#include "MenuPublisher.h"

#include "PanelTexture.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>

struct ImGuiContext;
struct ImFont;

namespace srxr::frontend::menu {

class MenuPictureWin final : public MenuPicture {
public:
    // fontFolder: Windows' font folder, UTF-8. The fonts are made here, for a picture of
    // this size, so the first opening has no more than the texture to make.
    MenuPictureWin(ID3D11Device* device, ID3D11DeviceContext* context, std::uint32_t widthPixels, std::uint32_t heightPixels,
                   const std::string& fontFolder);
    ~MenuPictureWin() override;
    MenuPictureWin(const MenuPictureWin&) = delete;
    MenuPictureWin& operator=(const MenuPictureWin&) = delete;

    bool create(std::uint32_t textureId, std::uint32_t widthPixels, std::uint32_t heightPixels, std::uint64_t& adapterLuid,
                std::string& error) override;
    DrawResult draw(const MenuView& view, std::string& error) override;

    ID3D11Texture2D* texture() const { return shared_.texture.Get(); }  // nullptr before create

private:
    void render(const MenuView& view);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    panel::PanelTexture shared_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
    float width_ = 0.0f;
    float height_ = 0.0f;
    ImGuiContext* imgui_ = nullptr;
    bool backend_ = false;
    ImFont* lineFont_ = nullptr;
    ImFont* smallFont_ = nullptr;
};

}  // namespace srxr::frontend::menu
