// PictureFinderConfig: launcher.json's pictureFinder section (M7b; SR-14, SR-20).
#include "PictureFinderConfig.h"

#include "JsonValue.h"
#include "LauncherLogic.h"  // pathToUtf8
#include "LauncherSection.h"

#include <algorithm>
#include <array>
#include <functional>

namespace srxr::frontend::picture {

namespace json = srxr::config::json;

namespace {

// The limits of schemas/launcher.schema.json.
struct Field {
    const char* name;
    double min;
    double max;
    bool whole;
    void (*set)(Settings&, double);
};
const std::array<Field, 6> kFields = {{
    {"minScore", 0.05, 0.99, false, [](Settings& s, double v) { s.find.minScore = static_cast<float>(v); }},
    {"marginShare", 0.0, 0.5, false, [](Settings& s, double v) { s.find.marginShare = static_cast<float>(v); }},
    {"backgroundTolerance", 1, 128, true, [](Settings& s, double v) { s.find.outline.backgroundTolerance = static_cast<int>(v); }},
    {"minAreaShare", 0.001, 0.9, false, [](Settings& s, double v) { s.find.outline.minAreaShare = v; }},
    {"outlinePoints", 16, 2000, true, [](Settings& s, double v) { s.find.outline.points = static_cast<std::size_t>(v); }},
    {"maxPicturePixels", 256, 4096, true, [](Settings& s, double v) { s.maxPicturePixels = static_cast<int>(v); }},
}};

std::string where(const json::Value& v, const std::string& name)
{
    return std::string(kSection) + (name.empty() ? "" : "." + name) + " (line " + std::to_string(v.line) + " column " + std::to_string(v.column) + "): ";
}

}  // namespace

SettingsLoad parseSettings(std::string_view launcherJsonText, bool* sectionMissing)
{
    SettingsLoad load;
    if (sectionMissing != nullptr) {
        *sectionMissing = false;
    }
    const json::ParseResult parsed = json::parse(launcherJsonText);
    if (!parsed.ok) {
        load.problems.push_back("not valid JSON: " + parsed.error + "; the defaults are used");
        return load;
    }
    const json::Value* section = parsed.value.type == json::Type::Object ? parsed.value.find(kSection) : nullptr;
    if (section == nullptr) {
        if (sectionMissing != nullptr) {
            *sectionMissing = true;
        }
        return load;
    }
    if (section->type != json::Type::Object) {
        load.problems.push_back(where(*section, "") + "must be an object; the defaults are used");
        return load;
    }
    for (const auto& [name, value] : section->members) {
        const std::string& wanted = name;
        const auto field = std::find_if(kFields.begin(), kFields.end(), [&wanted](const Field& f) { return wanted == f.name; });
        if (field == kFields.end()) {
            load.problems.push_back(where(value, name) + "unknown field, ignored");
        } else if (value.type != json::Type::Number || (field->whole && !value.integer) || !(value.number >= field->min && value.number <= field->max)) {
            load.problems.push_back(where(value, name) + "must be a " + (field->whole ? "whole " : "") + "number from " +
                                    json::formatNumber(field->min) + " to " + json::formatNumber(field->max) + "; the default is used");
        } else {
            field->set(load.settings, value.number);
        }
    }
    return load;
}

SettingsLoad loadSettings(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile,
                          const ReadTextFn& readText)
{
    SettingsLoad load;
    const SectionLookup lookup = findLauncherSection(kSection, dataRoot, exeDir, isFile, readText, [&load](const std::string& text) {
        bool missing = false;
        load = parseSettings(text, &missing);
        return !missing;
    });
    if (!lookup.found && !lookup.source.empty()) {  // a file that can't be read
        load = SettingsLoad{};
        load.problems.push_back(lookup.error + "; the defaults are used");
    }
    return load;
}

std::filesystem::path ownModelFile(const std::filesystem::path& dataRoot)
{
    return dataRoot / "SimRacingXR" / "models" / "parts.onnx";
}

std::filesystem::path modelFile(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile)
{
    for (const std::filesystem::path& file : {ownModelFile(dataRoot), exeDir / "models" / "parts.onnx"}) {
        if (isFile(file)) {
            return file;
        }
    }
    return {};
}

}  // namespace srxr::frontend::picture
