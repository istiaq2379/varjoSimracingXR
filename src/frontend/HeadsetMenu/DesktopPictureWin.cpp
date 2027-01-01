// DesktopPictureWin: the desktop's picture for the headset (M12b; SR-19, IF-12).
#include "DesktopPictureWin.h"

#include "ImGuiContextScope.h"

#include "imgui_impl_dx11.h"

#include <cstdio>

namespace srxr::frontend::menu {

namespace {

using Microsoft::WRL::ComPtr;

// The layer holds the texture only while it copies it, on the game's render thread.
constexpr DWORD kBusyTimeoutMs = 5;

std::string failedCall(const char* what, HRESULT hr)
{
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed, hr 0x%08lX", what, static_cast<unsigned long>(hr));
    return text;
}

ImTextureID imageId(ID3D11ShaderResourceView* view) { return static_cast<ImTextureID>(reinterpret_cast<std::intptr_t>(view)); }

// Windows doesn't promise the alpha of a captured frame, so it is drawn without blending.
void withoutBlending(const ImDrawList*, const ImDrawCmd* command)
{
    static_cast<ID3D11DeviceContext*>(command->UserCallbackData)->OMSetBlendState(nullptr, nullptr, 0xffffffff);
}

}  // namespace

DesktopPictureWin::DesktopPictureWin(ID3D11Device* device, ID3D11DeviceContext* context) : device_(device), context_(context)
{
    ImGuiContext* const window = ImGui::GetCurrentContext();
    imgui_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(window);  // CreateContext makes a first context the current one
    const CurrentContext current(imgui_);
    ImGui::GetIO().IniFilename = nullptr;
    backend_ = ImGui_ImplDX11_Init(device, context) && ImGui_ImplDX11_CreateDeviceObjects();
}

DesktopPictureWin::~DesktopPictureWin()
{
    {
        const CurrentContext current(imgui_);
        if (ImGui::GetIO().BackendRendererUserData != nullptr) {
            ImGui_ImplDX11_Shutdown();
        }
    }
    ImGui::DestroyContext(imgui_);
}

bool DesktopPictureWin::open(std::uint32_t monitor, PixelSize& desktop, std::string& error)
{
    close();
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    HRESULT hr = device_.As(&dxgi);
    if (SUCCEEDED(hr)) {
        hr = dxgi->GetAdapter(adapter.GetAddressOf());
    }
    if (FAILED(hr)) {
        error = failedCall("finding the graphics adapter", hr);
        return false;
    }
    // The main monitor is the one at 0, 0.
    std::vector<ComPtr<IDXGIOutput>> monitors;
    ComPtr<IDXGIOutput> output;
    for (UINT i = 0; SUCCEEDED(adapter->EnumOutputs(i, output.ReleaseAndGetAddressOf())); ++i) {
        DXGI_OUTPUT_DESC desc{};
        if (SUCCEEDED(output->GetDesc(&desc)) && desc.AttachedToDesktop) {
            const bool main = desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0;
            monitors.insert(main ? monitors.begin() : monitors.end(), output);
        }
    }
    if (monitor == 0 || monitor > monitors.size()) {
        error = "there is no monitor " + std::to_string(monitor) + " on the launcher's graphics adapter, which has " + std::to_string(monitors.size());
        return false;
    }
    ComPtr<IDXGIOutput1> output1;
    hr = monitors[monitor - 1].As(&output1);
    if (SUCCEEDED(hr)) {
        hr = output1->DuplicateOutput(device_.Get(), capture_.GetAddressOf());
    }
    if (FAILED(hr)) {
        error = hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE ? "too many programs capture the desktop already" : failedCall("capturing the desktop", hr);
        capture_.Reset();
        return false;
    }
    DXGI_OUTDUPL_DESC desc{};
    capture_->GetDesc(&desc);
    quarterTurns_ = desc.Rotation == DXGI_MODE_ROTATION_ROTATE90    ? 1
                    : desc.Rotation == DXGI_MODE_ROTATION_ROTATE180 ? 2
                    : desc.Rotation == DXGI_MODE_ROTATION_ROTATE270 ? 3
                                                                    : 0;
    DXGI_OUTPUT_DESC place{};
    output1->GetDesc(&place);
    desktop_ = {static_cast<std::uint32_t>(place.DesktopCoordinates.right - place.DesktopCoordinates.left),
                static_cast<std::uint32_t>(place.DesktopCoordinates.bottom - place.DesktopCoordinates.top)};
    desktop = desktop_;
    return true;
}

void DesktopPictureWin::close()
{
    capture_.Reset();
    frame_.Reset();
    frameView_.Reset();
    pointerView_.Reset();
    pointerVisible_ = false;
    changed_ = false;
}

bool DesktopPictureWin::create(std::uint32_t textureId, PixelSize size, std::uint64_t& adapterLuid, std::string& error)
{
    target_.Reset();
    if (!backend_) {
        error = "Dear ImGui could not make its Direct3D 11 objects";
        return false;
    }
    panel::PanelError why;
    if (!panel::createPanelTexture(device_.Get(), size.width, size.height, textureId, shared_, why)) {
        error = why.text;
        return false;
    }
    const HRESULT hr = device_->CreateRenderTargetView(shared_.texture.Get(), nullptr, target_.GetAddressOf());
    if (FAILED(hr)) {
        error = failedCall("CreateRenderTargetView for the desktop's texture", hr);
        shared_.reset();
        return false;
    }
    adapterLuid = shared_.adapterLuid;
    size_ = size;
    changed_ = frameView_ != nullptr;
    return true;
}

DesktopPicture::Result DesktopPictureWin::draw(std::string& error)
{
    if (!target_) {
        error = "the desktop has no texture";
        return Result::Failed;
    }
    if (const Result taken = takeFrame(error); taken == Result::Lost) {
        return taken;
    }
    if (!changed_ || !frameView_) {
        return Result::Same;
    }
    HRESULT hr = shared_.mutex->AcquireSync(panel::kPanelMutexKey, kBusyTimeoutMs);
    if (hr == static_cast<HRESULT>(WAIT_TIMEOUT)) {
        return Result::Busy;
    }
    if (hr != S_OK) {  // WAIT_ABANDONED, a success code, too: the game ended while it had the texture
        error = failedCall("taking the desktop's texture", hr);
        return Result::Failed;
    }
    render();
    hr = shared_.mutex->ReleaseSync(panel::kPanelMutexKey);
    if (FAILED(hr)) {
        error = failedCall("giving back the desktop's texture", hr);
        return Result::Failed;
    }
    changed_ = false;
    return Result::Drawn;
}

DesktopPicture::Result DesktopPictureWin::takeFrame(std::string& error)
{
    if (!capture_) {
        return Result::Lost;
    }
    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> frame;
    HRESULT hr = capture_->AcquireNextFrame(0, &info, frame.GetAddressOf());
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        return Result::Same;
    }
    if (SUCCEEDED(hr)) {
        hr = keepFrame(frame.Get(), info);
        if (SUCCEEDED(hr)) {
            hr = keepPointer(info);
        }
        const HRESULT released = capture_->ReleaseFrame();
        hr = FAILED(hr) ? hr : released;
    }
    if (FAILED(hr)) {
        error = failedCall("capturing the desktop", hr);
        return Result::Lost;
    }
    return Result::Drawn;
}

