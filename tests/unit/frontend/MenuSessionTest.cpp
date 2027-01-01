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
#include <functional>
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
constexpr double kTurn = 0.5;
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

RigMask rigMask(const std::string& key, const std::string& name, const std::string& ownerKind, const std::string& ownerName,
    std::array<double, 3> positionM = {0.0, -0.35, -0.47})
{
    RigMask m;
    m.key = key;
    m.name = name;
    m.id = key;
    m.ownerKind = ownerKind;
    m.ownerName = ownerName;
    m.positionM = positionM;
    return m;
}

struct FakeActions : MenuActions {
    KnownSwitches known = mask::MaskSwitches{true, true, true};
    RigMasks rig = RigMaskList{{rigMask("cab", "Cabin", "rig", "Rig A"), rigMask("rim", "Wheel rim", "wheel", "Wheel 1", {0.1, 0.2, 0.3}),
                                   rigMask("box", "Buttons", "button box", "Box 1", {-0.1, -0.2, -0.3})},
        1};
    MenuMessage answer;
    std::vector<std::string> done;
    std::vector<std::string> names;    // the names given with moveMask
    std::function<void()> duringMove;  // what else happens in the launcher meanwhile

    KnownSwitches switches() const override { return known; }
    RigMasks rigMasks() const override { return rig; }
    MenuMessage setMask(mask::MaskGroup group, bool on) override
    {
        done.push_back(std::string(mask::fileKey(group)) + (on ? " on" : " off"));
        return answer;
    }
    MenuMessage setOutlines(bool on) override
    {
        done.push_back(on ? "outline on" : "outline off");
        return answer;
    }
    MenuMessage recenter() override
    {
        done.push_back("recenter");
        return answer;
    }
    MenuMessage moveMask(const std::string& key, const std::string& name, Axis axis, double metres) override
    {
        names.push_back(name);
        return moved(key, axis, metres);
    }
    MenuMessage moveAllMasks(Axis axis, double metres) override { return moved("ALL", axis, metres); }
    MenuMessage turnMask(const std::string& key, const std::string& name, Angle angle, double degrees) override
    {
        names.push_back(name);
        done.push_back("turn " + key + " " + turnText(angle, degrees));
        return answer;
    }
    std::map<std::string, std::string> keys;  // by what they are for
    bool asking = false;
    static std::string about(const KeysFor& what) { return what.what == KeysFor::What::Mask ? what.maskId : what.what == KeysFor::What::AllMasks ? "ALL" : "DESKTOP"; }
    std::string keysText(const KeysFor& what) const override { return keys.count(about(what)) != 0 ? keys.at(about(what)) : std::string(); }
    bool askingForKey() const override { return asking; }
    MenuMessage askForKey(const KeysFor& what) override
    {
        asking = true;
        done.push_back("ask " + about(what));
        return {"Press it.", false};
    }
    void stopAskingForKey() override
    {
        asking = false;
        done.push_back("stop asking");
    }
    MenuMessage removeKeys(const KeysFor& what) override
    {
        done.push_back("remove " + about(what));
        return answer;
    }
    std::optional<ChoiceText> other;  // every Other line shows this
    std::optional<ChoiceText> otherText(MenuLine) override { return other; }
    MenuMessage changeOther(MenuLine line, int step) override
    {
        done.push_back(std::string(label(line)) + (step > 0 ? " +" : " -"));
        return answer;
    }

private:
    MenuMessage moved(const std::string& what, Axis axis, double metres)
    {
        done.push_back(what + (axis == Axis::X ? " X" : axis == Axis::Y ? " Y" : " Z") + (metres == kStep ? " +step" : metres == -kStep ? " -step" : " ?"));
        if (duringMove) duringMove();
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

// The same, from a game that can't show the menu.
LayerState noMenu(Centre centre, std::uint32_t pid = kPid)
{
    LayerState s = layerState(centre, "", pid);
    s.menuOn = false;
    s.menuReason = "The headset menu can't start in this game: UT-39.";
    return s;
}

class MenuSessionTest : public ::testing::Test
{
protected:
    FakeActions actions;
    MenuSession session{hotkey("I"), {kStep, kTurn}, {kGame, kOtherGame}, actions};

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
    // The mask chosen, as the menu shows it.
    std::string choice() const
    {
        const MenuView::Row r = row("Mask to move");
        return r.value + r.valueOwner + r.valueEnd;
    }
    void choose(const std::string& shown)
    {
        ASSERT_NO_FATAL_FAILURE(goTo("Mask to move"));
        for (int i = 0; i < 9 && choice() != shown; ++i) session.press(MenuKey::Right);
        ASSERT_EQ(shown, choice());
    }
    void goTo(const std::string& label)
    {
        for (int i = 0; i < static_cast<int>(kMenuLines.size()) && selected() != label; ++i) session.press(MenuKey::Down);
        ASSERT_EQ(label, selected());
    }
    // A session with this menu key and the game in front, and the index of its selected line.
    MenuSession withKey(const std::string& key)
    {
        MenuSession s{hotkey(key), {kStep, kTurn}, {kGame}, actions};
        s.frontChanged(kGame, kPid);
        return s;
    }
    static std::size_t selectedIn(const MenuSession& s)
    {
        const MenuView view = s.view();
        for (std::size_t i = 0; i < view.rows.size(); ++i) {
            if (view.rows[i].selected) return i;
        }
        return 99;
    }
    static constexpr std::size_t kFirstLine = 0;
    static constexpr std::uint32_t kVkDown = 0x28;  // WinUser.h VK_DOWN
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

// ---- A menu key that contains one of the menu's own keys ----------------------------------------

TEST_F(MenuSessionTest, UT39_TheDownOfShiftDownMovesNothingUntilItIsLetGo)
{
    MenuSession s = withKey("Shift+Down");
    EXPECT_EQ(0u, s.waitsForRelease()) << "nothing pressed yet";
    s.press(MenuKey::ToggleMenu);
    ASSERT_TRUE(s.isOpen());
    EXPECT_EQ(kFirstLine, selectedIn(s));
    EXPECT_TRUE(contains(s.view().keys, "Shift+Down: close")) << s.view().keys;
    EXPECT_EQ(kVkDown, s.waitsForRelease());

    // Shift is let go first: Windows sends Down by itself.
    for (int i = 0; i < 5; ++i) s.press(MenuKey::Down);
    EXPECT_EQ(kFirstLine, selectedIn(s));
    EXPECT_EQ(kVkDown, s.waitsForRelease()) << "still held";
    s.press(MenuKey::Up);
    EXPECT_EQ(kMenuLines.size() - 1, selectedIn(s)) << "the other keys work meanwhile";
    s.press(MenuKey::Down);
    EXPECT_EQ(kMenuLines.size() - 1, selectedIn(s)) << "Up is not Down let go";

    s.menuKeyReleased();
    EXPECT_EQ(0u, s.waitsForRelease());
    for (std::size_t i = 0; i < kMenuLines.size(); ++i) {
        s.press(MenuKey::Down);
        EXPECT_EQ(i, selectedIn(s));
    }
    EXPECT_EQ(0u, s.waitsForRelease()) << "Down by itself is not waited for";
    EXPECT_TRUE(actions.done.empty());
}

TEST_F(MenuSessionTest, UT39_ShiftDownClosesTheOpenMenuWithoutMovingAndDownStaysHeldOverAReopening)
{
    MenuSession s = withKey("Shift+Down");
    s.press(MenuKey::ToggleMenu);
    s.menuKeyReleased();
    s.press(MenuKey::Down);
    s.press(MenuKey::Down);
    ASSERT_EQ(kFirstLine + 2, selectedIn(s));
    s.press(MenuKey::ToggleMenu);
    EXPECT_FALSE(s.isOpen());
    EXPECT_EQ(kVkDown, s.waitsForRelease());
    s.press(MenuKey::Down);
    EXPECT_FALSE(s.isOpen());

    // Shift again with Down still held.
    s.press(MenuKey::ToggleMenu);
    ASSERT_TRUE(s.isOpen());
    EXPECT_EQ(kFirstLine, selectedIn(s));
    s.press(MenuKey::Down);
    EXPECT_EQ(kFirstLine, selectedIn(s));
    s.menuKeyReleased();
    s.press(MenuKey::Down);
    EXPECT_EQ(kFirstLine + 1, selectedIn(s));

    // Each press waits anew.
    s.press(MenuKey::ToggleMenu);
    s.press(MenuKey::ToggleMenu);
    EXPECT_EQ(kVkDown, s.waitsForRelease());
    s.press(MenuKey::Down);
    EXPECT_EQ(kFirstLine, selectedIn(s));
    EXPECT_TRUE(actions.done.empty());
}

TEST_F(MenuSessionTest, UT39_AMenuKeyWithoutAMenusOwnKeyWaitsForNothing)
{
    for (const char* key : {"I", "Shift+End"}) {
        SCOPED_TRACE(key);
        MenuSession s = withKey(key);
        s.press(MenuKey::ToggleMenu);
        ASSERT_TRUE(s.isOpen());
        EXPECT_EQ(0u, s.waitsForRelease());
        EXPECT_TRUE(contains(s.view().keys, std::string(key) + ": close")) << s.view().keys;
        s.press(MenuKey::Down);
        EXPECT_EQ(kFirstLine + 1, selectedIn(s));
        s.press(MenuKey::ToggleMenu);
        EXPECT_FALSE(s.isOpen());
        EXPECT_EQ(0u, s.waitsForRelease());
    }
}

TEST_F(MenuSessionTest, UT39_CtrlUpHoldsUpOnly)
{
    constexpr std::uint32_t kVkUp = 0x26;  // WinUser.h VK_UP
    MenuSession s = withKey("Ctrl+Up");
    s.press(MenuKey::ToggleMenu);
    ASSERT_TRUE(s.isOpen());
    EXPECT_EQ(kVkUp, s.waitsForRelease());
    s.press(MenuKey::Up);
    EXPECT_EQ(kFirstLine, selectedIn(s));
    s.press(MenuKey::Down);
    EXPECT_EQ(kFirstLine + 1, selectedIn(s));
    s.press(MenuKey::Up);
    EXPECT_EQ(kFirstLine + 1, selectedIn(s));
    s.press(MenuKey::Left);  // the wheel mask's line: off
    EXPECT_EQ((std::vector<std::string>{"wheel off"}), actions.done);
    s.menuKeyReleased();
    s.press(MenuKey::Up);
    EXPECT_EQ(kFirstLine, selectedIn(s));
}

TEST_F(MenuSessionTest, UT39_AMenuKeyPressThatIsNotTakenHoldsNothing)
{
    MenuSession s{hotkey("Shift+Down"), {kStep, kTurn}, {kGame}, actions};
    s.press(MenuKey::ToggleMenu);  // no game in front
    EXPECT_FALSE(s.isOpen());
    EXPECT_EQ(0u, s.waitsForRelease());
    s.frontChanged(kGame, kPid);
    s.layerState(noMenu(Centre::Set), kRecenterKey);  // this game can't show the menu
    s.press(MenuKey::ToggleMenu);
    EXPECT_FALSE(s.isOpen());
    EXPECT_EQ(0u, s.waitsForRelease());

    // Opened by itself: nobody holds the key.
    s.layerState(layerState(Centre::Needed), kRecenterKey);
    ASSERT_TRUE(s.isOpen());
    EXPECT_EQ(0u, s.waitsForRelease());
    const std::size_t recenterLine = selectedIn(s);
    s.press(MenuKey::Down);
    EXPECT_EQ(recenterLine + 1, selectedIn(s));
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
        {"Left / right", {"cab X -step"}, {"cab X +step"}, {}},
        {"Down / up", {"cab Y -step"}, {"cab Y +step"}, {}},
        {"Forward / back", {"cab Z -step"}, {"cab Z +step"}, {}},
        {"Turn (yaw)", {"turn cab 0.5 deg left"}, {"turn cab 0.5 deg right"}, {}},
        {"Tilt (pitch)", {"turn cab 0.5 deg down"}, {"turn cab 0.5 deg up"}, {}},
        {"Lean (roll)", {"turn cab 0.5 deg left"}, {"turn cab 0.5 deg right"}, {}},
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

TEST_F(MenuSessionTest, UT39_TurnsShowInWordsAndOneMaskAtATime)
{
    gameInFront();
    openMenu();
    actions.rig->masks[0].rotationDeg = {12.5, -3.25, 0.04};
    EXPECT_EQ("12.5 deg left", row("Turn (yaw)").value);
    EXPECT_EQ("3.3 deg down", row("Tilt (pitch)").value);
    EXPECT_EQ("0.0 deg", row("Lean (roll)").value);
    goTo("Mask to move");
    session.press(MenuKey::Left);  // before the first: All masks
    ASSERT_EQ("All masks", row("Mask to move").value);
    goTo("Turn (yaw)");
    actions.done.clear();
    session.press(MenuKey::Left);
    EXPECT_TRUE(actions.done.empty());
    EXPECT_TRUE(session.view().message.failed);
}

TEST_F(MenuSessionTest, UT39_AKeyForTheMaskForAllMasksAndForTheDesktop)
{
    gameInFront();
    openMenu();
    actions.keys = {{"cab", "button 7 of Wheel"}, {"DESKTOP", "Ctrl+F5"}};
    EXPECT_EQ("button 7 of Wheel", row("Key for this mask").value);
    EXPECT_EQ("Ctrl+F5", row("Key for the desktop").value);
    goTo("Mask to move");
    session.press(MenuKey::Right);
    EXPECT_EQ("None", row("Key for this mask").value);

    goTo("Key for this mask");
    actions.done.clear();
    session.press(MenuKey::Enter);
    EXPECT_EQ((std::vector<std::string>{"ask rim"}), actions.done);
    EXPECT_EQ("Press it now", row("Key for this mask").value);
    session.press(MenuKey::Enter);  // cancel, and not asked again
    EXPECT_EQ((std::vector<std::string>{"ask rim", "stop asking"}), actions.done);
    session.press(MenuKey::Left);
    EXPECT_EQ("remove rim", actions.done.back());
    session.press(MenuKey::Enter);
    session.press(MenuKey::Down);  // another key of the menu also stops it
    EXPECT_EQ("stop asking", actions.done.back());
    session.press(MenuKey::Enter);
    EXPECT_EQ("ask DESKTOP", actions.done.back());
    session.press(MenuKey::ToggleMenu);
    EXPECT_EQ("stop asking", actions.done.back()) << "the menu closed";

    openMenu();
    goTo("Mask to move");
    session.press(MenuKey::Left);
    session.press(MenuKey::Left);
    ASSERT_EQ("All masks", row("Mask to move").value);
    goTo("Key for this mask");
    session.press(MenuKey::Enter);
    EXPECT_EQ("ask ALL", actions.done.back());
}

TEST_F(MenuSessionTest, UT39_KeysAreNeverSetForAMaskThatTookTheOthersPlace)
{
    gameInFront();
    openMenu();
    goTo("Mask to move");
    session.press(MenuKey::Right);
    goTo("Key for this mask");
    actions.rig->masks.erase(actions.rig->masks.begin() + 1);  // another wheel was fitted
    actions.done.clear();
    session.press(MenuKey::Left);
    session.press(MenuKey::Left);
    EXPECT_TRUE(actions.done.empty());
    EXPECT_TRUE(session.view().message.failed);
    session.press(MenuKey::Enter);  // go on with the first mask
    EXPECT_TRUE(actions.done.empty());
    EXPECT_FALSE(session.view().message.failed);
    session.press(MenuKey::Left);
    EXPECT_EQ((std::vector<std::string>{"remove cab"}), actions.done);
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
    EXPECT_EQ("0.0 cm", row("Left / right").value);
    EXPECT_EQ("35.0 cm down", row("Down / up").value);
    EXPECT_EQ("47.0 cm forward", row("Forward / back").value);
    EXPECT_EQ(LineKind::Step, row("Down / up").kind);

    const MenuView before = session.view();
    EXPECT_TRUE(before == session.view());
    actions.rig->masks[0].positionM[0] = 0.01;
    EXPECT_TRUE(before != session.view());
}

TEST_F(MenuSessionTest, UT39_WhatIsNotKnownSaysUnknownAndItsMaskKeysDoNothing)
{
    actions.known = std::nullopt;
    actions.rig = std::nullopt;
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
    for (const char* line : {"Mask to move", "Left / right", "Down / up", "Forward / back"}) EXPECT_EQ("Unknown", row(line).value);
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
        MenuSession s{hotkey("I"), {kStep, kTurn}, {kGame}, actions};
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
        MenuSession s{hotkey("I"), {kStep, kTurn}, {kGame}, actions};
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

TEST_F(MenuSessionTest, UT39_ShowOutlinesIsASwitchLikeTheMasks)
{
    gameInFront();
    openMenu();
    goTo("Show outlines");
    EXPECT_TRUE(contains(session.view().message.text, "line around each mask")) << session.view().message.text;
    actions.answer = {"Outlines switched on.", false};
    session.press(MenuKey::Right);
    ASSERT_EQ(std::vector<std::string>{"outline on"}, actions.done);
    EXPECT_EQ("Outlines switched on.", session.view().message.text);
    actions.known->outline = true;
    for (const MenuView::Row& row : session.view().rows) {
        if (row.selected) EXPECT_EQ("On", row.value);
    }
    actions.known = std::nullopt;
    session.press(MenuKey::Left);
    EXPECT_EQ(1u, actions.done.size()) << "nothing while the file can't be read";
}

TEST_F(MenuSessionTest, UT39_MaskingOffSaysWhyAndNeverAsksForARecenter)
{
    gameInFront();
    session.layerState(layerState(Centre::Off, "Masking is off in this game: UT-39."), kRecenterKey);
    openMenu();
    for (int i = 0; i < static_cast<int>(kMenuLines.size()); ++i) {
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

TEST_F(MenuSessionTest, UT39_NeededAgainAfterMaskingWasOffOpensItAgainUnlessThePersonClosedIt)
{
    gameInFront();
    for (int i = 0; i < 3; ++i) {
        session.layerState(layerState(Centre::Needed), kRecenterKey);
        ASSERT_TRUE(session.isOpen()) << i;
        EXPECT_EQ("Recenter", selected());
        session.layerState(layerState(Centre::Off, "UT-39."), kRecenterKey);
        ASSERT_FALSE(session.isOpen()) << i;
    }
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    ASSERT_TRUE(session.isOpen());
    session.press(MenuKey::ToggleMenu);
    ASSERT_FALSE(session.isOpen());
    session.layerState(layerState(Centre::Off), kRecenterKey);
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen()) << "the person closed it";
}

TEST_F(MenuSessionTest, UT39_AGameThatCantShowTheMenuClosesItAndTakesNoKeysForIt)
{
    gameInFront();
    openMenu();  // with the key, which keeps it open through anything else
    session.layerState(noMenu(Centre::Set), kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    expectKeys(false, false);  // the menu key too stays with the game
    for (int i = 0; i < 3; ++i) {
        session.press(MenuKey::ToggleMenu);
        EXPECT_FALSE(session.isOpen());
        expectKeys(false, false);
        for (const MenuKey key : {MenuKey::Up, MenuKey::Down, MenuKey::Left, MenuKey::Right, MenuKey::Enter}) session.press(key);
        session.layerState(noMenu(Centre::Set), kRecenterKey);
    }
    EXPECT_TRUE(actions.done.empty());

    // The game's next session can.
    session.layerState(layerState(Centre::Set), kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    expectKeys(true, false);
    openMenu();
    expectKeys(true, true);
}

TEST_F(MenuSessionTest, UT39_OnlyTheProcessThatCantShowTheMenuGoesWithoutAndOnlyWhileItsSessionRuns)
{
    gameInFront();
    openMenu();
    session.layerState(noMenu(Centre::Set, 99), kRecenterKey);
    EXPECT_TRUE(session.isOpen()) << "another process";
    session.press(MenuKey::ToggleMenu);
    openMenu();
    session.frontChanged(kOtherGame, 99);
    EXPECT_FALSE(session.isOpen()) << "now that process is in front";
    session.press(MenuKey::ToggleMenu);
    EXPECT_FALSE(session.isOpen());
    gameInFront();
    openMenu();
    session.press(MenuKey::ToggleMenu);

    LayerState ended = noMenu(Centre::Set);
    ended.running = false;
    session.layerState(ended, kRecenterKey);
    openMenu();
    session.press(MenuKey::ToggleMenu);
    session.layerState(noMenu(Centre::Set), kRecenterKey);
    session.press(MenuKey::ToggleMenu);
    ASSERT_FALSE(session.isOpen());
    session.layerState(std::nullopt, kRecenterKey);
    openMenu();
}

TEST_F(MenuSessionTest, UT39_NeededInAGameWithoutTheMenuOpensNothingUntilItIsBack)
{
    gameInFront();
    for (int i = 0; i < 3; ++i) session.layerState(noMenu(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen());
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    ASSERT_TRUE(session.isOpen());
    EXPECT_EQ("Recenter", selected());
    session.layerState(noMenu(Centre::Needed), kRecenterKey);  // it goes off while open
    EXPECT_FALSE(session.isOpen());
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_TRUE(session.isOpen()) << "the person never closed it";
    session.press(MenuKey::ToggleMenu);
    session.layerState(noMenu(Centre::Needed), kRecenterKey);
    session.layerState(layerState(Centre::Needed), kRecenterKey);
    EXPECT_FALSE(session.isOpen()) << "now the person did";
}

// ---- One mask at a time -------------------------------------------------------------------------

TEST_F(MenuSessionTest, UT39_TheFirstMaskIsChosenAndAllMasksComesLastAndWraps)
{
    gameInFront();
    openMenu();
    EXPECT_EQ("Cabin", choice());
    EXPECT_EQ(LineKind::Choice, row("Mask to move").kind);
    goTo("Mask to move");
    for (const MenuKey next : {MenuKey::Right, MenuKey::Enter}) {
        for (const char* shown : {"Wheel rim", "Buttons", "All masks", "Cabin"}) {
            session.press(next);
            EXPECT_EQ(shown, choice());
        }
    }
    for (const char* shown : {"All masks", "Buttons", "Wheel rim", "Cabin"}) {
        session.press(MenuKey::Left);
        EXPECT_EQ(shown, choice());
    }
    EXPECT_TRUE(actions.done.empty()) << "choosing changes no file";
}

TEST_F(MenuSessionTest, UT39_ThePositionLinesShowAndMoveOnlyTheChosenMask)
{
    struct Case {
        const char* shown;
        const char* key;
        const char* values[3];
    };
    const Case cases[] = {{"Cabin", "cab", {"0.0 cm", "35.0 cm down", "47.0 cm forward"}},
        {"Wheel rim", "rim", {"10.0 cm right", "20.0 cm up", "30.0 cm back"}},
        {"Buttons", "box", {"10.0 cm left", "20.0 cm down", "30.0 cm forward"}}, {"All masks", "ALL", {nullptr, nullptr, nullptr}}};
    const char* lines[] = {"Left / right", "Down / up", "Forward / back"};
    const char* axes[] = {" X", " Y", " Z"};
    gameInFront();
    openMenu();
    for (const Case& c : cases) {
        SCOPED_TRACE(c.shown);
        ASSERT_NO_FATAL_FAILURE(choose(c.shown));
        for (int axis = 0; axis < 3; ++axis) {
            if (c.values[axis] != nullptr) {
                EXPECT_EQ(c.values[axis], row(lines[axis]).value);
            }
            ASSERT_NO_FATAL_FAILURE(goTo(lines[axis]));
            actions.done.clear();
            actions.names.clear();
            session.press(MenuKey::Right);
            session.press(MenuKey::Left);
            session.press(MenuKey::Enter);
            const std::string what = std::string(c.key) + axes[axis];
            EXPECT_EQ((std::vector<std::string>{what + " +step", what + " -step"}), actions.done);
            for (const std::string& name : actions.names) EXPECT_EQ(c.shown, name);
        }
    }
}

TEST_F(MenuSessionTest, UT39_TheChoiceIsKeptByItsMaskNotItsPlace)
{
    gameInFront();
    openMenu();
    choose("Wheel rim");
    std::swap(actions.rig->masks[0], actions.rig->masks[1]);
    ++actions.rig->readCount;
    EXPECT_EQ("Wheel rim", choice());
    actions.rig->masks[0].name = "Rim, renamed";
    EXPECT_EQ("Rim, renamed", choice());
    session.press(MenuKey::ToggleMenu);
    session.press(MenuKey::ToggleMenu);
    EXPECT_EQ("Rim, renamed", choice());
    session.gameEnded();
    session.frontChanged(kOtherGame, 99);
    openMenu();
    EXPECT_EQ("Rim, renamed", choice());
    goTo("Left / right");
    session.press(MenuKey::Right);
    ASSERT_FALSE(actions.done.empty());
    EXPECT_EQ("rim X +step", actions.done.back());

    choose("All masks");
    session.press(MenuKey::ToggleMenu);
    actions.rig->masks.erase(actions.rig->masks.begin());
    session.press(MenuKey::ToggleMenu);
    EXPECT_EQ("All masks", choice());
}

TEST_F(MenuSessionTest, UT39_WhileRigJsonCantBeUsedNothingMovesAndTheChoiceIsKept)
{
    gameInFront();
    openMenu();
    choose("Wheel rim");
    const RigMasks before = actions.rig;
    actions.rig = std::nullopt;
    for (const char* line : {"Mask to move", "Left / right", "Down / up", "Forward / back"}) {
        SCOPED_TRACE(line);
        ASSERT_NO_FATAL_FAILURE(goTo(line));
        session.press(MenuKey::Right);
        session.press(MenuKey::Left);
        EXPECT_FALSE(session.view().message.text.empty());
        EXPECT_TRUE(session.view().message.failed);
    }
    EXPECT_TRUE(actions.done.empty());
    actions.rig = before;
    EXPECT_EQ("Wheel rim", choice());
    session.press(MenuKey::Left);
    EXPECT_EQ((std::vector<std::string>{"rim Z -step"}), actions.done);
}

TEST_F(MenuSessionTest, UT39_WithoutMasksNothingMovesUntilThereIsOne)
{
    const RigMasks full = actions.rig;
    actions.rig->masks.clear();
    gameInFront();
    openMenu();
    EXPECT_NE("All masks", choice()) << "all together only when that is chosen";
    EXPECT_FALSE(choice().empty());
    for (const char* line : {"Left / right", "Down / up", "Forward / back"}) {
        ASSERT_NO_FATAL_FAILURE(goTo(line));
        session.press(MenuKey::Left);
        session.press(MenuKey::Right);
        EXPECT_FALSE(session.view().message.text.empty());
    }
    EXPECT_TRUE(actions.done.empty());
    actions.rig = full;
    EXPECT_EQ("Cabin", choice());
}

TEST_F(MenuSessionTest, UT39_AKeyHeldWhileItsMaskGoesAwayMovesNoOtherMask)
{
    for (const bool foundByTheMove : {false, true}) {
        SCOPED_TRACE(foundByTheMove ? "the move itself reads the file again" : "between two repeats");
        FakeActions a;
        MenuSession s{hotkey("I"), {kStep, kTurn}, {kGame}, a};
        s.frontChanged(kGame, kPid);
        s.press(MenuKey::ToggleMenu);
        for (int i = 0; i < 5; ++i) s.press(MenuKey::Down);
        s.press(MenuKey::Right);  // Wheel rim
        s.press(MenuKey::Down);
        s.press(MenuKey::Down);
        s.press(MenuKey::Right);
        ASSERT_EQ((std::vector<std::string>{"rim Y +step"}), a.done);
        const auto takeOff = [&a] {
            a.rig->masks.erase(a.rig->masks.begin() + 1);
            ++a.rig->readCount;
        };
        std::size_t asked = 1;
        if (foundByTheMove) {
            a.duringMove = takeOff;
            a.answer = {"Wheel rim not moved", true};
            s.press(MenuKey::Right);
            a.duringMove = nullptr;
            a.answer = {};
            asked = 2;
        } else {
            takeOff();
        }
        for (int i = 0; i < 20; ++i) s.press(MenuKey::Right);
        EXPECT_EQ(asked, a.done.size()) << "only for the mask that was chosen";
        for (const std::string& d : a.done) EXPECT_EQ("rim Y +step", d);
        const MenuMessage message = s.view().message;
        EXPECT_TRUE(message.failed);
        EXPECT_TRUE(contains(message.text, "Wheel rim")) << message.text;
        s.press(MenuKey::Enter);  // another key
        EXPECT_EQ(asked, a.done.size());
        s.press(MenuKey::Right);
        EXPECT_EQ("cab Y +step", a.done.back());
    }
}

TEST_F(MenuSessionTest, UT39_ChoosingALineEndsTheWaitToo)
{
    gameInFront();
    openMenu();
    choose("Buttons");
    goTo("Left / right");
    actions.rig->masks.pop_back();
    session.press(MenuKey::Right);
    session.press(MenuKey::Right);
    EXPECT_TRUE(actions.done.empty());
    session.press(MenuKey::Down);
    session.press(MenuKey::Up);
    EXPECT_EQ("Cabin", choice());
    session.press(MenuKey::Right);
    EXPECT_EQ((std::vector<std::string>{"cab X +step"}), actions.done);
}

TEST_F(MenuSessionTest, UT39_AMaskThatWentAwayWhileTheMenuWasClosedGivesTheFirst)
{
    gameInFront();
    openMenu();
    choose("Buttons");
    session.press(MenuKey::ToggleMenu);
    actions.rig->masks.pop_back();
    ++actions.rig->readCount;
    openMenu();
    EXPECT_EQ("Cabin", choice());
    goTo("Forward / back");
    session.press(MenuKey::Left);
    EXPECT_EQ((std::vector<std::string>{"cab Z -step"}), actions.done);
}

TEST_F(MenuSessionTest, UT39_MasksThatReadTheSameAreToldApart)
{
    actions.rig->masks = {rigMask("a", "Rim", "rig", "Rig A"), rigMask("b", "Rim", "wheel", "Wheel 1"), rigMask("c", "Rim", "wheel", "Wheel 1"),
        rigMask("d", "Rim", "button box", "Wheel 1"), rigMask("e", "All masks", "button box", "Box 1"), rigMask("f", "Alone", "button box", "Box 1")};
    const std::vector<RigMask> masks = actions.rig->masks;
    gameInFront();
    openMenu();
    goTo("Mask to move");
    std::map<std::string, int> seen;
    for (std::size_t i = 0; i <= masks.size(); ++i) {
        const std::string shown = choice();
        EXPECT_EQ(1, ++seen[shown]) << shown;
        EXPECT_EQ(i < masks.size() ? masks[i].name : "All masks", row("Mask to move").value);
        if (i < 5) {
            EXPECT_TRUE(contains(shown, masks[i].ownerName)) << shown;
        } else {
            EXPECT_EQ("", row("Mask to move").valueOwner);
        }
        session.press(MenuKey::Right);
    }
    EXPECT_EQ(masks.size() + 1, seen.size());
}

TEST_F(MenuSessionTest, UT39_AMaskThatIsntDrawnSaysOffAndWhyAndStillMoves)
{
    const std::string why = "Wheel mask above is off.";
    actions.rig->masks[1].hidden = why;
    gameInFront();
    openMenu();
    choose("Wheel rim (off)");
    EXPECT_TRUE(contains(session.view().message.text, why)) << session.view().message.text;
    goTo("Down / up");
    actions.answer = {"UT-39 moved.", false};
    session.press(MenuKey::Right);
    EXPECT_EQ((std::vector<std::string>{"rim Y +step"}), actions.done);
    EXPECT_TRUE(contains(session.view().message.text, "UT-39 moved."));
    EXPECT_TRUE(contains(session.view().message.text, why)) << session.view().message.text;
    actions.answer = {"UT-39 no.", true};
    session.press(MenuKey::Right);
    EXPECT_TRUE(contains(session.view().message.text, "UT-39 no."));
    EXPECT_TRUE(session.view().message.failed);
    actions.rig->masks[1].hidden.clear();
    EXPECT_EQ("Wheel rim", choice());
}

TEST_F(MenuSessionTest, UT39_AllMasksShowHowFarTheyWereMovedTogether)
{
    gameInFront();
    openMenu();
    choose("All masks");
    const std::string none = row("Down / up").value;
    EXPECT_FALSE(contains(none, "35.0"));
    EXPECT_FALSE(contains(none, " up"));
    goTo("Down / up");
    session.press(MenuKey::Right);
    session.press(MenuKey::Right);
    EXPECT_EQ("moved 5.0 cm up", row("Down / up").value);
    EXPECT_EQ(none, row("Left / right").value);
    actions.answer = {"UT-39 at the limit", true};
    session.press(MenuKey::Right);
    actions.answer = {};
    EXPECT_EQ("moved 5.0 cm up", row("Down / up").value) << "nothing moved";
    for (int i = 0; i < 3; ++i) session.press(MenuKey::Left);
    EXPECT_EQ("moved 2.5 cm down", row("Down / up").value);
    session.press(MenuKey::Right);
    EXPECT_EQ(none, row("Down / up").value) << "back where they were";
    session.press(MenuKey::Right);

    // A move of one mask in between doesn't count.
    choose("Cabin");
    goTo("Down / up");
    session.press(MenuKey::Right);
    choose("All masks");
    EXPECT_EQ("moved 2.5 cm up", row("Down / up").value);

    ++actions.rig->readCount;  // rig.json was read again
    EXPECT_EQ(none, row("Down / up").value);
    goTo("Down / up");
    session.press(MenuKey::Left);
    EXPECT_EQ("moved 2.5 cm down", row("Down / up").value);
    actions.duringMove = [this] { ++actions.rig->readCount; };  // the press itself found it changed
    session.press(MenuKey::Left);
    actions.duringMove = nullptr;
    EXPECT_EQ("moved 2.5 cm down", row("Down / up").value) << "counted from the file just read";
    session.press(MenuKey::ToggleMenu);
    session.press(MenuKey::ToggleMenu);
    EXPECT_EQ("All masks", choice());
    EXPECT_EQ(none, row("Down / up").value);
}

TEST_F(MenuSessionTest, UT39_AllMasksCountAMoveThatIsntWrittenYetButNotARefusedOne)
{
    gameInFront();
    openMenu();
    choose("All masks");
    goTo("Down / up");
    double step = kStep;
    const auto moveThem = [&] {
        for (RigMask& m : actions.rig->masks) m.positionM[1] += step;
    };
    actions.answer = {"UT-39 rig.json can't be written", true};
    actions.duringMove = moveThem;
    session.press(MenuKey::Right);
    EXPECT_EQ("moved 2.5 cm up", row("Down / up").value) << "the masks have moved; only the file is behind";
    EXPECT_EQ("UT-39 rig.json can't be written", session.view().message.text);
    EXPECT_TRUE(session.view().message.failed);
    actions.answer = {};
    session.press(MenuKey::Right);
    EXPECT_EQ("moved 5.0 cm up", row("Down / up").value);

    actions.answer = {"UT-39 a mask is at its limit", true};
    actions.duringMove = nullptr;  // refused: nothing moves
    session.press(MenuKey::Right);
    EXPECT_EQ("moved 5.0 cm up", row("Down / up").value);

    actions.answer = {"UT-39 rig.json can't be written", true};
    step = -kStep;
    actions.duringMove = moveThem;
    session.press(MenuKey::Left);
    EXPECT_EQ("moved 2.5 cm up", row("Down / up").value);

    // Another axis has its own count.
    const std::string none = row("Left / right").value;
    actions.duringMove = nullptr;
    goTo("Left / right");
    session.press(MenuKey::Right);
    EXPECT_EQ(none, row("Left / right").value);
}

TEST(MenuShortened, UT39_CutsOnlyWhatDoesntFitAndNeverACharacter)
{
    const auto bytes = [](std::size_t most) { return [most](const std::string& s) { return s.size() <= most; }; };
    EXPECT_EQ("", shortened("", bytes(0)));
    EXPECT_EQ("Wheel rim", shortened("Wheel rim", bytes(9)));
    EXPECT_EQ("Wheel...", shortened("Wheel rim", bytes(8)));
    // Characters of 1, 2, 3 and 4 bytes.
    const std::string text = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x8F\x81z\xC3\xA9\xE2\x82\xAC";
    const std::size_t starts[] = {0, 1, 3, 6, 10, 11, 13, 16};
    ASSERT_EQ(16u, text.size());
    for (std::size_t most = 3; most < text.size(); ++most) {
        std::size_t keep = 0;
        for (const std::size_t s : starts) {
            if (s + 3 <= most) keep = s;
        }
        EXPECT_EQ(text.substr(0, keep) + "...", shortened(text, bytes(most))) << most;
    }
    EXPECT_EQ(text, shortened(text, bytes(text.size())));
}

// ---- The launcher's own lines (M18) ----

TEST_F(MenuSessionTest, UT39_TheLaunchersOwnLinesShowItsTextAndPassThePressOn)
{
    gameInFront();
    session.layerState(layerState(Centre::Set), kRecenterKey);
    openMenu();
    for (const char* line : {"Wheel fitted", "Button box fitted", "Settings of", "Part", "Setting", "Value"}) {
        goTo(line);
        actions.other.reset();
        EXPECT_EQ("None", row(line).value) << line;
        actions.other = ChoiceText{"Wheel 1", "what it is"};
        EXPECT_EQ("Wheel 1", row(line).value) << line;
        EXPECT_EQ("what it is", session.view().message.text) << line;
        actions.done.clear();
        actions.answer = {"Fitted: b.", false};
        session.press(MenuKey::Left);
        session.press(MenuKey::Right);
        session.press(MenuKey::Enter);
        const std::string name = line;
        EXPECT_EQ((std::vector<std::string>{name + " -", name + " +", name + " +"}), actions.done);
        EXPECT_EQ("Fitted: b.", session.view().message.text);
        actions.answer = {};
    }
}

TEST_F(MenuSessionTest, UT39_TheSelectedRowIsAmongThoseDrawn)
{
    MenuView view;
    for (std::size_t selected = 0; selected < 16; ++selected) {
        for (auto& r : view.rows) r.selected = false;
        view.rows[selected].selected = true;
        const std::size_t first = firstShownRow(view, 10);
        EXPECT_LE(first, selected);
        EXPECT_LT(selected, first + 10);
        EXPECT_LE(first + 10, view.rows.size());
        EXPECT_EQ(selected < 10 ? 0u : selected - 9, first);
    }
    EXPECT_EQ(0u, firstShownRow(MenuView{}, 10));
}
