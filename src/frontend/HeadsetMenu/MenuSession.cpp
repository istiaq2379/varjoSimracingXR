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
    case MenuLine::Outlines:
        return known ? "A line around each mask, to check that it fits." : "The mask switches can't be read; see the launcher's window.";
    case MenuLine::Recenter: return "Sit as you drive and look straight ahead, then press Enter.";
    case MenuLine::MaskToMove: return known ? "Left, Right: choose the mask that the next lines are about." : kNoRig;
    case MenuLine::PositionX: return known ? "Left key: left. Right key: right." : kNoRig;
    case MenuLine::PositionY: return known ? "Left key: down. Right key: up." : kNoRig;
    case MenuLine::PositionZ: return known ? "Left key: forward. Right key: back, towards you." : kNoRig;
    case MenuLine::TurnYaw: return known ? "Left key: turn left. Right key: turn right." : kNoRig;
    case MenuLine::TurnPitch: return known ? "Left key: the far side down. Right key: up." : kNoRig;
    case MenuLine::TurnRoll: return known ? "Left key: lean left. Right key: lean right." : kNoRig;
    default: break;
    }
    return "";
}

constexpr const char* kAllMasks = "All masks";

// What tells this mask from the others that read the same: nothing, its owner, or its id
// and owner, which together are always different.
std::string ownerText(const RigMaskList& list, const RigMask& mask)
{
    bool sameName = mask.name == kAllMasks;
    bool sameOwner = false;
    for (const RigMask& other : list.masks) {
        if (other.key != mask.key && other.name == mask.name) {
            sameName = true;
            sameOwner = sameOwner || other.ownerName == mask.ownerName;
        }
    }
    if (!sameName) {
        return "";
    }
    return sameOwner ? " (" + mask.id + ", " + mask.ownerKind + " " + mask.ownerName + ")" : " (" + mask.ownerName + ")";
}

// The message has three lines of room.
std::string shortForMessage(const std::string& text)
{
    constexpr std::size_t kMostBytes = 32;
    return shortened(text, [](const std::string& s) { return s.size() <= kMostBytes; });
}

std::string nameForMessage(const RigMaskList& list, const RigMask& mask)
{
    return shortForMessage(mask.name) + shortForMessage(ownerText(list, mask));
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
        if (x.label != y.label || x.value != y.value || x.valueOwner != y.valueOwner || x.valueEnd != y.valueEnd ||
            x.kind != y.kind || x.on != y.on || x.selected != y.selected) {
            return false;
        }
    }
    return a.message == b.message && a.keys == b.keys;
}

std::size_t firstShownRow(const MenuView& view, std::size_t shown)
{
    for (std::size_t i = shown; i < view.rows.size(); ++i) {
        if (view.rows[i].selected) {
            return i + 1 - shown;
        }
    }
    return 0;
}

const char* directionText(Axis axis, double metres)
{
    static constexpr const char* kDirections[3][2] = {{"left", "right"}, {"down", "up"}, {"forward", "back"}};
    return kDirections[static_cast<int>(axis)][metres > 0.0 ? 1 : 0];
}

std::string positionText(Axis axis, double metres)
{
    const double tenths = std::round(metres * 1000.0);
    if (tenths == 0.0) {
        return "0.0 cm";
    }
    char text[48];
    std::snprintf(text, sizeof(text), "%.1f cm ", std::fabs(tenths) / 10.0);
    return std::string(text) + directionText(axis, tenths);
}

std::string turnText(Angle angle, double degrees)
{
    static constexpr const char* kDirections[3][2] = {{"right", "left"}, {"down", "up"}, {"right", "left"}};
    const double tenths = std::round(degrees * 10.0);
    if (tenths == 0.0) {
        return "0.0 deg";
    }
    char text[48];
    std::snprintf(text, sizeof(text), "%.1f deg ", std::fabs(tenths) / 10.0);
    return std::string(text) + kDirections[static_cast<int>(angle)][tenths > 0.0 ? 1 : 0];
}

std::string shortened(const std::string& text, const std::function<bool(const std::string&)>& fits)
{
    if (text.empty() || fits(text)) {
        return text;
    }
    std::string cut = text;
    do {
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) {
            cut.pop_back();  // the rest of a character of more than one byte
        }
        if (!cut.empty()) {
            cut.pop_back();
        }
    } while (!cut.empty() && !fits(cut + "..."));
    while (!cut.empty() && cut.back() == ' ') {
        cut.pop_back();
    }
    return cut + "...";
}

MenuSession::MenuSession(const recenter::Hotkey& menuHotkey, const MenuSteps& steps, std::vector<std::string> games,
                         MenuActions& actions)
    : menuHotkey_(menuHotkey), games_(std::move(games)), actions_(actions), model_(steps)
{
}

