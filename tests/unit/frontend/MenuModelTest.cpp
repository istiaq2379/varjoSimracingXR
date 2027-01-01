// UT-39, the behaviour half: the headset menu's lines, its selection and what each key does
// (src/frontend/HeadsetMenu/MenuModel.h; SR-19). Written from that header, its README and
// docs/plan/m5-locked-to-the-rig-and-menu.md (part B), not from the .cpp file. The settings
// and when the keys are taken from the game are in MenuHotkeyTest.cpp.

#include <gtest/gtest.h>

#include "MenuModel.h"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace mask = srxr::frontend::maskswitch;
using namespace srxr::frontend::menu;

namespace
{
constexpr double kStep = 0.025;  // not the default, so a fixed step would show
constexpr double kTurn = 0.75;
const KnownSwitches kUnknown;
const std::vector<MenuKey> kOtherKeys = {MenuKey::Up, MenuKey::Down, MenuKey::Left, MenuKey::Right, MenuKey::Enter};
const std::vector<MenuKey> kChangeKeys = {MenuKey::Left, MenuKey::Right, MenuKey::Enter};

const char* name(MenuKey key)
{
    switch (key) {
    case MenuKey::ToggleMenu: return "ToggleMenu";
    case MenuKey::Up: return "Up";
    case MenuKey::Down: return "Down";
    case MenuKey::Left: return "Left";
    case MenuKey::Right: return "Right";
    case MenuKey::Enter: return "Enter";
    }
    return "?";
}

// An action as text, e.g. "cabin off" or "X -step".
std::string actionText(const MenuAction& action)
{
    if (std::holds_alternative<NoAction>(action)) return "nothing";
    if (std::holds_alternative<OpenMenu>(action)) return "open";
    if (std::holds_alternative<CloseMenu>(action)) return "close";
    if (std::holds_alternative<RecenterRig>(action)) return "recenter";
    if (const SetMask* set = std::get_if<SetMask>(&action)) return std::string(mask::fileKey(set->group)) + (set->on ? " on" : " off");
    if (const SetOutlines* set = std::get_if<SetOutlines>(&action)) return set->on ? "outline on" : "outline off";
    if (const MoveMasks* move = std::get_if<MoveMasks>(&action)) {
        const char* axis = move->axis == Axis::X ? "X" : move->axis == Axis::Y ? "Y" : "Z";
        const std::string meters = move->meters == kStep ? "+step" : move->meters == -kStep ? "-step" : std::to_string(move->meters);
        return std::string(axis) + " " + meters;
    }
    if (const TurnMask* turn = std::get_if<TurnMask>(&action)) {
        const char* angle = turn->angle == Angle::Yaw ? "yaw" : turn->angle == Angle::Pitch ? "pitch" : "roll";
        return std::string(angle) + (turn->degrees == kTurn ? " +turn" : turn->degrees == -kTurn ? " -turn" : " ?");
    }
    if (const ChangeKeys* keys = std::get_if<ChangeKeys>(&action)) {
        return std::string(keys->add ? "ask for a key of " : "remove the keys of ") + (keys->line == MenuLine::MaskKeys ? "the mask" : "the desktop");
    }
    if (const ChooseMask* choose = std::get_if<ChooseMask>(&action)) return "choose " + std::to_string(choose->step);
    if (const ChangeOther* other = std::get_if<ChangeOther>(&action)) {
        return "other " + std::to_string(static_cast<int>(other->line)) + " " + std::to_string(other->step);
    }
    return "?";
}

// Not known, and every state of the three masks and the outlines.
std::vector<KnownSwitches> allSwitches()
{
    std::vector<KnownSwitches> all = {kUnknown};
    for (int bits = 0; bits < 16; ++bits) {
        mask::MaskSwitches s;
        s.cabin = (bits & 1) != 0;
        s.wheel = (bits & 2) != 0;
        s.buttonBox = (bits & 4) != 0;
        s.outline = (bits & 8) != 0;
        all.push_back(s);
    }
    return all;
}

std::string switchesText(const KnownSwitches& s)
{
    if (!s) return "masks not known";
    return std::string("masks ") + (s->cabin ? "1" : "0") + (s->wheel ? "1" : "0") + (s->buttonBox ? "1" : "0") + (s->outline ? " outlines" : "");
}

// A menu just opened, with the selection moved to this line.
MenuModel openAt(std::size_t line)
{
    MenuModel menu({kStep, kTurn});
    EXPECT_EQ("open", actionText(menu.press(MenuKey::ToggleMenu, kUnknown)));
    for (std::size_t i = 0; i < line; ++i) EXPECT_EQ("nothing", actionText(menu.press(MenuKey::Down, kUnknown)));
    EXPECT_EQ(kMenuLines[line], menu.selected());
    return menu;
}

// The lines from top to bottom and what the keys do on them, from the plan and the README.
struct LineCase {
    MenuLine line;
    const char* label;
    LineKind kind;
    std::optional<mask::MaskGroup> group;  // a mask line's mask; a switch's keys are in expected()
    const char* left;
    const char* right;
    const char* enter;
};
const std::vector<LineCase> kLines = {
    {MenuLine::CabinMask, "Cabin mask", LineKind::Switch, mask::MaskGroup::Cabin, "", "", ""},
    {MenuLine::WheelMask, "Wheel mask", LineKind::Switch, mask::MaskGroup::Wheel, "", "", ""},
    {MenuLine::ButtonBoxMask, "Button box mask", LineKind::Switch, mask::MaskGroup::ButtonBox, "", "", ""},
    {MenuLine::Outlines, "Show outlines", LineKind::Switch, std::nullopt, "", "", ""},
    {MenuLine::Recenter, "Recenter", LineKind::Button, std::nullopt, "nothing", "nothing", "recenter"},
    {MenuLine::MaskToMove, "Mask to move", LineKind::Choice, std::nullopt, "choose -1", "choose 1", "choose 1"},
    {MenuLine::PositionX, "Left / right", LineKind::Step, std::nullopt, "X -step", "X +step", "nothing"},
    {MenuLine::PositionY, "Down / up", LineKind::Step, std::nullopt, "Y -step", "Y +step", "nothing"},
    {MenuLine::PositionZ, "Forward / back", LineKind::Step, std::nullopt, "Z -step", "Z +step", "nothing"},
    {MenuLine::TurnYaw, "Turn (yaw)", LineKind::Step, std::nullopt, "yaw +turn", "yaw -turn", "nothing"},
    {MenuLine::TurnPitch, "Tilt (pitch)", LineKind::Step, std::nullopt, "pitch -turn", "pitch +turn", "nothing"},
    {MenuLine::TurnRoll, "Lean (roll)", LineKind::Step, std::nullopt, "roll +turn", "roll -turn", "nothing"},
    {MenuLine::MaskKeys, "Key for this mask", LineKind::Keys, std::nullopt, "remove the keys of the mask", "nothing", "ask for a key of the mask"},
    {MenuLine::DesktopKeys, "Key for the desktop", LineKind::Keys, std::nullopt, "remove the keys of the desktop", "nothing", "ask for a key of the desktop"},
    {MenuLine::FittedWheel, "Wheel fitted", LineKind::Other, std::nullopt, "other 14 -1", "other 14 1", "other 14 1"},
    {MenuLine::FittedButtonBox, "Button box fitted", LineKind::Other, std::nullopt, "other 15 -1", "other 15 1", "other 15 1"},
    {MenuLine::SettingsOf, "Settings of", LineKind::Other, std::nullopt, "other 16 -1", "other 16 1", "other 16 1"},
    {MenuLine::SettingsPart, "Part", LineKind::Other, std::nullopt, "other 17 -1", "other 17 1", "other 17 1"},
    {MenuLine::Setting, "Setting", LineKind::Other, std::nullopt, "other 18 -1", "other 18 1", "other 18 1"},
    {MenuLine::SettingValue, "Value", LineKind::Other, std::nullopt, "other 19 -1", "other 19 1", "other 19 1"},
    {MenuLine::Close, "Close", LineKind::Button, std::nullopt, "nothing", "nothing", "close"},
};

std::string expected(const LineCase& line, MenuKey key, const KnownSwitches& switches)
{
    if (line.kind != LineKind::Switch) return key == MenuKey::Left ? line.left : key == MenuKey::Right ? line.right : line.enter;
    if (!switches) return "nothing";
    const std::string group = line.group ? mask::fileKey(*line.group) : "outline";
    const bool on = line.group ? mask::isOn(*switches, *line.group) : switches->outline;
    if (key == MenuKey::Left) return on ? group + " off" : "nothing";
    if (key == MenuKey::Right) return on ? "nothing" : group + " on";
    return group + (on ? " off" : " on");
}
}  // namespace

