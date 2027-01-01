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
#include <functional>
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

// A mask of rig.json that is fitted now: the rig's own, the wheel's or the button box's.
struct RigMask {
    std::string key;        // names it whatever else changes; no two are the same
    std::string name;       // for the person: its name, else its id
    std::string id;         // unique for its owner
    std::string ownerKind;  // "rig", "wheel", "button box"
    std::string ownerName;
    std::array<double, 3> positionM{};  // position_m: metres in rig space (x, y, z)
    std::array<double, 3> rotationDeg{};  // rotation_deg: yaw, pitch, roll
    std::string hidden;     // why it isn't drawn now, one short sentence; empty: it is drawn
};
struct RigMaskList {
    std::vector<RigMask> masks;   // in the order to choose them in
    std::uint32_t readCount = 0;  // another number when rig.json has been read again
};
using RigMasks = std::optional<RigMaskList>;  // nullopt: rig.json can't be used

// What an Other line shows now (M18), and a hint for when it is selected.
struct ChoiceText {
    std::string value;
    std::string hint;
};

// What a Keys line is about (M23).
struct KeysFor {
    enum class What { Mask, AllMasks, Desktop };
    What what = What::Desktop;
    std::string maskId;  // Mask
    std::string name;    // for messages
};

class MenuActions {
public:
    virtual ~MenuActions() = default;

    // The state as the files have it. nullopt: it can't be read.
    virtual KnownSwitches switches() const = 0;
    virtual RigMasks rigMasks() const = 0;

    virtual MenuMessage setMask(maskswitch::MaskGroup group, bool on) = 0;
    virtual MenuMessage setOutlines(bool on) = 0;
    virtual MenuMessage recenter() = 0;
    // name: the mask as the menu shows it, for the message. When there is no such mask any
    // more nothing moves, never another mask.
    virtual MenuMessage moveMask(const std::string& key, const std::string& name, Axis axis, double metres) = 0;
    virtual MenuMessage moveAllMasks(Axis axis, double metres) = 0;

    virtual MenuMessage turnMask(const std::string& key, const std::string& name, Angle angle, double degrees) = 0;

    // The Keys lines: what is set now, empty for nothing; ask for the next key or button
    // pressed; stop asking; take them all away.
    virtual std::string keysText(const KeysFor&) const { return {}; }
    virtual bool askingForKey() const { return false; }
    virtual MenuMessage askForKey(const KeysFor&) { return {"Keys can't be set here.", true}; }
    virtual void stopAskingForKey() {}
    virtual MenuMessage removeKeys(const KeysFor&) { return {"Keys can't be set here.", true}; }

    // The Other lines. nullopt: there is nothing to choose.
    virtual std::optional<ChoiceText> otherText(MenuLine) { return std::nullopt; }
    virtual MenuMessage changeOther(MenuLine, int /*step*/) { return {"Nothing to choose here.", true}; }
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
        std::string value;       // "On", "Off", "35.0 cm down", "Wheel rim", "Unknown"; empty for a button
        std::string valueOwner;  // after a mask's name when two read the same: " (Wheel 1)"
        std::string valueEnd;    // after that: " (off)" for a mask that isn't drawn now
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

// The first of `shown` rows to draw, so that the selected one is among them.
std::size_t firstShownRow(const MenuView& view, std::size_t shown);

// "35.0 cm down": the direction in words instead of a sign (rig space: +X right, +Y up, +Z back
// towards the driver). "0.0 cm" when it rounds to zero.
std::string positionText(Axis axis, double metres);
// "left", "up", "back", ...; metres isn't 0.
const char* directionText(Axis axis, double metres);
// "12.5 deg left", and "0.0 deg" when it rounds to zero.
std::string turnText(Angle angle, double degrees);

// text when it fits, else as much of its start as fits with "..." after it. Never cuts a
// UTF-8 character in two.
std::string shortened(const std::string& text, const std::function<bool(const std::string&)>& fits);

// ---- The session ----------------------------------------------------------------------------
//
// The mask to move: at first the first one of rigMasks, and "All masks" after the last. The
// choice is kept by its key while the session lives. When that mask is gone the first one is
// chosen, never All masks. If a press on a position line finds it gone, Left and Right move
// nothing there until another key is pressed, so a key held down can't go on with another
// mask.
//
// All masks have no one position: their lines show how far they were moved together since
// the menu opened or rig.json was read again.

class MenuSession {
public:
    // menuHotkey: MenuConfig::hotkey, which must be there. games: gameProcesses.
    // actions must outlive the session.
    MenuSession(const recenter::Hotkey& menuHotkey, const MenuSteps& steps, std::vector<std::string> games, MenuActions& actions);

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
    // that, with the reason, and never asks for a recenter. If masking comes back and the
    // centre is needed, a menu that masking off had closed opens by itself again.
    // While the layer says that this game can't show the menu it is closed, and
    // every key, the menu key too, stays with the game.
    void layerState(const std::optional<LayerState>& state, const std::string& recenterKey);

    KeysToRegister wantedKeys() const;

    // One press: the menu changes, and an action is carried out before this returns. A key
    // that isn't wanted now is ignored, since a press can still be on its way when the keys
    // are given back.
    //
    // The menu key may contain a navigation key: Shift+Down has Down. If Shift is let go
    // first, Windows can send that key by itself. So after a press of such a menu key the
    // navigation key does nothing until menuKeyReleased.
    void press(MenuKey key);
    // The virtual key to watch now; call menuKeyReleased when it is up. 0: none.
    std::uint32_t waitsForRelease() const { return heldKey_ ? menuHotkey_.virtualKey : 0; }
    void menuKeyReleased() { heldKey_.reset(); }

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
    std::optional<MenuKey> heldKey_;  // ignored until the menu key is released

    struct Chosen {
        bool all = false;
        const RigMask* mask = nullptr;  // in the list given; nullptr: All masks, or there is none
        bool lost = false;              // the mask chosen before is gone
    };
    Chosen chosen(const RigMaskList& list) const;
    void choose(const RigMask* mask);  // nullptr: none
    void chooseNext(int step);
    void move(Axis axis, double metres);
    void turn(Angle angle, double degrees);
    // nullopt: there is no mask to set keys for.
    std::optional<KeysFor> keysFor(MenuLine line, const RigMasks& list) const;
    void changeKeys(MenuLine line, bool add, bool wasAsking);
    void restartShift();
    std::string lostText(const RigMaskList& list) const;
    bool allMasks_ = false;
    std::string chosenKey_;  // empty: none yet
    std::string chosenName_;
    std::string lostName_;  // not empty: this mask is gone, and moves wait for another key
    std::array<double, 3> shift_{};  // of all masks together
    std::uint32_t shiftRead_ = 0;    // the readCount shift_ counts from

    void followLayer();
    bool gameInFront() const;
    bool menuOffHere() const;  // the game that was in front last can't show the menu
    std::optional<LayerState> layer_;
    std::string recenterKey_;
    std::uint32_t openedFor_ = 0;   // the game process the menu has opened by itself for
    bool openedByItself_ = false;  // the menu that is open now
};

}  // namespace srxr::frontend::menu
