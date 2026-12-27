// UT-39, the headset menu while the launcher runs (src/frontend/HeadsetMenu/MenuSession.h;
// SR-14, SR-19): the keys it wants, what a press does, the texts, and opening by itself when
// the rig's centre is needed. Written from that header, LayerState.h, the README there and
// docs/plan/m5-locked-to-the-rig-and-menu.md, not from the .cpp file. The actions are fakes.
//
// Not covered: registering keys with Windows, the real window in front (IT-18).

#include <gtest/gtest.h>

#include "MenuSession.h"

#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace mask = srxr::frontend::maskswitch;
namespace recenter = srxr::frontend::recenter;
using namespace srxr::frontend::menu;

namespace
{
constexpr double kStep = 0.025;
constexpr const char* kGame = "iRacingSim64DX11.exe";
constexpr const char* kOtherGame = "Second.exe";
constexpr std::uint32_t kPid = 1234;
const std::string kRecenterKey = "Ctrl+Alt+Home";

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

recenter::Hotkey hotkey(const std::string& text)
{
    recenter::Hotkey key;
    std::string error;
    EXPECT_TRUE(recenter::parseHotkey(text, recenter::PlainKeys::Allowed, key, error)) << error;
    return key;
}

struct FakeActions : MenuActions {
    KnownSwitches known = mask::MaskSwitches{true, true, true};
    MaskPosition position = std::array<double, 3>{0.0, -0.35, -0.47};
    MenuMessage answer;
    std::vector<std::string> done;

    KnownSwitches switches() const override { return known; }
    MaskPosition maskPosition() const override { return position; }
    MenuMessage setMask(mask::MaskGroup group, bool on) override
    {
        done.push_back(std::string(mask::fileKey(group)) + (on ? " on" : " off"));
        return answer;
    }
    MenuMessage recenter() override
    {
        done.push_back("recenter");
        return answer;
    }
    MenuMessage moveMasks(Axis axis, double metres) override
    {
        done.push_back(std::string(axis == Axis::X ? "X" : axis == Axis::Y ? "Y" : "Z") + (metres == kStep ? " +step" : metres == -kStep ? " -step" : " ?"));
        return answer;
    }
};

LayerState layerState(Centre centre, const std::string& reason = "", std::uint32_t pid = kPid)
{
    LayerState s;
    s.running = true;
    s.centre = centre;
    s.reason = reason;
    s.processId = pid;
    return s;
}

class MenuSessionTest : public ::testing::Test
{
protected:
    FakeActions actions;
    MenuSession session{hotkey("I"), kStep, {kGame, kOtherGame}, actions};

    void gameInFront(std::uint32_t pid = kPid) { session.frontChanged(kGame, pid); }
    void openMenu()
    {
        session.press(MenuKey::ToggleMenu);
        ASSERT_TRUE(session.isOpen());
    }
    std::string selected() const
    {
        std::string label = "(none)";
        int count = 0;
        for (const MenuView::Row& row : session.view().rows) {
            if (row.selected) {
                label = row.label;
                ++count;
            }
        }
        EXPECT_LE(count, 1);
        return label;
    }
    MenuView::Row row(const std::string& label) const
    {
        for (const MenuView::Row& r : session.view().rows) {
            if (r.label == label) return r;
        }
        ADD_FAILURE() << "no line " << label;
        return {};
    }
    void goTo(const std::string& label)
    {
        for (int i = 0; i < 8 && selected() != label; ++i) session.press(MenuKey::Down);
        ASSERT_EQ(label, selected());
    }
    void expectKeys(bool menuKey, bool navigation)
    {
        EXPECT_EQ(menuKey, session.wantedKeys().menuKey);
        EXPECT_EQ(navigation, session.wantedKeys().navigationKeys);
    }
};
}  // namespace

// ---- The keys -----------------------------------------------------------------------------

