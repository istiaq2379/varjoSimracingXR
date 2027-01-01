// MenuModel: what each key does in the headset menu (SR-19).
#include "MenuModel.h"

namespace srxr::frontend::menu {

namespace {

// nullopt: not a mask switch.
std::optional<maskswitch::MaskGroup> maskGroup(MenuLine line)
{
    switch (line) {
    case MenuLine::CabinMask: return maskswitch::MaskGroup::Cabin;
    case MenuLine::WheelMask: return maskswitch::MaskGroup::Wheel;
    case MenuLine::ButtonBoxMask: return maskswitch::MaskGroup::ButtonBox;
    default: return std::nullopt;
    }
}

// A switch line's state; nullopt: not a switch, or not known.
std::optional<bool> stateOf(MenuLine line, const KnownSwitches& switches)
{
    if (!switches || kind(line) != LineKind::Switch) {
        return std::nullopt;
    }
    const std::optional<maskswitch::MaskGroup> group = maskGroup(line);
    return group ? maskswitch::isOn(*switches, *group) : switches->outline;
}

Axis axisOf(MenuLine line)
{
    switch (line) {
    case MenuLine::PositionY: return Axis::Y;
    case MenuLine::PositionZ: return Axis::Z;
    default: return Axis::X;
    }
}

}  // namespace

const char* label(MenuLine line)
{
    switch (line) {
    case MenuLine::CabinMask: return "Cabin mask";
    case MenuLine::WheelMask: return "Wheel mask";
    case MenuLine::ButtonBoxMask: return "Button box mask";
    case MenuLine::Outlines: return "Show outlines";
    case MenuLine::Recenter: return "Recenter";
    case MenuLine::MaskToMove: return "Mask to move";
    case MenuLine::PositionX: return "Left / right";
    case MenuLine::PositionY: return "Down / up";
    case MenuLine::PositionZ: return "Forward / back";
    case MenuLine::TurnYaw: return "Turn (yaw)";
    case MenuLine::TurnPitch: return "Tilt (pitch)";
    case MenuLine::TurnRoll: return "Lean (roll)";
    case MenuLine::MaskKeys: return "Key for this mask";
    case MenuLine::DesktopKeys: return "Key for the desktop";
    case MenuLine::FittedWheel: return "Wheel fitted";
    case MenuLine::FittedButtonBox: return "Button box fitted";
    case MenuLine::SettingsOf: return "Settings of";
    case MenuLine::SettingsPart: return "Part";
    case MenuLine::Setting: return "Setting";
    case MenuLine::SettingValue: return "Value";
    case MenuLine::Close: break;
    }
    return "Close";
}

LineKind kind(MenuLine line)
{
    switch (line) {
    case MenuLine::CabinMask:
    case MenuLine::WheelMask:
    case MenuLine::ButtonBoxMask:
    case MenuLine::Outlines: return LineKind::Switch;
    case MenuLine::PositionX:
    case MenuLine::PositionY:
    case MenuLine::PositionZ:
    case MenuLine::TurnYaw:
    case MenuLine::TurnPitch:
    case MenuLine::TurnRoll: return LineKind::Step;
    case MenuLine::MaskKeys:
    case MenuLine::DesktopKeys: return LineKind::Keys;
    case MenuLine::MaskToMove: return LineKind::Choice;
    case MenuLine::FittedWheel:
    case MenuLine::FittedButtonBox:
    case MenuLine::SettingsOf:
    case MenuLine::SettingsPart:
    case MenuLine::Setting:
    case MenuLine::SettingValue: return LineKind::Other;
    case MenuLine::Recenter:
    case MenuLine::Close: break;
    }
    return LineKind::Button;
}

void MenuModel::open(MenuLine selected)
{
    open_ = true;
    selected_ = 0;
    while (kMenuLines[selected_] != selected) {
        ++selected_;  // kMenuLines has every line
    }
}

MenuAction MenuModel::press(MenuKey key, const KnownSwitches& switches)
{
    if (key == MenuKey::ToggleMenu) {
        open_ = !open_;
        if (!open_) {
            return CloseMenu{};
        }
        selected_ = 0;
        return OpenMenu{};
    }
    if (!open_) {
        return NoAction{};
    }
    if (key == MenuKey::Up) {
        selected_ = (selected_ + kMenuLines.size() - 1) % kMenuLines.size();
        return NoAction{};
    }
    if (key == MenuKey::Down) {
        selected_ = (selected_ + 1) % kMenuLines.size();
        return NoAction{};
    }
    const MenuAction action = change(key, switches);
    if (std::holds_alternative<CloseMenu>(action)) {
        open_ = false;
    }
    return action;
}

MenuAction MenuModel::change(MenuKey key, const KnownSwitches& switches) const
{
    const MenuLine line = selected();
    if (kind(line) == LineKind::Switch) {
        const std::optional<bool> on = stateOf(line, switches);
        const bool wanted = key == MenuKey::Enter ? !on.value_or(false) : key == MenuKey::Right;
        if (!on || wanted == *on) {
            return NoAction{};
        }
        if (const std::optional<maskswitch::MaskGroup> group = maskGroup(line)) {
            return SetMask{*group, wanted};
        }
        return SetOutlines{wanted};
    }
    if (kind(line) == LineKind::Other) {
        return ChangeOther{line, key == MenuKey::Left ? -1 : 1};
    }
    if (line == MenuLine::MaskToMove) {
        return ChooseMask{key == MenuKey::Left ? -1 : 1};
    }
    if (kind(line) == LineKind::Step) {
        if (key == MenuKey::Enter) {
            return NoAction{};
        }
        const double way = key == MenuKey::Right ? 1.0 : -1.0;
        switch (line) {
        case MenuLine::TurnYaw: return TurnMask{Angle::Yaw, -way * steps_.degrees};
        case MenuLine::TurnPitch: return TurnMask{Angle::Pitch, way * steps_.degrees};
        case MenuLine::TurnRoll: return TurnMask{Angle::Roll, -way * steps_.degrees};
        default: return MoveMasks{axisOf(line), way * steps_.metres};
        }
    }
    if (kind(line) == LineKind::Keys && key != MenuKey::Right) {
        return ChangeKeys{line, key == MenuKey::Enter};
    }
    if (key != MenuKey::Enter) {
        return NoAction{};
    }
    if (line == MenuLine::Recenter) {
        return RecenterRig{};
    }
    return CloseMenu{};
}

std::array<MenuRow, kMenuLines.size()> MenuModel::rows(const KnownSwitches& switches) const
{
    std::array<MenuRow, kMenuLines.size()> rows{};
    for (std::size_t i = 0; i < kMenuLines.size(); ++i) {
        rows[i].line = kMenuLines[i];
        rows[i].selected = i == selected_;
        rows[i].on = stateOf(kMenuLines[i], switches);
    }
    return rows;
}

}  // namespace srxr::frontend::menu
