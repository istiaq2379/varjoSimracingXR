// MenuHotkey: launcher.json's headsetMenu section, without Windows (SR-14, SR-19).
#include "MenuHotkey.h"

#include "JsonValue.h"
#include "LauncherLogic.h"  // pathToUtf8
#include "LauncherSection.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <locale>
#include <sstream>

namespace srxr::frontend::menu {

namespace json = srxr::config::json;

namespace {

constexpr const char* kHotkeyField = "hotkey";

// The limits of schemas/launcher.schema.json.
struct LengthField {
    const char* name;
    double MenuSettings::*member;
    double min;
    double max;
};
constexpr LengthField kLengthFields[] = {
    {"distanceMeters", &MenuSettings::distanceMeters, 0.3, 5.0},
    {"belowEyeMeters", &MenuSettings::belowEyeMeters, -1.0, 1.0},
    {"widthMeters", &MenuSettings::widthMeters, 0.1, 3.0},
    {"positionStepMeters", &MenuSettings::positionStepMeters, 0.001, 0.1},
};

struct PixelField {
    const char* name;
    std::uint32_t MenuSettings::*member;
};
constexpr PixelField kPixelFields[] = {
    {"pictureWidthPixels", &MenuSettings::pictureWidthPixels},
    {"pictureHeightPixels", &MenuSettings::pictureHeightPixels},
};
constexpr double kMinPixels = 256;
constexpr double kMaxPixels = 2048;

std::string at(const json::Value& v)
{
    return " (line " + std::to_string(v.line) + " column " + std::to_string(v.column) + "): ";
}

std::string fieldPath(const std::string& name)
{
    return std::string(kMenuSection) + "." + name;
}

// "0.3", with a point whatever the locale.
std::string numberText(double number)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << number;
    return out.str();
}

// No hotkey, for a reason that isn't its own value; the default settings.
MenuConfig refused(const std::string& why)
{
    MenuConfig config;
    config.error = why;
    return config;
}

MenuConfig defaults()
{
    MenuConfig config;
    config.hotkey = defaultMenuHotkey();
    config.sectionMissing = true;
    return config;
}

std::string allowedFields()
{
    std::string names = kHotkeyField;
    for (const LengthField& field : kLengthFields) {
        names += std::string(", ") + field.name;
    }
    for (const PixelField& field : kPixelFields) {
        names += std::string(", ") + field.name;
    }
    return names;
}

bool isKnownField(const std::string& name)
{
    const auto hasName = [&name](const auto& field) { return name == field.name; };
    return name == kHotkeyField || std::any_of(std::begin(kLengthFields), std::end(kLengthFields), hasName) ||
           std::any_of(std::begin(kPixelFields), std::end(kPixelFields), hasName);
}

// The member's number; nullopt when it is missing or, with a problem added, refused.
std::optional<double> readNumber(const json::Value& section, const char* name, double min, double max, bool wholeNumber,
                                 std::vector<std::string>& problems)
{
    const json::Value* value = section.find(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    std::string why;
    if (value->type != json::Type::Number) {
        why = std::string("must be a number, not ") + json::toString(value->type);
    } else if (wholeNumber && !value->integer) {
        why = "must be a whole number, not " + value->text;
    } else if (!(value->number >= min && value->number <= max)) {
        why = "must be from " + numberText(min) + " to " + numberText(max) + ", not " + value->text;
    } else {
        return value->number;
    }
    problems.push_back(fieldPath(name) + at(*value) + why + "; the default is used");
    return std::nullopt;
}

void readHotkey(const json::Value& value, MenuConfig& config)
{
    config.hotkey.reset();
    const std::string where = fieldPath(kHotkeyField) + at(value);
    if (value.type != json::Type::String) {
        config.error = where + "must be a string, not " + json::toString(value.type);
        return;
    }
    recenter::Hotkey hotkey;
    std::string why;
    if (!recenter::parseHotkey(value.text, recenter::PlainKeys::Allowed, hotkey, why)) {
        config.error = where + why;
        return;
    }
    if (hotkey.modifiers == 0) {
        const std::string key = recenter::toString(hotkey);
        if (key == "Up" || key == "Down" || key == "Left" || key == "Right") {
            config.error = where + key + " is used inside the open menu; use another key or add a modifier";
            return;
        }
    }
    config.hotkey = hotkey;
}

std::string_view fileName(std::string_view path)
{
    const std::size_t separator = path.find_last_of("\\/");
    return separator == std::string_view::npos ? path : path.substr(separator + 1);
}

// ASCII only, whatever the locale.
bool sameProcess(std::string_view a, std::string_view b)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

}  // namespace

// ---- launcher.json's "headsetMenu" section -------------------------------------------

recenter::Hotkey defaultMenuHotkey()
{
    constexpr std::uint32_t kVkDown = 0x28;  // WinUser.h VK_DOWN
    return recenter::Hotkey{recenter::kModShift, kVkDown};
}

MenuConfig parseMenuConfig(std::string_view launcherJsonText)
{
    const json::ParseResult parsed = json::parse(launcherJsonText);
    if (!parsed.ok) {
        return refused("not valid JSON: " + parsed.error);
    }
    const json::Value& root = parsed.value;
    if (root.type != json::Type::Object) {
        return refused(std::string("(top level): must be an object, not ") + json::toString(root.type));
    }
    const json::Value* section = root.find(kMenuSection);
    if (section == nullptr) {
        return defaults();
    }
    if (section->type != json::Type::Object) {
        return refused(kMenuSection + at(*section) + "must be an object, not " + json::toString(section->type));
    }
    MenuConfig config;
    for (const auto& member : section->members) {
        if (!isKnownField(member.first)) {
            config.problems.push_back(fieldPath(member.first) + at(member.second) + "unknown field, ignored (allowed: " +
                                      allowedFields() + ")");
        }
    }
    config.hotkey = defaultMenuHotkey();
    if (const json::Value* hotkey = section->find(kHotkeyField)) {
        readHotkey(*hotkey, config);
    }
    for (const LengthField& field : kLengthFields) {
        if (const auto number = readNumber(*section, field.name, field.min, field.max, false, config.problems)) {
            config.settings.*field.member = *number;
        }
    }
    for (const PixelField& field : kPixelFields) {
        if (const auto number = readNumber(*section, field.name, kMinPixels, kMaxPixels, true, config.problems)) {
            config.settings.*field.member = static_cast<std::uint32_t>(*number);
        }
    }
    return config;
}

MenuConfig loadMenuConfig(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile,
                          const ReadTextFn& readText)
{
    MenuConfig config;
    const SectionLookup lookup =
        findLauncherSection(kMenuSection, dataRoot, exeDir, isFile, readText, [&config](const std::string& text) {
            config = parseMenuConfig(text);
            return !config.sectionMissing;
        });
    if (!lookup.found) {
        if (lookup.source.empty()) {  // no file has the section
            return defaults();
        }
        config = refused(lookup.error);
        config.source = lookup.source;
        return config;
    }
    config.source = lookup.source;
    const std::string prefix = pathToUtf8(lookup.source) + ": ";
    for (std::string& problem : config.problems) {
        problem.insert(0, prefix);
    }
    if (!config.error.empty()) {
        config.error.insert(0, prefix);
    }
    return config;
}

void refuseRepeatedHotkey(MenuConfig& config, const std::optional<recenter::Hotkey>& recenterHotkey,
                          const maskswitch::HotkeysLoad& maskHotkeys)
{
    if (!config.hotkey) {
        return;
    }
    std::string other;
    if (recenterHotkey && *config.hotkey == *recenterHotkey) {
        other = "recenter (recenter.hotkey)";
    }
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        const maskswitch::GroupHotkey& mask = maskHotkeys[group];
        if (other.empty() && mask.hotkey && *mask.hotkey == *config.hotkey) {
            other = std::string("the mask ") + maskswitch::displayName(group) + " (" + maskswitch::kHotkeysSection + "." +
                    maskswitch::hotkeyField(group) + ")";
        }
    }
    if (!other.empty()) {
        config.error = recenter::toString(*config.hotkey) + " is already the hotkey for " + other + ". Set another one as " +
                       fieldPath(kHotkeyField) + " in launcher.json and start the launcher again.";
        config.hotkey.reset();
    }
}