TEST(MenuKeyBindings, UT39_TheMenuKeyComesFirstAndOnlyLeftAndRightRepeat)
{
    const recenter::Hotkey menuKey = hotkey("Ctrl+F9");
    EXPECT_TRUE(keyBindings({false, false}, menuKey).empty());

    std::vector<KeyBinding> keys = keyBindings({true, false}, menuKey);
    ASSERT_EQ(1u, keys.size());
    EXPECT_EQ(MenuKey::ToggleMenu, keys[0].key);
    EXPECT_EQ("Ctrl+F9", recenter::toString(keys[0].hotkey));
    EXPECT_EQ("Ctrl+F9", keys[0].name);
    EXPECT_FALSE(keys[0].repeats);

    keys = keyBindings({true, true}, menuKey);
    ASSERT_EQ(kMenuKeyCount, keys.size());
    EXPECT_EQ(MenuKey::ToggleMenu, keys[0].key);
    std::map<MenuKey, KeyBinding> byKey;
    for (const KeyBinding& k : keys) {
        byKey.emplace(k.key, k);
        EXPECT_EQ(k.key == MenuKey::Left || k.key == MenuKey::Right, k.repeats) << k.name;
        EXPECT_FALSE(k.name.empty());
    }
    ASSERT_EQ(kMenuKeyCount, byKey.size()) << "every key once";
    EXPECT_EQ("Up", recenter::toString(byKey.at(MenuKey::Up).hotkey));
    EXPECT_EQ("Down", recenter::toString(byKey.at(MenuKey::Down).hotkey));
    EXPECT_EQ("Left", recenter::toString(byKey.at(MenuKey::Left).hotkey));
    EXPECT_EQ("Right", recenter::toString(byKey.at(MenuKey::Right).hotkey));
    EXPECT_EQ("Enter", byKey.at(MenuKey::Enter).name);
}

TEST_F(MenuSessionTest, UT39_KeysAreWantedOnlyWithAGameInFrontAndTheArrowsOnlyWhileOpen)
{
    expectKeys(false, false);
    session.frontChanged("notepad.exe", 7);
    expectKeys(false, false);
    session.press(MenuKey::ToggleMenu);  // a press that was still on its way
    EXPECT_FALSE(session.isOpen());
    session.frontChanged("C:\\Games\\IRACINGSIM64DX11.EXE", kPid);
    expectKeys(true, false);
    for (const MenuKey key : {MenuKey::Up, MenuKey::Down, MenuKey::Left, MenuKey::Right, MenuKey::Enter}) session.press(key);
    EXPECT_FALSE(session.isOpen());
    EXPECT_TRUE(actions.done.empty());
    openMenu();
    expectKeys(true, true);
    session.press(MenuKey::ToggleMenu);
    EXPECT_FALSE(session.isOpen());
    expectKeys(true, false);
}

TEST_F(MenuSessionTest, UT39_LosingFocusKeepsTheMenuOpenWithoutItsKeysAndSaysSo)
{
    gameInFront();
    openMenu();
    goTo("Recenter");
    const MenuView before = session.view();
    session.frontChanged("", 0);
    EXPECT_TRUE(session.isOpen());
    expectKeys(false, false);
    session.press(MenuKey::Enter);
    session.press(MenuKey::Down);
    session.press(MenuKey::ToggleMenu);
    EXPECT_TRUE(session.isOpen());
    EXPECT_TRUE(actions.done.empty());
    EXPECT_EQ("Recenter", selected());
    EXPECT_NE(before.keys, session.view().keys) << "the keys don't work now: the menu says so";
    gameInFront();
    expectKeys(true, true);
    EXPECT_TRUE(before == session.view());
}