TEST(MenuModel, UT39_TheLinesTheirLabelsAndKinds)
{
    ASSERT_EQ(kLines.size(), kMenuLines.size());
    for (std::size_t i = 0; i < kLines.size(); ++i) {
        EXPECT_EQ(kLines[i].line, kMenuLines[i]) << kLines[i].label;
        EXPECT_STREQ(kLines[i].label, label(kMenuLines[i]));
        EXPECT_EQ(kLines[i].kind, kind(kMenuLines[i])) << kLines[i].label;
    }
}

TEST(MenuModel, UT39_EveryKeyOnEveryLineWithEveryMaskState)
{
    for (std::size_t i = 0; i < kLines.size(); ++i) {
        for (const KnownSwitches& switches : allSwitches()) {
            for (const MenuKey key : kChangeKeys) {
                SCOPED_TRACE(std::string(kLines[i].label) + ", " + name(key) + ", " + switchesText(switches));
                MenuModel menu = openAt(i);
                const std::string action = actionText(menu.press(key, switches));
                EXPECT_EQ(expected(kLines[i], key, switches), action);
                EXPECT_EQ(action != "close", menu.isOpen());
                if (menu.isOpen()) {
                    EXPECT_EQ(kMenuLines[i], menu.selected()) << "the selection stays";
                }
            }
        }
    }
}

