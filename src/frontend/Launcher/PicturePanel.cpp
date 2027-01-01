// PicturePanel: "Find in a picture" in the launcher (M7b; SR-20).
#include "PicturePanel.h"

#include "LauncherLogic.h"  // pathToUtf8
#include "OnnxPartModelWin.h"
#include "PictureFileWin.h"
#include "WinUtil.h"

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <utility>

namespace srxr::frontend::picture {

namespace det = srxr::detection;

namespace {

const ImVec4 kRed(0.95f, 0.40f, 0.35f, 1.0f);
const ImVec4 kGreen(0.35f, 0.85f, 0.45f, 1.0f);
const ImVec4 kGrey(0.65f, 0.65f, 0.65f, 1.0f);

void text(const ImVec4& color, const std::string& words)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(words.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

const char* nameOf(det::PartKind kind) { return kind == det::PartKind::Wheel ? "Steering wheel" : "Button box"; }

ImU32 colorOf(det::PartKind kind) { return kind == det::PartKind::Wheel ? IM_COL32(90, 220, 120, 255) : IM_COL32(255, 180, 60, 255); }

}  // namespace

PicturePanel::PicturePanel(void* hwnd, std::filesystem::path dataRoot, std::filesystem::path launcherDir, ApplyFn apply)
    : hwnd_(hwnd),
      dataRoot_(std::move(dataRoot)),
      launcherDir_(std::move(launcherDir)),
      apply_(std::move(apply)),
      settings_(loadSettings(dataRoot_, launcherDir_, isFileStd, readTextFileStd))
{
}

void PicturePanel::start(const std::filesystem::path& file)
{
    file_ = file;
    error_.clear();
    info_.clear();
    const std::filesystem::path model = modelFile(dataRoot_, launcherDir_, isFileStd);
    const std::filesystem::path runtime = launcherDir_ / "onnxruntime.dll";
    try {
        search_ = std::async(std::launch::async, [file, model, runtime, settings = settings_.settings, alone = alone_] {
            Found found;
            std::optional<det::ColourPicture> picture = readPicture(file, settings.maxPicturePixels, found.error);
            if (!picture) {
                return found;
            }
            found.picture = std::move(*picture);
            det::PartModel use;  // none: the outline search alone
            std::string modelError;
            if (!model.empty()) {  // opened each time, so a newly trained one is used at once
                if (auto opened = det::openPartModel(model, runtime, modelError)) {
                    use = std::move(*opened);
                }
            }
            found.find = det::findInPicture(found.picture, use, alone, settings.find);
            if (!modelError.empty()) {
                found.find.note = modelError + " " + found.find.note;
            }
            return found;
        });
    } catch (const std::exception& e) {
        error_ = std::string("The search can't start: ") + e.what() + ".";
    }
}

void PicturePanel::take(Found found)
{
    texture_.Reset();
    found_.reset();
    if (!found.error.empty()) {
        error_ = found.error;
        return;
    }
    found_ = std::move(found);
    if (!device_) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(found_->picture.width);
    desc.Height = static_cast<UINT>(found_->picture.height);
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data{found_->picture.rgba.data(), 4 * desc.Width, 0};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device_->CreateTexture2D(&desc, &data, &texture)) || FAILED(device_->CreateShaderResourceView(texture.Get(), nullptr, &texture_))) {
        error_ = "The picture can't be shown, but what was found in it holds.";
    }
}

void PicturePanel::drawPicture()
{
    if (!texture_) {
        return;
    }
    const float width = static_cast<float>(found_->picture.width), height = static_cast<float>(found_->picture.height);
    const float scale = std::min({1.0f, ImGui::GetContentRegionAvail().x / width, ImGui::GetFontSize() * 24.0f / height});
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Image(reinterpret_cast<ImTextureID>(texture_.Get()), ImVec2(width * scale, height * scale));
    ImDrawList* const lines = ImGui::GetWindowDrawList();
    for (std::size_t i = 0; i < found_->find.parts.size(); ++i) {
        const det::PicturePart& part = found_->find.parts[i];
        const ImVec2 from(at.x + part.box.left * scale, at.y + part.box.top * scale);
        lines->AddRect(from, ImVec2(at.x + part.box.right * scale, at.y + part.box.bottom * scale), colorOf(part.kind), 0.0f, 0, 3.0f);
        const std::string label = std::to_string(i + 1);
        const ImVec2 size = ImGui::CalcTextSize(label.c_str());
        lines->AddRectFilled(from, ImVec2(from.x + size.x + 8.0f, from.y + size.y + 4.0f), colorOf(part.kind));
        lines->AddText(ImVec2(from.x + 4.0f, from.y + 2.0f), IM_COL32(0, 0, 0, 255), label.c_str());
    }
}

