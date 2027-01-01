// DesktopPictureWin: captures a monitor with DXGI Desktop Duplication and draws it, with the
// mouse pointer, into the texture shared with the layer (Windows only; M12b; SR-19, IF-12).
// Owner: frontend-dev.
//
// On the launcher's D3D11 device and UI thread, with an ImGui context of its own, as
// MenuPictureWin. Windows only captures a monitor on the graphics adapter of that device.
#pragma once

#include "DesktopPanel.h"

#include "PanelTexture.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>
#include <vector>

struct ImGuiContext;

namespace srxr::frontend::menu {

class DesktopPictureWin final : public DesktopPicture {
public:
    DesktopPictureWin(ID3D11Device* device, ID3D11DeviceContext* context);
    ~DesktopPictureWin() override;
    DesktopPictureWin(const DesktopPictureWin&) = delete;
    DesktopPictureWin& operator=(const DesktopPictureWin&) = delete;

    bool open(std::uint32_t monitor, PixelSize& desktop, std::string& error) override;
    void close() override;
    bool create(std::uint32_t textureId, PixelSize size, std::uint64_t& adapterLuid, std::string& error) override;
    Result draw(std::string& error) override;

private:
    Result takeFrame(std::string& error);
    HRESULT keepFrame(IDXGIResource* frame, const DXGI_OUTDUPL_FRAME_INFO& info);
    HRESULT keepPointer(const DXGI_OUTDUPL_FRAME_INFO& info);
    void render();

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    panel::PanelTexture shared_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_;
    PixelSize size_;
    ImGuiContext* imgui_ = nullptr;
    bool backend_ = false;

    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> capture_;
    PixelSize desktop_;  // upright
    std::uint32_t quarterTurns_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> frame_;  // the last frame: a pointer that moves comes without one
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frameView_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> pointerView_;
    std::vector<std::uint8_t> pointerBytes_;
    PixelSize pointerSize_;
    POINT pointerAt_{};  // its picture's top left corner
    bool pointerVisible_ = false;
    bool changed_ = false;  // since the last picture drawn
};

}  // namespace srxr::frontend::menu