TEST_F(MenuSessionTest, UT39_TheMenuClosesWhenItsGameEnds)
{
    EXPECT_EQ(0u, session.gamePid());
    session.frontChanged("notepad.exe", 7);
    EXPECT_EQ(0u, session.gamePid());
    gameInFront();
    EXPECT_EQ(kPid, session.gamePid());
    openMenu();
    session.frontChanged("notepad.exe", 7);
    EXPECT_EQ(kPid, session.gamePid()) << "the game that was in front last";
    session.gameEnded();
    EXPECT_FALSE(session.isOpen());
    EXPECT_EQ(0u, session.gamePid());
    session.frontChanged(kOtherGame, 99);
    EXPECT_EQ(99u, session.gamePid());
    EXPECT_FALSE(session.isOpen());
}

// ---- What a press does ----------------------------------------------------------------------

TEST_F(MenuSessionTest, UT39_EachPressCarriesOutItsLinesAction)
{
    struct Case {
        const char* line;
        std::vector<std::string> left, right, enter;
    };
    const Case cases[] = {
        {"Cabin mask", {"cabin off"}, {}, {"cabin off"}},
        {"Wheel mask", {"wheel off"}, {}, {"wheel off"}},
        {"Button box mask", {"button_box off"}, {}, {"button_box off"}},
        {"Recenter", {}, {}, {"recenter"}},
        {"Masks left / right", {"X -step"}, {"X +step"}, {}},
        {"Masks down / up", {"Y -step"}, {"Y +step"}, {}},
        {"Masks forward / back", {"Z -step"}, {"Z +step"}, {}},
    };
    gameInFront();
    openMenu();
    for (const Case& c : cases) {
        SCOPED_TRACE(c.line);
        ASSERT_NO_FATAL_FAILURE(goTo(c.line));
        for (const auto& press : {std::pair{MenuKey::Left, c.left}, std::pair{MenuKey::Right, c.right}, std::pair{MenuKey::Enter, c.enter}}) {
            actions.done.clear();
            session.press(press.first);
            EXPECT_EQ(press.second, actions.done);
        }
    }
    actions.done.clear();
    ASSERT_NO_FATAL_FAILURE(goTo("Close"));
    session.press(MenuKey::Enter);
    EXPECT_FALSE(session.isOpen());
    EXPECT_TRUE(actions.done.empty());
}

TEST_F(MenuSessionTest, UT39_AResultStaysUntilAnotherLineActionOrOpening)
{
    gameInFront();
    openMenu();
    goTo("Recenter");
    const MenuView hint = session.view();
    EXPECT_FALSE(hint.message.text.empty()) << "a hint about the line";
    actions.answer = {"Recenter sent at 12:00:00", false};
    session.press(MenuKey::Enter);
    EXPECT_TRUE(actions.answer == session.view().message);
    actions.answer = {"The file can't be written", true};
    session.press(MenuKey::Enter);
    EXPECT_TRUE(actions.answer == session.view().message);
    session.press(MenuKey::Down);
    EXPECT_FALSE(contains(session.view().message.text, "The file can't be written"));
    session.press(MenuKey::Up);
    EXPECT_TRUE(hint == session.view());

    session.say({"The masks weren't saved", true});
    EXPECT_TRUE((MenuMessage{"The masks weren't saved", true}) == session.view().message);
    session.press(MenuKey::ToggleMenu);
    session.press(MenuKey::ToggleMenu);
    EXPECT_FALSE(contains(session.view().message.text, "The masks weren't saved"));
}

TEST_F(MenuSessionTest, UT39_RowsShowWhatTheFilesHold)
{
    gameInFront();
    openMenu();
    actions.known = mask::MaskSwitches{true, false, true};
    EXPECT_EQ("On", row("Cabin mask").value);
    EXPECT_EQ(std::optional<bool>(true), row("Cabin mask").on);
    EXPECT_EQ("Off", row("Wheel mask").value);
    EXPECT_EQ(std::optional<bool>(false), row("Wheel mask").on);
    EXPECT_EQ("", row("Recenter").value);
    EXPECT_EQ("", row("Close").value);
    EXPECT_EQ("0.0 cm", row("Masks left / right").value);
    EXPECT_EQ("35.0 cm down", row("Masks down / up").value);
    EXPECT_EQ("47.0 cm forward", row("Masks forward / back").value);
    EXPECT_EQ(LineKind::Step, row("Masks down / up").kind);

    const MenuView before = session.view();
    EXPECT_TRUE(before == session.view());
    actions.position = std::array<double, 3>{0.01, -0.35, -0.47};
    EXPECT_TRUE(before != session.view());
}