HRESULT DesktopPictureWin::keepFrame(IDXGIResource* frame, const DXGI_OUTDUPL_FRAME_INFO& info)
{
    if (info.LastPresentTime.QuadPart == 0 && frame_) {
        return S_OK;  // only the pointer changed
    }
    ComPtr<ID3D11Texture2D> texture;
    HRESULT hr = frame->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf()));
    if (SUCCEEDED(hr) && !frame_) {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;
        hr = device_->CreateTexture2D(&desc, nullptr, frame_.GetAddressOf());
        if (SUCCEEDED(hr)) {
            hr = device_->CreateShaderResourceView(frame_.Get(), nullptr, frameView_.GetAddressOf());
        }
    }
    if (FAILED(hr)) {
        return hr;
    }
    context_->CopyResource(frame_.Get(), texture.Get());
    changed_ = true;
    return S_OK;
}

HRESULT DesktopPictureWin::keepPointer(const DXGI_OUTDUPL_FRAME_INFO& info)
{
    if (info.LastMouseUpdateTime.QuadPart == 0) {
        return S_OK;
    }
    changed_ = true;
    pointerVisible_ = info.PointerPosition.Visible != FALSE;
    if (pointerVisible_) {  // the position counts only then
        pointerAt_ = info.PointerPosition.Position;
    }
    if (info.PointerShapeBufferSize == 0) {
        return S_OK;
    }
    pointerBytes_.resize(info.PointerShapeBufferSize);
    DXGI_OUTDUPL_POINTER_SHAPE_INFO shape{};
    UINT needed = 0;
    HRESULT hr = capture_->GetFramePointerShape(info.PointerShapeBufferSize, pointerBytes_.data(), &needed, &shape);
    if (FAILED(hr)) {
        return hr;
    }
    const PointerKind kind = shape.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME ? PointerKind::Monochrome
                             : shape.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_COLOR    ? PointerKind::Color
                                                                                      : PointerKind::MaskedColor;
    const PointerPicture picture = pointerPicture(kind, shape.Width, shape.Height, shape.Pitch, pointerBytes_);
    pointerView_.Reset();
    pointerSize_ = picture.size;
    if (picture.rgba.empty()) {
        return S_OK;
    }
    const CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_R8G8B8A8_UNORM, picture.size.width, picture.size.height, 1, 1, D3D11_BIND_SHADER_RESOURCE,
                                     D3D11_USAGE_IMMUTABLE);
    D3D11_SUBRESOURCE_DATA data{};
    data.pSysMem = picture.rgba.data();
    data.SysMemPitch = picture.size.width * 4;
    ComPtr<ID3D11Texture2D> texture;
    hr = device_->CreateTexture2D(&desc, &data, texture.GetAddressOf());
    return FAILED(hr) ? hr : device_->CreateShaderResourceView(texture.Get(), nullptr, pointerView_.GetAddressOf());
}

