// PicturePanel: "Find in a picture" in the launcher (M7b; SR-20). The person opens a picture,
// the wheel and the button boxes in it are marked, and their sizes go to the masks. Windows
// only, UI thread only; the picture is read and searched on a thread of its own. Pictures
// stay on the PC and aren't copied.
#pragma once

#include "PartDetector.h"
#include "PictureFinderConfig.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <filesystem>
#include <functional>
#include <future>
#include <optional>
#include <string>

namespace srxr::frontend::picture {

class PicturePanel {
public:
    // Puts a part of this real size (metres) into rig.json. False with the cause.
    using ApplyFn = std::function<bool(detection::PartKind kind, double widthM, double heightM, std::string& error)>;

    PicturePanel(void* hwnd, std::filesystem::path dataRoot, std::filesystem::path launcherDir, ApplyFn apply);

    void setDevice(ID3D11Device* device) { device_ = device; }
    void draw();

private:
    struct Found {
        detection::ColourPicture picture;
        detection::PictureFind find;
        std::string error;  // the picture can't be read
    };

    void start(const std::filesystem::path& file);
    void take(Found found);
    void drawPicture();
    void drawPart(std::size_t index);

    void* hwnd_;
    std::filesystem::path dataRoot_;
    std::filesystem::path launcherDir_;
    ApplyFn apply_;
    SettingsLoad settings_;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;

    detection::PartKind alone_ = detection::PartKind::Wheel;
    std::filesystem::path file_;
    std::future<Found> search_;
    std::optional<Found> found_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture_;
    std::array<double, detection::kPartKinds> widthCm_{};  // typed by the person; 0: not yet
    std::string error_;
    std::string info_;
};

}  // namespace srxr::frontend::picture