TEST_F(MenuSessionTest, UT39_WhatIsNotKnownSaysUnknownAndItsMaskKeysDoNothing)
{
    actions.known = std::nullopt;
    actions.position = std::nullopt;
    gameInFront();
    openMenu();
    for (const char* line : {"Cabin mask", "Wheel mask", "Button box mask"}) {
        SCOPED_TRACE(line);
        ASSERT_NO_FATAL_FAILURE(goTo(line));
        EXPECT_EQ("Unknown", row(line).value);
        EXPECT_FALSE(row(line).on.has_value());
        for (const MenuKey key : {MenuKey::Left, MenuKey::Right, MenuKey::Enter}) session.press(key);
    }
    EXPECT_TRUE(actions.done.empty());
    for (const char* line : {"Masks left / right", "Masks down / up", "Masks forward / back"}) EXPECT_EQ("Unknown", row(line).value);
}

TEST(MenuPositionText, UT39_NamesTheDirectionInsteadOfASign)
{
    struct Case {
        Axis axis;
        double metres;
        const char* text;
    };
    const Case cases[] = {
        {Axis::X, 0.35, "35.0 cm right"},     {Axis::X, -0.35, "35.0 cm left"},   {Axis::Y, 0.012, "1.2 cm up"},
        {Axis::Y, -0.35, "35.0 cm down"},     {Axis::Z, 0.47, "47.0 cm back"},    {Axis::Z, -0.47, "47.0 cm forward"},
        {Axis::X, 0.0, "0.0 cm"},             {Axis::X, -0.0, "0.0 cm"},          {Axis::Y, 0.0004, "0.0 cm"},
        {Axis::Y, -0.0004, "0.0 cm"},         {Axis::Z, -1e-17, "0.0 cm"},        {Axis::Z, 0.0006, "0.1 cm back"},
        {Axis::Z, -0.0006, "0.1 cm forward"}, {Axis::X, -10.0, "1000.0 cm left"},
    };
    for (const Case& c : cases) EXPECT_EQ(c.text, positionText(c.axis, c.metres)) << c.metres;
}

// ---- When the centre is needed ----------------------------------------------------------------

TEST_F(MenuSessionTest, UT39_ANeededCentreOpensTheMenuOnRecenterAndItClosesWhenTheCentreIsThere)
{
    gameInFront();
    session.layerState(layerState(Centre::Needed, "The saved rig centre can't be read."), kRecenterKey);
    ASSERT_TRUE(session.isOpen());
    EXPECT_EQ("Recenter", selected());
    const MenuMessage message = session.view().message;
    EXPECT_TRUE(contains(message.text, "Sit in your driving position and press Ctrl+Alt+Home")) << message.text;
    EXPECT_TRUE(contains(message.text, "The saved rig centre can't be read."));
    EXPECT_TRUE(message.failed);
    session.layerState(layerState(Centre::Needed, "The saved rig centre can't be read."), kRecenterKey);
    EXPECT_TRUE(session.isOpen());
    session.press(MenuKey::Enter);
    EXPECT_EQ((std::vector<std::string>{"recenter"}), actions.done);
    session.layerState(layerState(Centre::Set), kRecenterKey);
    EXPECT_FALSE(session.isOpen());
}

TEST_F(MenuSessionTest, UT39_ItAlsoClosesWhenTheCentreIsRestoredOrMaskingIsOff)
{
    for (const Centre centre : {Centre::Restored, Centre::Off}) {
        MenuSession s{hotkey("I"), kStep, {kGame}, actions};
        s.frontChanged(kGame, kPid);
        s.layerState(layerState(Centre::Needed), kRecenterKey);
        ASSERT_TRUE(s.isOpen());
        s.layerState(layerState(centre), kRecenterKey);
        EXPECT_FALSE(s.isOpen());
    }
}

