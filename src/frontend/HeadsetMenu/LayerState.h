// LayerState: what the layer in the game says about the rig's centre and the headset menu,
// read from layer-state.json (M5; SR-04, SR-19, IF-08). Only the layer writes that file. Owner:
// frontend-dev.
//
// Portable C++17. The person must see when there is no centre to use, since there are no
// masks until the recenter key is pressed; and when masking is off, since the key doesn't
// help then.
#pragma once

#include "FileAccess.h"  // ReadTextFn

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace srxr::frontend::menu {

enum class Centre {
    Restored,  // the saved centre is in use
    Set,       // the recenter key set it in this session
    Needed,    // the saved centre can't be used now, or the headset offers no STAGE (a space
               // fixed in the room): no masks until the recenter key is pressed
    Default,   // none was ever saved: the masks are where test-mask.cfg's box_anchor says
    Off,       // masking is off or can't work in this game: no masks, and the key doesn't help
};

struct LayerState {
    bool running = false;  // "session": the game's OpenXR session runs; false: it has ended
    Centre centre = Centre::Default;
    std::string reason;  // why the centre is needed or masking is off; may be empty
    bool menuOn = true;  // "menu": false when this game can't show the headset menu
    std::string menuReason;  // "menu_reason": why not; may be empty
    std::uint32_t processId = 0;
};
bool operator==(const LayerState& a, const LayerState& b);

// <dataRoot>\SimRacingXR\layer-state.json, lexically normal; empty when dataRoot is.
std::filesystem::path layerStatePath(const std::filesystem::path& dataRoot);

// nullopt for text that can't be used: not JSON, another version, or a field that is
// missing or has a value not listed above. "reason", "menu" (then on) and "menu_reason" may
// be missing. Other fields are ignored.
std::optional<LayerState> parseLayerState(std::string_view text);

// Whether the recenter key must be pressed now.
bool centreNeeded(const std::optional<LayerState>& state);
// Whether the running game has no masks whatever the person presses.
bool maskingOff(const std::optional<LayerState>& state);
// Whether the running game can't show the headset menu.
bool menuOff(const std::optional<LayerState>& state);

// One or two sentences for the person. recenterKey: e.g. "Ctrl+Alt+Home"; empty when
// there is no recenter hotkey.
std::string centreText(const std::optional<LayerState>& state, const std::string& recenterKey);
// The layer's reason, which is a full sentence, else "The menu can't be shown in this
// game."; empty unless menuOff.
std::string menuOffText(const std::optional<LayerState>& state);

class LayerStateReader {
public:
    using IsRunningFn = std::function<bool(std::uint32_t processId)>;

    // readText must not keep the layer from replacing the file (readWholeFile doesn't).
    LayerStateReader(std::filesystem::path file, ReadTextFn readText, IsRunningFn isRunning);

    // Reads the file. nullopt when there is none, it can't be used, or its process is gone.
    const std::optional<LayerState>& poll();
    const std::optional<LayerState>& state() const { return state_; }

private:
    std::filesystem::path file_;
    ReadTextFn readText_;
    IsRunningFn isRunning_;
    std::optional<LayerState> state_;
    std::string goneText_;  // the text of a process that is gone: not looked for again
};

}  // namespace srxr::frontend::menu
