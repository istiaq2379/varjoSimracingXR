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
    case MenuLine::Recenter: return "Recenter";
    case MenuLine::MaskToMove: return "Mask to move";
    case MenuLine::PositionX: return "Left / right";
    case MenuLine::PositionY: return "Down / up";
    case MenuLine::PositionZ: return "Forward / back";
    case MenuLine::Close: break;
    }
    return "Close";
}

LineKind kind(MenuLine line)
{
    switch (line) {
    case MenuLine::CabinMask:
    case MenuLine::WheelMask:
    case MenuLine::ButtonBoxMask: return LineKind::Switch;
    case MenuLine::PositionX:
    case MenuLine::PositionY:
    case MenuLine::PositionZ: return LineKind::Step;
    case MenuLine::MaskToMove: return LineKind::Choice;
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
    if (const std::optional<maskswitch::MaskGroup> group = maskGroup(line)) {
        if (!switches) {
            return NoAction{};
        }
        const bool isOn = maskswitch::isOn(*switches, *group);
        const bool wanted = key == MenuKey::Enter ? !isOn : key == MenuKey::Right;
        if (wanted == isOn) {
            return NoAction{};
        }
        return SetMask{*group, wanted};
    }
    if (line == MenuLine::MaskToMove) {
        return ChooseMask{key == MenuKey::Left ? -1 : 1};
    }
    if (kind(line) == LineKind::Step) {
        if (key == MenuKey::Enter) {
            return NoAction{};
        }
        return MoveMasks{axisOf(line), key == MenuKey::Right ? positionStepMeters_ : -positionStepMeters_};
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
        const std::optional<maskswitch::MaskGroup> group = maskGroup(kMenuLines[i]);
        if (group && switches) {
            rows[i].on = maskswitch::isOn(*switches, *group);
        }
    }
    return rows;
}

}  // namespace srxr::frontend::menu
