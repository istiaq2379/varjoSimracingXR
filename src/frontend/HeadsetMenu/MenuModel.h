// MenuModel: the headset menu's lines, its selection and what each key does (M5; SR-19,
// UT-39). Owner: frontend-dev.
//
// Portable C++17 with no Windows, ImGui or file code. A key goes in, an action comes out,
// and the caller carries it out. The model keeps no mask state: each call gets the
// switches as mask-switches.cfg has them, so the menu can't disagree with that file.
#pragma once

#include "MaskSwitchFile.h"  // MaskGroup, MaskSwitches

#include <array>
#include <cstddef>
#include <optional>
#include <variant>

namespace srxr::frontend::menu {

enum class MenuKey { ToggleMenu, Up, Down, Left, Right, Enter };

// ---- The lines -------------------------------------------------------------------

enum class MenuLine {
    CabinMask, WheelMask, ButtonBoxMask, Outlines, Recenter, MaskToMove, PositionX, PositionY, PositionZ,
    TurnYaw, TurnPitch, TurnRoll, MaskKeys, DesktopKeys, FittedWheel, FittedButtonBox, SettingsOf, SettingsPart, Setting, SettingValue, Close
};

// From top to bottom.
inline constexpr std::array<MenuLine, 21> kMenuLines = {
    MenuLine::CabinMask,  MenuLine::WheelMask, MenuLine::ButtonBoxMask, MenuLine::Outlines,  MenuLine::Recenter,
    MenuLine::MaskToMove, MenuLine::PositionX, MenuLine::PositionY,     MenuLine::PositionZ,
    MenuLine::TurnYaw,    MenuLine::TurnPitch, MenuLine::TurnRoll,      MenuLine::MaskKeys,  MenuLine::DesktopKeys,
    MenuLine::FittedWheel, MenuLine::FittedButtonBox, MenuLine::SettingsOf, MenuLine::SettingsPart, MenuLine::Setting, MenuLine::SettingValue,
    MenuLine::Close,
};

// Other: a choice of the launcher's own, which the menu only shows and passes on (M18).
// Keys: the keys and buttons that do something in the game (M23).
enum class LineKind { Switch, Button, Choice, Step, Other, Keys };

const char* label(MenuLine line);  // "Cabin mask", "Left / right", ...
LineKind kind(MenuLine line);

// ---- The actions -----------------------------------------------------------------

// Rig space, as src/detection: +X right, +Y up, -Z forward.
enum class Axis { X, Y, Z };
// In the order of rotation_deg. More is left, up and left.
enum class Angle { Yaw, Pitch, Roll };

struct NoAction {};
struct OpenMenu {};   // the menu has just opened: place the panel
struct CloseMenu {};  // the menu has just closed
struct SetMask {      // write this state to the mask switch file
    maskswitch::MaskGroup group;
    bool on;
};
struct SetOutlines {  // the same for the lines around the masks
    bool on;
};
struct RecenterRig {};
struct ChooseMask {  // the next one in the list of masks to move (+1), or the one before (-1)
    int step;
};
struct MoveMasks {  // move the mask chosen on MaskToMove, or all, by this much, on top of the moves before it
    Axis axis;
    double meters;
};
struct TurnMask {  // turn the mask chosen on MaskToMove about its own middle
    Angle angle;
    double degrees;
};
struct ChangeKeys {  // a Keys line: ask for a key or button to add, or take away those it has
    MenuLine line;
    bool add;
};
struct ChangeOther {  // an Other line: the next one or a step more (+1), or back (-1)
    MenuLine line;
    int step;
};
using MenuAction = std::variant<NoAction, OpenMenu, CloseMenu, SetMask, SetOutlines, RecenterRig, ChooseMask, MoveMasks, TurnMask, ChangeKeys, ChangeOther>;

// ---- The menu --------------------------------------------------------------------

// The mask switches as read from the file; nullopt while they aren't known
// (MaskSwitchStore::known), and then the switch lines do nothing.
using KnownSwitches = std::optional<maskswitch::MaskSwitches>;

struct MenuRow {  // what to draw for one line
    MenuLine line;
    bool selected;
    std::optional<bool> on;  // a Switch line's state; nullopt: another kind, or not known
};

// What one press moves or turns: headsetMenu.positionStepMeters and turnStepDegrees.
struct MenuSteps {
    double metres = 0.0;
    double degrees = 0.0;
};

class MenuModel {
public:
    explicit MenuModel(const MenuSteps& steps) : steps_(steps) {}

    // One press, at most one action.
    // - ToggleMenu opens and closes. While the menu is closed, every other key does nothing.
    // - Opening always selects the first line, so the same presses do the same thing every
    //   time, without looking.
    // - Up and Down move the selection and wrap around at the ends.
    // - A switch: Left is off, Right is on (nothing when it is already so), Enter flips it.
    // - A button: Enter presses it. Close also closes the menu.
    // - Mask to move: Left is the one before, Right and Enter the next. Which mask that is,
    //   the caller knows.
    // - An Other line: Left is -1, Right and Enter +1.
    // - A position: Left is one step in the minus direction of the axis, Right one step plus.
    // - A turn: Left is one step left or down, Right one step right or up.
    // - A Keys line: Enter asks for one more, Left takes them away.
    MenuAction press(MenuKey key, const KnownSwitches& switches);

    // Opens it with this line selected, or closes it, without a key.
    void open(MenuLine selected);
    void close() { open_ = false; }

    bool isOpen() const { return open_; }
    MenuLine selected() const { return kMenuLines[selected_]; }

    std::array<MenuRow, kMenuLines.size()> rows(const KnownSwitches& switches) const;

private:
    MenuAction change(MenuKey key, const KnownSwitches& switches) const;  // Left, Right and Enter

    MenuSteps steps_;
    bool open_ = false;
    std::size_t selected_ = 0;
};

}  // namespace srxr::frontend::menu