void MenuSession::frontChanged(std::string_view process, std::uint32_t pid)
{
    front_ = process;
    if (gameInFront()) {
        gamePid_ = pid;
    }
    followLayer();
}

void MenuSession::layerState(const std::optional<LayerState>& state, const std::string& recenterKey)
{
    layer_ = state;
    recenterKey_ = recenterKey;
    followLayer();
}

bool MenuSession::menuOffHere() const
{
    return menuOff(layer_) && layer_->processId == gamePid_;
}

void MenuSession::followLayer()
{
    if (!layer_ || !layer_->running) {
        return;
    }
    if (menuOffHere() || layer_->centre != Centre::Needed) {
        if (openedByItself_ && (menuOffHere() || maskingOff(layer_))) {
            openedFor_ = 0;  // the person never closed it, so it may open again
        }
        if (openedByItself_ || menuOffHere()) {
            close();
        }
        return;
    }
    const bool inFront = gameInFront() && gamePid_ == layer_->processId;
    if (!inFront || openedFor_ == layer_->processId) {
        return;
    }
    openedFor_ = layer_->processId;
    if (!model_.isOpen()) {  // an open menu shows it already
        model_.open(MenuLine::Recenter);
        restartShift();
        openedByItself_ = true;
        message_ = {};
    }
}

void MenuSession::gameEnded()
{
    gamePid_ = 0;
    close();
}

bool MenuSession::gameInFront() const
{
    return keysToRegister(front_, games_, false).menuKey;
}

KeysToRegister MenuSession::wantedKeys() const
{
    if (gameInFront() && menuOffHere()) {
        return {};  // the menu can't be shown there: every key stays with the game
    }
    return keysToRegister(front_, games_, model_.isOpen());
}

MenuSession::Chosen MenuSession::chosen(const RigMaskList& list) const
{
    Chosen now;
    now.all = allMasks_;
    if (now.all) {
        return now;
    }
    for (const RigMask& mask : list.masks) {
        if (mask.key == chosenKey_) {
            now.mask = &mask;
            return now;
        }
    }
    now.mask = list.masks.empty() ? nullptr : &list.masks.front();
    now.lost = !chosenKey_.empty();
    return now;
}

void MenuSession::choose(const RigMask* mask)
{
    allMasks_ = false;
    chosenKey_ = mask != nullptr ? mask->key : std::string();
    chosenName_ = mask != nullptr ? mask->name : std::string();
}

void MenuSession::chooseNext(int step)
{
    const RigMasks list = actions_.rigMasks();
    if (!list) {
        message_ = {kNoRig, true};
        return;
    }
    message_ = {};
    const Chosen now = chosen(*list);
    const std::size_t all = list->masks.size();  // the place after the last mask
    const std::size_t from = now.mask != nullptr ? static_cast<std::size_t>(now.mask - list->masks.data()) : all;
    const std::size_t to = (from + (step > 0 ? 1 : all)) % (all + 1);
    if (to == all) {
        allMasks_ = true;
    } else {
        choose(&list->masks[to]);
    }
}

void MenuSession::move(Axis axis, double metres)
{
    if (!lostName_.empty()) {
        return;  // view says why
    }
    const RigMasks list = actions_.rigMasks();
    if (!list) {
        message_ = {kNoRig, true};
        return;
    }
    const Chosen now = chosen(*list);
    if (now.all) {
        message_ = actions_.moveAllMasks(axis, metres);
        const RigMasks after = actions_.rigMasks();
        // A move that can't be written yet has still moved them.
        const std::size_t k = static_cast<std::size_t>(axis);
        const bool moved = after && after->readCount == list->readCount && !after->masks.empty() && !list->masks.empty() &&
                           after->masks.front().positionM[k] != list->masks.front().positionM[k];
        if (after && (moved || !message_.failed)) {
            if (after->readCount != shiftRead_) {
                restartShift();
            }
            shift_[k] += metres;
        }
    } else if (now.mask == nullptr) {
        message_ = {"No mask is fitted now.", true};
    } else {
        message_ = actions_.moveMask(now.mask->key, nameForMessage(*list, *now.mask), axis, metres);
        if (!message_.failed && !now.mask->hidden.empty()) {
            message_.text += " You can't see it now. " + now.mask->hidden;
        }
    }
}

void MenuSession::turn(Angle angle, double degrees)
{
    if (!lostName_.empty()) {
        return;  // view says why
    }
    const RigMasks list = actions_.rigMasks();
    if (!list) {
        message_ = {kNoRig, true};
        return;
    }
    const Chosen now = chosen(*list);
    if (now.all) {
        message_ = {"Masks turn one at a time: choose one under Mask to move.", true};
    } else if (now.mask == nullptr) {
        message_ = {"No mask is fitted now.", true};
    } else {
        message_ = actions_.turnMask(now.mask->key, nameForMessage(*list, *now.mask), angle, degrees);
        if (!message_.failed && !now.mask->hidden.empty()) {
            message_.text += " You can't see it now. " + now.mask->hidden;
        }
    }
}