TEST(MenuModel, UT39_AClosedMenuOnlyAnswersItsToggleKey)
{
    MenuModel fresh({kStep, kTurn});
    MenuModel closedByKey = openAt(4);
    EXPECT_EQ("close", actionText(closedByKey.press(MenuKey::ToggleMenu, kUnknown)));
    MenuModel closedByLine = openAt(kMenuLines.size() - 1);
    EXPECT_EQ("close", actionText(closedByLine.press(MenuKey::Enter, kUnknown)));

    for (MenuModel* menu : {&fresh, &closedByKey, &closedByLine}) {
        EXPECT_FALSE(menu->isOpen());
        for (const KnownSwitches& switches : allSwitches()) {
            for (const MenuKey key : kOtherKeys) {
                EXPECT_EQ("nothing", actionText(menu->press(key, switches))) << name(key) << ", " << switchesText(switches);
                EXPECT_FALSE(menu->isOpen());
            }
        }
        EXPECT_EQ("open", actionText(menu->press(MenuKey::ToggleMenu, kUnknown)));
        EXPECT_TRUE(menu->isOpen());
        EXPECT_EQ(MenuLine::CabinMask, menu->selected()) << "presses while closed moved nothing";
    }
}

TEST(MenuModel, UT39_TheToggleKeyClosesFromEveryLineAndReopensOnTheFirst)
{
    for (std::size_t i = 0; i < kMenuLines.size(); ++i) {
        SCOPED_TRACE(kLines[i].label);
        MenuModel menu = openAt(i);
        EXPECT_EQ("close", actionText(menu.press(MenuKey::ToggleMenu, mask::MaskSwitches{})));
        EXPECT_FALSE(menu.isOpen());
        EXPECT_EQ("open", actionText(menu.press(MenuKey::ToggleMenu, mask::MaskSwitches{})));
        EXPECT_TRUE(menu.isOpen());
        EXPECT_EQ(MenuLine::CabinMask, menu.selected());
    }
}

TEST(MenuModel, UT39_TheSelectionWrapsAtBothEnds)
{
    MenuModel menu = openAt(0);
    for (int round = 0; round < 2; ++round) {
        for (std::size_t i = 0; i < kMenuLines.size(); ++i) {
            EXPECT_EQ(kMenuLines[i], menu.selected());
            EXPECT_EQ("nothing", actionText(menu.press(MenuKey::Down, mask::MaskSwitches{})));
        }
    }
    EXPECT_EQ(MenuLine::CabinMask, menu.selected());
    for (std::size_t i = kMenuLines.size(); i-- > 0;) {
        EXPECT_EQ("nothing", actionText(menu.press(MenuKey::Up, mask::MaskSwitches{})));
        EXPECT_EQ(kMenuLines[i], menu.selected());
    }
    EXPECT_TRUE(menu.isOpen());
}