void DesktopPictureWin::render()
{
    const CurrentContext current(imgui_);
    const float width = static_cast<float>(size_.width), height = static_cast<float>(size_.height);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(width, height);
    io.DeltaTime = 1.0f / 60.0f;  // nothing moves; ImGui wants a time above 0
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const auto uv = cornersOf(quarterTurns_);
    const auto at = [&uv](std::size_t i) { return ImVec2(uv[i][0], uv[i][1]); };
    list.AddCallback(withoutBlending, context_.Get());
    list.AddImageQuad(imageId(frameView_.Get()), ImVec2(0, 0), ImVec2(width, 0), ImVec2(width, height), ImVec2(0, height), at(0), at(1), at(2), at(3));
    list.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    if (pointerVisible_ && pointerView_) {
        const float sx = width / static_cast<float>(desktop_.width), sy = height / static_cast<float>(desktop_.height);
        const ImVec2 from(static_cast<float>(pointerAt_.x) * sx, static_cast<float>(pointerAt_.y) * sy);
        list.AddImage(imageId(pointerView_.Get()), from,
                      ImVec2(from.x + static_cast<float>(pointerSize_.width) * sx, from.y + static_cast<float>(pointerSize_.height) * sy));
    }
    ImGui::Render();

    ID3D11RenderTargetView* const target = target_.Get();
    context_->OMSetRenderTargets(1, &target, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    context_->OMSetRenderTargets(0, nullptr, nullptr);  // the window sets its own for each frame
    context_->Flush();
}

}  // namespace srxr::frontend::menu