std::optional<KeysFor> MenuSession::keysFor(MenuLine line, const RigMasks& list) const
{
    if (line == MenuLine::DesktopKeys) {
        return KeysFor{KeysFor::What::Desktop, {}, "The desktop"};
    }
    const Chosen now = list ? chosen(*list) : Chosen{};
    if (now.all) {
        return KeysFor{KeysFor::What::AllMasks, {}, kAllMasks};
    }
    if (now.mask == nullptr) {
        return std::nullopt;
    }
    return KeysFor{KeysFor::What::Mask, now.mask->id, nameForMessage(*list, *now.mask)};
}

void MenuSession::changeKeys(MenuLine line, bool add, bool wasAsking)
{
    if (wasAsking) {
        message_ = {"No key was added.", false};
        return;
    }
    if (!lostName_.empty()) {
        return;  // view says why
    }
    const std::optional<KeysFor> what = keysFor(line, actions_.rigMasks());
    if (!what) {
        message_ = {"No mask is fitted now.", true};
        return;
    }
    message_ = add ? actions_.askForKey(*what) : actions_.removeKeys(*what);
}

void MenuSession::restartShift()
{
    const RigMasks list = actions_.rigMasks();
    shift_ = {};
    shiftRead_ = list ? list->readCount : 0;
}

std::string MenuSession::lostText(const RigMaskList& list) const
{
    const RigMask* const mask = chosen(list).mask;
    return shortForMessage(lostName_.empty() ? chosenName_ : lostName_) + " isn't fitted now or not in rig.json. " +
           (mask != nullptr ? "Press Enter to go on with " + nameForMessage(list, *mask) + "." : std::string("No other mask is fitted."));
}

void MenuSession::press(MenuKey key)
{
    const KeysToRegister keys = wantedKeys();
    if (key == MenuKey::ToggleMenu ? !keys.menuKey : !keys.navigationKeys) {
        return;
    }
    if (key == heldKey_) {
        return;
    }
    if (key == MenuKey::ToggleMenu) {
        openedByItself_ = false;
        for (const KeyBinding& binding : keyBindings({false, true}, menuHotkey_)) {
            if (binding.hotkey.virtualKey == menuHotkey_.virtualKey) {
                heldKey_ = binding.key;
            }
        }
    }
    const bool wasAsking = actions_.askingForKey();
    if (wasAsking) {
        actions_.stopAskingForKey();  // any key of the menu
        message_ = {};
    }
    const bool maskKeys = model_.selected() == MenuLine::MaskKeys && (key == MenuKey::Left || key == MenuKey::Enter);
    if (maskKeys && !lostName_.empty()) {
        if (key == MenuKey::Enter) {  // go on with the mask that view names
            lostName_.clear();
            message_ = {};
        }
        return;
    }
    const bool moves = maskKeys || (kind(model_.selected()) == LineKind::Step && (key == MenuKey::Left || key == MenuKey::Right));
    if (!moves && !lostName_.empty()) {
        lostName_.clear();
        message_ = {};
    }
    if (const RigMasks list = actions_.rigMasks()) {
        const Chosen now = chosen(*list);
        if (now.lost) {
            lostName_ = moves ? chosenName_ : std::string();
            message_ = {};
        }
        if (!now.all) {
            choose(now.mask);
        }
    }
    const MenuLine before = model_.selected();
    const MenuAction action = model_.press(key, actions_.switches());
    if (std::holds_alternative<OpenMenu>(action)) {
        restartShift();
    }
    if (std::holds_alternative<OpenMenu>(action) || model_.selected() != before) {
        message_ = {};
    }
    if (const auto* mask = std::get_if<SetMask>(&action)) {
        message_ = actions_.setMask(mask->group, mask->on);
    } else if (const auto* outlines = std::get_if<SetOutlines>(&action)) {
        message_ = actions_.setOutlines(outlines->on);
    } else if (std::holds_alternative<RecenterRig>(action)) {
        message_ = actions_.recenter();
    } else if (const auto* choice = std::get_if<ChooseMask>(&action)) {
        chooseNext(choice->step);
    } else if (const auto* masks = std::get_if<MoveMasks>(&action)) {
        move(masks->axis, masks->meters);
    } else if (const auto* turned = std::get_if<TurnMask>(&action)) {
        turn(turned->angle, turned->degrees);
    } else if (const auto* bound = std::get_if<ChangeKeys>(&action)) {
        changeKeys(bound->line, bound->add, wasAsking);
    } else if (const auto* other = std::get_if<ChangeOther>(&action)) {
        message_ = actions_.changeOther(other->line, other->step);
    }
}