TEST(MenuModel, UT39_RowsShowTheSelectionAndOnlyKnownSwitchStates)
{
    for (std::size_t selected = 0; selected < kLines.size(); ++selected) {
        const MenuModel menu = openAt(selected);
        for (const KnownSwitches& switches : allSwitches()) {
            SCOPED_TRACE(std::string(kLines[selected].label) + " selected, " + switchesText(switches));
            const auto rows = menu.rows(switches);
            for (std::size_t i = 0; i < rows.size(); ++i) {
                EXPECT_EQ(kMenuLines[i], rows[i].line);
                EXPECT_EQ(i == selected, rows[i].selected) << kLines[i].label;
                std::optional<bool> on;
                if (switches && kLines[i].group) on = mask::isOn(*switches, *kLines[i].group);
                if (switches && kLines[i].line == MenuLine::Outlines) on = switches->outline;
                EXPECT_EQ(on, rows[i].on) << kLines[i].label;
            }
        }
    }
}

TEST(MenuModel, UT39_EachPressIsOneActionAndLeavesNothingForTheNext)
{
    // The caller carries each action out, as the launcher will.
    mask::MaskSwitches switches;  // all on
    MenuModel menu({kStep, kTurn});
    const std::vector<std::pair<MenuKey, std::string>> presses = {
        {MenuKey::ToggleMenu, "open"},
        {MenuKey::Enter, "cabin off"},
        {MenuKey::Enter, "cabin on"},
        {MenuKey::Left, "cabin off"},
        {MenuKey::Left, "nothing"},
        {MenuKey::Down, "nothing"},
        {MenuKey::Left, "wheel off"},
        {MenuKey::Down, "nothing"},
        {MenuKey::Down, "nothing"},
        {MenuKey::Left, "nothing"},
        {MenuKey::Right, "outline on"},
        {MenuKey::Right, "nothing"},
        {MenuKey::Down, "nothing"},
        {MenuKey::Enter, "recenter"},
        {MenuKey::Down, "nothing"},
        {MenuKey::Right, "choose 1"},
        {MenuKey::Left, "choose -1"},
        {MenuKey::Down, "nothing"},
        {MenuKey::Right, "X +step"},
        {MenuKey::Right, "X +step"},
        {MenuKey::Left, "X -step"},
        {MenuKey::Up, "nothing"},
        {MenuKey::Enter, "choose 1"},
        {MenuKey::Up, "nothing"},
        {MenuKey::Enter, "recenter"},
        {MenuKey::ToggleMenu, "close"},
        {MenuKey::Enter, "nothing"},
    };
    for (std::size_t i = 0; i < presses.size(); ++i) {
        const MenuAction action = menu.press(presses[i].first, switches);
        EXPECT_EQ(presses[i].second, actionText(action)) << "press " << i << ", " << name(presses[i].first);
        if (const SetMask* set = std::get_if<SetMask>(&action)) mask::setOn(switches, set->group, set->on);
        if (const SetOutlines* set = std::get_if<SetOutlines>(&action)) switches.outline = set->on;
    }
    EXPECT_FALSE(switches.cabin);
    EXPECT_FALSE(switches.wheel);
    EXPECT_TRUE(switches.buttonBox);
    EXPECT_TRUE(switches.outline);
}

TEST(MenuModel, UT39_TheMaskStateComesFromTheCallerEachTime)
{
    // The file didn't change, or something else changed it: the menu keeps no state of its own.
    MenuModel menu = openAt(0);
    mask::MaskSwitches on, off;
    off.cabin = false;
    EXPECT_EQ("cabin off", actionText(menu.press(MenuKey::Enter, on)));
    EXPECT_EQ("cabin off", actionText(menu.press(MenuKey::Enter, on)));
    EXPECT_EQ("cabin on", actionText(menu.press(MenuKey::Enter, off)));
    EXPECT_EQ("nothing", actionText(menu.press(MenuKey::Enter, kUnknown)));
    EXPECT_EQ("cabin off", actionText(menu.press(MenuKey::Enter, on)));
}