void PicturePanel::drawPart(std::size_t index)
{
    const det::PicturePart& part = found_->find.parts[index];
    ImGui::PushID(static_cast<int>(index));
    std::string line = std::to_string(index + 1) + ". " + nameOf(part.kind);
    line += part.byModel ? ", " + std::to_string(static_cast<int>(std::lround(part.score * 100.0f))) + " % sure" : ", from its outline";
    ImGui::TextColored(kGreen, "%s", line.c_str());

    double& widthCm = widthCm_[static_cast<std::size_t>(part.kind)];
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
    ImGui::InputDouble("Its real width", &widthCm, 0.0, 0.0, "%.1f cm");
    const double widthM = widthCm / 100.0;
    const double heightM = det::heightFromWidth(part, widthM);
    if (widthCm > 0.0) {
        ImGui::SameLine();
        ImGui::Text("so %.1f cm high", heightM * 100.0);
    }
    ImGui::BeginDisabled(!(widthCm > 0.0));
    if (ImGui::Button(part.kind == det::PartKind::Wheel ? "Use this size for the wheel's mask" : "Use this size for the button box's mask")) {
        std::string error;
        info_.clear();
        error_.clear();
        if (apply_(part.kind, widthM, heightM, error)) {
            info_ = "Done. The mask has this size now and is where it was; move it into place in Masks (rig.json) or in the headset menu.";
        } else {
            error_ = "Not changed: " + error;
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

void PicturePanel::draw()
{
    if (search_.valid() && search_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            take(search_.get());
        } catch (const std::exception& e) {
            error_ = std::string("The search failed: ") + e.what() + ".";
        }
    }
    if (!ImGui::CollapsingHeader("Find in a picture", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::PushID("findinpicture");
    text(kGrey, "Marks the steering wheel and the button box in a picture of your rig and gives their masks the right size. "
                "The picture stays on this PC. Take it from straight ahead: from the side a part looks narrower than it is.");
    const bool busy = search_.valid();
    const bool model = !modelFile(dataRoot_, launcherDir_, isFileStd).empty();
    if (!model) {
        text(kGrey, "There is no trained model yet, so the picture must show one part alone on a plain background, or cut out. "
                    "tools/part-detector in the repository says how to train one.");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        if (ImGui::BeginCombo("The picture shows", nameOf(alone_))) {
            for (const det::PartKind kind : {det::PartKind::Wheel, det::PartKind::ButtonBox}) {
                if (ImGui::Selectable(nameOf(kind), kind == alone_)) {
                    alone_ = kind;
                }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Open a picture...")) {
        std::string error;
        if (const auto file = choosePicture(hwnd_, error)) {
            start(*file);
        } else {
            error_ = error;
        }
    }
    ImGui::EndDisabled();
    if (busy) {
        ImGui::SameLine();
        ImGui::TextColored(kGrey, "Looking");
    }
    for (const std::string& problem : settings_.problems) {
        text(kRed, "launcher.json: " + problem);
    }
    if (found_) {
        ImGui::TextColored(kGrey, "%s", pathToUtf8(file_.filename()).c_str());
        drawPicture();
        for (std::size_t i = 0; i < found_->find.parts.size(); ++i) {
            drawPart(i);
        }
        if (!found_->find.note.empty()) {
            text(found_->find.parts.empty() ? kRed : kGrey, found_->find.note);
        }
    }
    if (!error_.empty()) {
        text(kRed, error_);
    }
    if (!info_.empty()) {
        text(kGreen, info_);
    }
    ImGui::PopID();
}

}  // namespace srxr::frontend::picture
