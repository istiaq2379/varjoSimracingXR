// MenuSession: the headset menu while the launcher runs (M5; SR-14, SR-19, UT-39): which
// keys it wants from Windows now, what a key press does, and what the panel shows.
// Owner: frontend-dev.
//
// Portable C++17 with no Windows, ImGui or file code. MenuActions carries the actions out
// (LauncherApp); HeadsetMenuWin.h registers the keys, watches the window in front and shows
// the view.
#pragma once

#include "LayerState.h"
#include "MenuHotkey.h"
#include "MenuModel.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace srxr::frontend::menu {

// ---- The actions, carried out by the launcher -------------------------------------------

// Shown at the bottom of the menu: one short sentence. Empty: nothing to say.
struct MenuMessage {
    std::string text;
    bool failed = false;
};
bool operator==(const MenuMessage& a, const MenuMessage& b);

// rig.json's position_m of the mask that stands for the layout, in metres (x, y, z).
using MaskPosition = std::optional<std::array<double, 3>>;

class MenuActions {
public:
    virtual ~MenuActions() = default;

    // The state as the files have it. nullopt: it can't be read.
    virtual KnownSwitches switches() const = 0;
    virtual MaskPosition maskPosition() const = 0;

    virtual MenuMessage setMask(maskswitch::MaskGroup group, bool on) = 0;
    virtual MenuMessage recenter() = 0;
    virtual MenuMessage moveMasks(Axis axis, double metres) = 0;
};

// ---- The keys ---------------------------------------------------------------------------

struct KeyBinding {
    MenuKey key;
    recenter::Hotkey hotkey;
    std::string name;  // for messages, e.g. "Enter"
    bool repeats;      // holding the key down presses it again: Left and Right only
};

inline constexpr std::size_t kMenuKeyCount = 6;  // the values of MenuKey

// The keys to have registered for `keys`, the menu key first.
std::vector<KeyBinding> keyBindings(const KeysToRegister& keys, const recenter::Hotkey& menuHotkey);

// ---- What the panel shows -----------------------------------------------------------------

struct MenuView {
    struct Row {
        std::string label;
        std::string value;  // "On", "Off", "35.0 cm down", "Unknown"; empty for a button
        LineKind kind = LineKind::Button;
        std::optional<bool> on;  // for the colour; the value says it in words
        bool selected = false;
    };
    std::array<Row, kMenuLines.size()> rows;
    MenuMessage message;  // the last action's result, else a hint about the selected line
    std::string keys;     // the line at the bottom
};
// Equal views need no new picture.
bool operator==(const MenuView& a, const MenuView& b);
inline bool operator!=(const MenuView& a, const MenuView& b) { return !(a == b); }

// "35.0 cm down": the direction in words instead of a sign (rig space: +X right, +Y up, +Z back
// towards the driver). "0.0 cm" when it rounds to zero.
std::string positionText(Axis axis, double metres);

// ---- The session ----------------------------------------------------------------------------

class MenuSession {
public:
    // menuHotkey: MenuConfig::hotkey, which must be there. games: gameProcesses.
    // actions must outlive the session.
    MenuSession(const recenter::Hotkey& menuHotkey, double positionStepMeters, std::vector<std::string> games, MenuActions& actions);

    // The window in front has changed: its exe and process id. Empty and 0: not known.
    // The menu stays open when the game loses focus, without its keys.
    void frontChanged(std::string_view process, std::uint32_t pid);

    // The game that was in front last; 0: none yet. Watch it, and say when it ends: an open
    // menu closes then.
    std::uint32_t gamePid() const { return gamePid_; }
    void gameEnded();

    // What the layer says about the rig's centre, and the recenter hotkey (empty: none). While
    // the centre is needed the menu says so. It then opens by itself, on Recenter, once per
    // game process, when that game is in front; and closes when the centre is there or
    // masking is off, unless it was opened with the key. While masking is off the menu says
    // that, with the reason, and never asks for a recenter.
    void layerState(const std::optional<LayerState>& state, const std::string& recenterKey);

    KeysToRegister wantedKeys() const;

    // One press: the menu changes, and an action is carried out before this returns. A key
    // that isn't wanted now is ignored, since a press can still be on its way when the keys
    // are given back.
    void press(MenuKey key);

    // Closes the menu without a key, e.g. because it can't be shown.
    void close();
    // Shows a message, e.g. a write that failed after moveMasks had returned. It stays until
    // the next action, another line or the next opening.
    void say(MenuMessage message);

    bool isOpen() const { return model_.isOpen(); }
    MenuView view() const;

private:
    recenter::Hotkey menuHotkey_;
    std::vector<std::string> games_;
    MenuActions& actions_;
    MenuModel model_;
    std::string front_;
    std::uint32_t gamePid_ = 0;
    MenuMessage message_;

    void followCentre();
    std::optional<LayerState> layer_;
    std::string recenterKey_;
    std::uint32_t openedFor_ = 0;   // the game process the menu has opened by itself for
    bool openedByItself_ = false;  // the menu that is open now
};

}  // namespace srxr::frontend::menu
