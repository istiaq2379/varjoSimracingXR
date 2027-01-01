// MenuHotkey: launcher.json's "headsetMenu" section, the headset menu's key, panel and
// position step (M5; SR-14, SR-19, UT-39), and when the menu's keys are taken from the game.
// Owner: frontend-dev.
//
// Portable C++17 with no ImGui or platform headers. What a key does once the menu has it
// is MenuModel, which knows nothing about this file.
#pragma once

#include "FileAccess.h"      // IsFileFn, ReadTextFn
#include "MaskHotkeys.h"     // maskswitch::HotkeysLoad
#include "RecenterHotkey.h"  // recenter::Hotkey
#include "SrxrCli.h"         // cli::GameList

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace srxr::frontend::menu {

// ---- launcher.json's "headsetMenu" section -------------------------------------------

inline constexpr const char* kMenuSection = "headsetMenu";

// Shift+Down, the default in schemas/launcher.schema.json.
recenter::Hotkey defaultMenuHotkey();

// The section without the hotkey. The member values are the schema's defaults.
struct MenuSettings {
    double distanceMeters = 1.2;  // from the eyes to the panel
    double belowEyeMeters = 0.2;  // the panel's centre below eye height; negative: above
    double widthMeters = 0.8;     // the height follows from the picture's shape
    std::uint32_t pictureWidthPixels = 1024;
    std::uint32_t pictureHeightPixels = 768;
    double positionStepMeters = 0.01;  // one press on a mask position line
    double turnStepDegrees = 0.5;      // one press on a mask turn line
};

struct MenuConfig {
    std::optional<recenter::Hotkey> hotkey;  // nullopt: none, and error says why
    std::string error;                       // e.g. "headsetMenu.hotkey (line 9 column 15): ..."
    MenuSettings settings;
    bool sectionMissing = false;        // valid JSON without the section: the defaults
    std::filesystem::path source;       // the file used; empty: the built-in defaults
    std::vector<std::string> problems;  // refused numbers and unknown fields, each named
};

// Reads the section from launcher.json text. A missing section or member gives the
// default. The hotkey is written as recenter.hotkey, but needs no modifier: it is only
// to be registered while a game is in front (keysToRegister). A bad value costs only
// itself: a refused hotkey leaves none, a refused number its default. Broken JSON, or a
// section that isn't an object, leaves no hotkey. Refused as the hotkey, without a
// modifier: Up, Down, Left and Right, which work the open menu (Enter is no hotkey name
// at all).
MenuConfig parseMenuConfig(std::string_view launcherJsonText);

// The same from the first launcher.json that has the section (findLauncherSection); the
// defaults when none has. A file that can't be read or is broken is refused, not
// skipped. The texts then name the file.
MenuConfig loadMenuConfig(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile,
                          const ReadTextFn& readText);

// One key, one action: a menu hotkey that is the recenter hotkey (nullopt: there is none)
// or a mask's is taken away, with an error that names the other action. Call it after
// maskswitch::refuseRepeatedHotkeys.
void refuseRepeatedHotkey(MenuConfig& config, const std::optional<recenter::Hotkey>& recenterHotkey,
                          const maskswitch::HotkeysLoad& maskHotkeys);

// ---- When the keys are registered ----------------------------------------------------

// The process that is each game's window: games[].layerProcess, or the exe candidates'
// file names for a game without one (then the exe srxr starts is the game itself).
std::vector<std::string> gameProcesses(const cli::GameList& games);

struct GameProcessesLoad {
    std::vector<std::string> processes;
    std::string error;  // why there are none; names the file
};
// gameProcesses of the launcher.json srxr would use: the first that exists, and a broken one
// is refused, never skipped.
GameProcessesLoad loadGameProcesses(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir,
                                    const IsFileFn& isFile, const ReadTextFn& readText);

struct KeysToRegister {
    bool menuKey = false;         // headsetMenu.hotkey
    bool navigationKeys = false;  // Up, Down, Left, Right and Enter
};
// Adds what isn't there yet, whatever the case of its letters.
void addProcesses(std::vector<std::string>& processes, const std::vector<std::string>& more);

bool operator==(const KeysToRegister& a, const KeysToRegister& b);
bool operator!=(const KeysToRegister& a, const KeysToRegister& b);

// frontProcess: the exe of the window in front, a file name or a full path, compared
// case-insensitively (ASCII); empty when unknown. The menu key only while a game is in
// front, the navigation keys only when the menu is open as well.
KeysToRegister keysToRegister(std::string_view frontProcess, const std::vector<std::string>& gameProcesses, bool menuOpen);

}  // namespace srxr::frontend::menu