TEST_F(MenuSessionTest, UT39_ItOpensByItselfOnlyWhileThatGameIsInFront)
{
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    session.frontChanged("notepad.exe", 7);
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    session.frontChanged(kOtherGame, 99);
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen()) << "another game, which needs nothing";
    gameInFront();
    EXPECT_TRUE(session.isOpen());
}

TEST_F(MenuSessionTest, UT39_ItOpensByItselfOncePerGameProcess)
{
    gameInFront();
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    ASSERT_TRUE(session.isOpen());
    session.press(MenuKey::ToggleMenu);
    for (int i = 0; i < 3; ++i) session.layerState(layerState(Centre::Needed, "again"), kRecenterKey);
    session.frontChanged("notepad.exe", 7);
    gameInFront();
    session.layerState(layerState(Centre::Set), kRecenterKey);
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen()) << "the person closed it";

    session.gameEnded();
    session.layerState(std::nullopt, kRecenterKey);
    gameInFront(4321);
    session.layerState(layerState(Centre::Needed, "", 4321), kRecenterKey);
    EXPECT_TRUE(session.isOpen()) << "the next game start";
}

TEST_F(MenuSessionTest, UT39_AMenuOpenedWithTheKeyStaysOpen)
{
    gameInFront();
    // Opened before the centre was needed.
    openMenu();
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    session.layerState(layerState(Centre::Set), kRecenterKey);
    EXPECT_TRUE(session.isOpen());
    session.press(MenuKey::ToggleMenu);

    for (const Centre end : {Centre::Set, Centre::Restored, Centre::Off}) {
        // Opened by itself, closed with the key, opened with the key.
        MenuSession s{hotkey("I"), kStep, {kGame}, actions};
        s.frontChanged(kGame, kPid);
        s.layerState(layerState(Centre::Needed), kRecenterKey);
        ASSERT_TRUE(s.isOpen());
        s.press(MenuKey::ToggleMenu);
        s.press(MenuKey::ToggleMenu);
        ASSERT_TRUE(s.isOpen());
        s.layerState(layerState(end), kRecenterKey);
        EXPECT_TRUE(s.isOpen());
    }
}

TEST_F(MenuSessionTest, UT39_NoStateAnEndedSessionOrAnyOtherCentreOpensNothing)
{
    gameInFront();
    session.layerState(std::nullopt, kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    LayerState ended = layerState(Centre::Needed);
    ended.running = false;
    session.layerState(ended, kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    for (const Centre centre : {Centre::Set, Centre::Restored, Centre::Default, Centre::Off}) {
        session.layerState(layerState(centre), kRecenterKey);
        EXPECT_FALSE(session.isOpen());
    }
}

TEST_F(MenuSessionTest, UT39_MaskingOffSaysWhyAndNeverAsksForARecenter)
{
    gameInFront();
    session.layerState(layerState(Centre::Off, "Masking is off in this game: UT-39."), kRecenterKey);
    openMenu();
    for (int i = 0; i < 8; ++i) {
        const MenuMessage message = session.view().message;
        EXPECT_TRUE(contains(message.text, "No masks in this game. Masking is off in this game: UT-39.")) << message.text;
        EXPECT_FALSE(contains(message.text, kRecenterKey));
        EXPECT_FALSE(contains(message.text, "Sit in"));
        session.press(MenuKey::Down);
    }
    goTo("Recenter");
    actions.answer = {"Recenter sent", false};
    session.press(MenuKey::Enter);
    EXPECT_EQ("Recenter sent", session.view().message.text) << "the result of a press shows first";
    session.press(MenuKey::Down);
    EXPECT_TRUE(contains(session.view().message.text, "No masks in this game."));
}
