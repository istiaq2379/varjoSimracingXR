// PictureFinderConfig: launcher.json's pictureFinder section (M7b; SR-14, SR-20, UT-48).
// Owner: frontend-dev. Portable C++17 with no ImGui or platform headers.
#pragma once

#include "FileAccess.h"  // IsFileFn, ReadTextFn
#include "PartDetector.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace srxr::frontend::picture {

inline constexpr const char* kSection = "pictureFinder";

// The defaults of schemas/launcher.schema.json.
struct Settings {
    detection::PictureFindLimits find{0.5f, 0.1f, {40, 0.02, 200}};
    int maxPicturePixels = 1600;  // a larger picture is made this long on its longer side
};

struct SettingsLoad {
    Settings settings;
    std::vector<std::string> problems;  // refused values, each with its field; the default is used
};

SettingsLoad parseSettings(std::string_view launcherJsonText, bool* sectionMissing = nullptr);
// The person's launcher.json, else the bundled one, else the defaults.
SettingsLoad loadSettings(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile,
                          const ReadTextFn& readText);

// The trained model: the person's own (<dataRoot>\SimRacingXR\models\parts.onnx) before the
// one beside the launcher (<exeDir>\models\parts.onnx). Empty: there is none.
std::filesystem::path ownModelFile(const std::filesystem::path& dataRoot);
std::filesystem::path modelFile(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile);

}  // namespace srxr::frontend::picture