// ---- When the keys are registered ----------------------------------------------------

std::vector<std::string> gameProcesses(const cli::GameList& games)
{
    std::vector<std::string> processes;
    for (const cli::GameEntry& game : games.games) {
        if (!game.layerProcess.empty()) {
            processes.push_back(game.layerProcess);
            continue;
        }
        for (const std::string& exe : game.exeCandidates) {
            const std::string name(fileName(exe));
            if (!name.empty() && std::find(processes.begin(), processes.end(), name) == processes.end()) {
                processes.push_back(name);
            }
        }
    }
    return processes;
}

GameProcessesLoad loadGameProcesses(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir,
                                    const IsFileFn& isFile, const ReadTextFn& readText)
{
    GameProcessesLoad load;
    cli::GameListResult games;
    const SectionLookup lookup = findLauncherSection("games", dataRoot, exeDir, isFile, readText, [&games](const std::string& text) {
        games = cli::parseGameList(text);
        return true;  // every launcher.json must have the games
    });
    if (!lookup.found) {
        load.error = lookup.error;
    } else if (!games.ok) {
        load.error = pathToUtf8(lookup.source) + " is refused: " + games.error;
    } else {
        load.processes = gameProcesses(games.list);
    }
    return load;
}

bool operator==(const KeysToRegister& a, const KeysToRegister& b)
{
    return a.menuKey == b.menuKey && a.navigationKeys == b.navigationKeys;
}

bool operator!=(const KeysToRegister& a, const KeysToRegister& b)
{
    return !(a == b);
}

KeysToRegister keysToRegister(std::string_view frontProcess, const std::vector<std::string>& gameProcesses, bool menuOpen)
{
    const std::string_view front = fileName(frontProcess);
    const bool gameInFront = !front.empty() && std::any_of(gameProcesses.begin(), gameProcesses.end(),
                                                           [&](const std::string& game) { return sameProcess(front, game); });
    return KeysToRegister{gameInFront, gameInFront && menuOpen};
}

}  // namespace srxr::frontend::menu