void MenuSession::close()
{
    model_.close();
    openedByItself_ = false;
    if (actions_.askingForKey()) {
        actions_.stopAskingForKey();
    }
}

void MenuSession::say(MenuMessage message)
{
    message_ = std::move(message);
}

MenuView MenuSession::view() const
{
    const RigMasks list = actions_.rigMasks();
    const Chosen now = list ? chosen(*list) : Chosen{};
    const auto rows = model_.rows(actions_.switches());
    MenuView view;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        MenuView::Row& row = view.rows[i];
        row.label = label(rows[i].line);
        row.kind = kind(rows[i].line);
        row.on = rows[i].on;
        row.selected = rows[i].selected;
        const std::optional<ChoiceText> other = row.kind == LineKind::Other ? actions_.otherText(rows[i].line) : std::nullopt;
        const bool aboutMasks = row.kind == LineKind::Choice || row.kind == LineKind::Step;
        const bool known = row.kind == LineKind::Switch ? row.on.has_value() : !aboutMasks || list.has_value();
        if (row.kind == LineKind::Other) {
            row.value = other ? other->value : "None";
        } else if (row.kind == LineKind::Keys) {
            const std::optional<KeysFor> what = keysFor(rows[i].line, list);
            row.value = what ? actions_.keysText(*what) : std::string();
            row.value = row.selected && actions_.askingForKey() ? "Press it now" : row.value.empty() ? "None" : row.value;
        } else if (!known) {
            row.value = "Unknown";
        } else if (row.kind == LineKind::Switch) {
            row.value = *row.on ? "On" : "Off";
        } else if (aboutMasks && !now.all && now.mask == nullptr) {
            row.value = "None";
        } else if (row.kind == LineKind::Choice) {
            row.value = now.all ? kAllMasks : now.mask->name;
            if (!now.all) {
                row.valueOwner = ownerText(*list, *now.mask);
                row.valueEnd = now.mask->hidden.empty() ? "" : " (off)";
            }
        } else if (rows[i].line == MenuLine::TurnYaw || rows[i].line == MenuLine::TurnPitch || rows[i].line == MenuLine::TurnRoll) {
            const Angle angle = rows[i].line == MenuLine::TurnYaw ? Angle::Yaw : rows[i].line == MenuLine::TurnPitch ? Angle::Pitch : Angle::Roll;
            row.value = now.all ? "One mask at a time" : turnText(angle, now.mask->rotationDeg[static_cast<std::size_t>(angle)]);
        } else if (row.kind == LineKind::Step) {
            const Axis axis = rows[i].line == MenuLine::PositionX ? Axis::X : rows[i].line == MenuLine::PositionY ? Axis::Y : Axis::Z;
            const std::size_t k = static_cast<std::size_t>(axis);
            if (!now.all) {
                row.value = positionText(axis, now.mask->positionM[k]);
            } else {
                const double shift = list->readCount == shiftRead_ ? shift_[k] : 0.0;
                row.value = std::round(shift * 1000.0) == 0.0 ? "not moved" : "moved " + positionText(axis, shift);
            }
        }
        if (!row.selected) {
            continue;
        }
        if ((row.kind == LineKind::Step || rows[i].line == MenuLine::MaskKeys) && list && (now.lost || !lostName_.empty())) {
            view.message = {lostText(*list), true};
        } else if (!message_.text.empty()) {
            view.message = message_;
        } else if (centreNeeded(layer_) || maskingOff(layer_)) {
            view.message = {centreText(layer_, recenterKey_), centreNeeded(layer_)};
        } else if (row.kind == LineKind::Keys) {
            view.message = {rows[i].line == MenuLine::DesktopKeys ? "Shows and hides your Windows desktop. Enter: add a key or button. Left: remove."
                                                                 : "Switches this mask on and off. Enter: add a key or button. Left: remove.",
                            false};
        } else if (row.kind == LineKind::Other) {
            view.message = {other ? other->hint : std::string(), false};
        } else {
            view.message = {hint(rows[i].line, known), !known};
            if (aboutMasks && now.mask != nullptr && !now.mask->hidden.empty()) {
                view.message.text += " You can't see " + nameForMessage(*list, *now.mask) + " now. " + now.mask->hidden;
            }
        }
    }
    const std::string menuKey = recenter::toString(menuHotkey_);
    view.keys = wantedKeys().navigationKeys ? "Up, Down: choose    Left, Right: change    Enter: press    " + menuKey + ": close"
                                            : "Click the game's window to use the keys";
    return view;
}

}  // namespace srxr::frontend::menu
