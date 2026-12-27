// MenuSession: the headset menu's keys, actions and texts (SR-14, SR-19).
#include "MenuSession.h"

#include <cmath>
#include <cstdio>
#include <utility>

namespace srxr::frontend::menu {

namespace {

// Windows virtual-key codes (WinUser.h VK_...), written out so this file needs no windows.h.
constexpr std::uint32_t kVkEnter = 0x0D;
constexpr std::uint32_t kVkLeft = 0x25;
constexpr std::uint32_t kVkUp = 0x26;
constexpr std::uint32_t kVkRight = 0x27;
constexpr std::uint32_t kVkDown = 0x28;

constexpr const char* kNoRig = "rig.json can't be used; see the launcher's window.";

const char* hint(MenuLine line, bool known)
{
    switch (line) {
    case MenuLine::CabinMask:
    case MenuLine::WheelMask:
    case MenuLine::ButtonBoxMask:
        return known ? "" : "The mask switches can't be read; see the launcher's window.";
    case MenuLine::Recenter: return "Sit as you drive and look straight ahead, then press Enter.";
    case MenuLine::PositionX: return known ? "All masks move together. Left key: left. Right key: right." : kNoRig;
    case MenuLine::PositionY: return known ? "All masks move together. Left key: down. Right key: up." : kNoRig;
    case MenuLine::PositionZ: return known ? "All masks move together. Left key: forward. Right key: back, towards you." : kNoRig;
    case MenuLine::Close: break;
    }
    return "";
}

}  // namespace

bool operator==(const MenuMessage& a, const MenuMessage& b)
{
    return a.text == b.text && a.failed == b.failed;
}

std::vector<KeyBinding> keyBindings(const KeysToRegister& keys, const recenter::Hotkey& menuHotkey)
{
    std::vector<KeyBinding> bindings;
    if (keys.menuKey) {
        bindings.push_back({MenuKey::ToggleMenu, menuHotkey, recenter::toString(menuHotkey), false});
    }
    if (keys.navigationKeys) {
        bindings.push_back({MenuKey::Up, {0, kVkUp}, "Up", false});
        bindings.push_back({MenuKey::Down, {0, kVkDown}, "Down", false});
        bindings.push_back({MenuKey::Left, {0, kVkLeft}, "Left", true});
        bindings.push_back({MenuKey::Right, {0, kVkRight}, "Right", true});
        bindings.push_back({MenuKey::Enter, {0, kVkEnter}, "Enter", false});
    }
    return bindings;
}

bool operator==(const MenuView& a, const MenuView& b)
{
    for (std::size_t i = 0; i < a.rows.size(); ++i) {
        const MenuView::Row& x = a.rows[i];
        const MenuView::Row& y = b.rows[i];
        if (x.label != y.label || x.value != y.value || x.kind != y.kind || x.on != y.on || x.selected != y.selected) {
            return false;
        }
    }
    return a.message == b.message && a.keys == b.keys;
}

std::string positionText(Axis axis, double metres)
{
    static constexpr const char* kDirections[3][2] = {{"left", "right"}, {"down", "up"}, {"forward", "back"}};
    const double tenths = std::round(metres * 1000.0);
    if (tenths == 0.0) {
        return "0.0 cm";
    }
    char text[48];
    std::snprintf(text, sizeof(text), "%.1f cm ", std::fabs(tenths) / 10.0);
    return std::string(text) + kDirections[static_cast<int>(axis)][tenths > 0.0 ? 1 : 0];
}

MenuSession::MenuSession(const recenter::Hotkey& menuHotkey, double positionStepMeters, std::vector<std::string> games,
                         MenuActions& actions)
    : menuHotkey_(menuHotkey), games_(std::move(games)), actions_(actions), model_(positionStepMeters)
{
}

void MenuSession::frontChanged(std::string_view process, std::uint32_t pid)
{
    front_ = process;
    if (wantedKeys().menuKey) {
        gamePid_ = pid;
    }
    followCentre();
}

void MenuSession::layerState(const std::optional<LayerState>& state, const std::string& recenterKey)
{
    layer_ = state;
    recenterKey_ = recenterKey;
    followCentre();
}

void MenuSession::followCentre()
{
    if (!layer_ || !layer_->running) {
        return;
    }
    if (layer_->centre != Centre::Needed) {
        if (openedByItself_) {
            close();
        }
        return;
    }
    const bool inFront = wantedKeys().menuKey && gamePid_ == layer_->processId;
    if (!inFront || openedFor_ == layer_->processId) {
        return;
    }
    openedFor_ = layer_->processId;
    if (!model_.isOpen()) {  // an open menu shows it already
        model_.open(MenuLine::Recenter);
        openedByItself_ = true;
        message_ = {};
    }
}

void MenuSession::gameEnded()
{
    gamePid_ = 0;
    close();
}

KeysToRegister MenuSession::wantedKeys() const
{
    return keysToRegister(front_, games_, model_.isOpen());
}

void MenuSession::press(MenuKey key)
{
    const KeysToRegister keys = wantedKeys();
    if (key == MenuKey::ToggleMenu ? !keys.menuKey : !keys.navigationKeys) {
        return;
    }
    if (key == MenuKey::ToggleMenu) {
        openedByItself_ = false;
    }
    const MenuLine before = model_.selected();
    const MenuAction action = model_.press(key, actions_.switches());
    if (std::holds_alternative<OpenMenu>(action) || model_.selected() != before) {
        message_ = {};
    }
    if (const auto* mask = std::get_if<SetMask>(&action)) {
        message_ = actions_.setMask(mask->group, mask->on);
    } else if (std::holds_alternative<RecenterRig>(action)) {
        message_ = actions_.recenter();
    } else if (const auto* move = std::get_if<MoveMasks>(&action)) {
        message_ = actions_.moveMasks(move->axis, move->meters);
    }
}

void MenuSession::close()
{
    model_.close();
    openedByItself_ = false;
}

void MenuSession::say(MenuMessage message)
{
    message_ = std::move(message);
}

MenuView MenuSession::view() const
{
    const MaskPosition position = actions_.maskPosition();
    const auto rows = model_.rows(actions_.switches());
    MenuView view;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        MenuView::Row& row = view.rows[i];
        row.label = label(rows[i].line);
        row.kind = kind(rows[i].line);
        row.on = rows[i].on;
        row.selected = rows[i].selected;
        bool known = true;
        if (row.kind == LineKind::Switch) {
            known = row.on.has_value();
            row.value = !known ? "Unknown" : *row.on ? "On" : "Off";
        } else if (row.kind == LineKind::Step) {
            known = position.has_value();
            const std::size_t axis = rows[i].line == MenuLine::PositionX ? 0 : rows[i].line == MenuLine::PositionY ? 1 : 2;
            row.value = known ? positionText(static_cast<Axis>(axis), (*position)[axis]) : "Unknown";
        }
        if (row.selected) {
            view.message = !message_.text.empty()  ? message_
                           : centreNeeded(layer_) ? MenuMessage{centreText(layer_, recenterKey_), true}
                           : maskingOff(layer_)   ? MenuMessage{centreText(layer_, recenterKey_), false}
                                                  : MenuMessage{hint(rows[i].line, known), !known};
        }
    }
    const std::string menuKey = recenter::toString(menuHotkey_);
    view.keys = wantedKeys().navigationKeys ? "Up, Down: choose    Left, Right: change    Enter: press    " + menuKey + ": close"
                                            : "Click the game's window to use the keys";
    return view;
}

}  // namespace srxr::frontend::menu
