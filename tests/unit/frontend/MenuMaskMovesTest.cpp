// UT-39, moving masks one by one with the headset menu's keys, into a real rig.json and out
// of it again after a restart (SR-14, SR-19, IF-06): MenuSession.h with RigMaskStore.h.
// Written from docs/plan/m5-locked-to-the-rig-and-menu.md, the HeadsetMenu README and those
// headers.
//
// The actions stand in for LauncherApp, which has a window and isn't built here: its own
// lines (messages, the reason a mask isn't drawn) are not covered. What the layer draws from
// the file is UT15_RestartDrawsEachMaskWhereItWasMovedTo.

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "MenuSession.h"
#include "RigConfig.h"
#include "RigMaskEditor.h"
#include "RigMaskPanelConfig.h"
#include "RigMaskStore.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>

namespace fs = std::filesystem;
namespace cfg = srxr::config;
namespace rm = srxr::frontend::rigmask;
namespace mask = srxr::frontend::maskswitch;
namespace recenter = srxr::frontend::recenter;
using namespace srxr::frontend::menu;

namespace
{
struct StoreActions : MenuActions {
    explicit StoreActions(rm::RigMaskStore& s) : store(s) {}
    rm::RigMaskStore& store;

    KnownSwitches switches() const override { return mask::MaskSwitches{}; }
    RigMasks rigMasks() const override
    {
        if (!store.editable()) return std::nullopt;
        RigMaskList list;
        list.readCount = store.readCount();
        const cfg::RigConfig& config = store.editor().config();
        for (const rm::MaskListEntry& e : rm::listMasks(config)) {
            RigMask m;
            m.key = e.key;
            m.name = e.name;
            m.id = e.id;
            m.ownerKind = cfg::toString(e.ref.owner);
            m.ownerName = e.ownerName;
            m.positionM = rm::findMask(config, e.ref)->positionM;
            m.rotationDeg = rm::findMask(config, e.ref)->rotationDeg;
            list.masks.push_back(m);
        }
        return list;
    }
    MenuMessage setMask(mask::MaskGroup, bool) override { return {}; }
    MenuMessage setOutlines(bool) override { return {}; }
    MenuMessage recenter() override { return {}; }
    MenuMessage moveMask(const std::string& key, const std::string&, Axis axis, double metres) override
    {
        MenuMessage m;
        m.failed = store.moveOne(key, static_cast<int>(axis), metres, m.text) != rm::MoveResult::Moved;
        return m;
    }
    MenuMessage turnMask(const std::string& key, const std::string&, Angle angle, double degrees) override
    {
        MenuMessage m;
        m.failed = store.turnOne(key, static_cast<int>(angle), degrees, m.text) != rm::MoveResult::Moved;
        return m;
    }
    MenuMessage moveAllMasks(Axis axis, double metres) override
    {
        MenuMessage m;
        m.failed = !store.moveAll(static_cast<int>(axis), metres, m.text);
        return m;
    }
};

// The launcher from its start to its end, with the menu opened in the game.
struct Launcher {
    explicit Launcher(const fs::path& file)
        : store(file, rm::embeddedRigLimits().limits, 100, srxr::frontend::replaceFileStd), actions(store),
          session(recenter::Hotkey{0, 'I'}, {0.01, 0.5}, {"game.exe"}, actions)
    {
        store.reload();
        session.frontChanged("game.exe", 5);
        session.press(MenuKey::ToggleMenu);
    }
    MenuView::Row row(MenuLine line) const
    {
        const MenuView view = session.view();
        for (std::size_t i = 0; i < kMenuLines.size(); ++i) {
            if (kMenuLines[i] == line) return view.rows[i];
        }
        return {};
    }
    void goTo(MenuLine line)
    {
        for (std::size_t i = 0; i < kMenuLines.size() && !row(line).selected; ++i) session.press(MenuKey::Down);
        ASSERT_TRUE(row(line).selected);
    }
    void choose(const std::string& name)
    {
        ASSERT_NO_FATAL_FAILURE(goTo(MenuLine::MaskToMove));
        for (int i = 0; i < 5 && row(MenuLine::MaskToMove).value != name; ++i) session.press(MenuKey::Right);
        ASSERT_EQ(name, row(MenuLine::MaskToMove).value);
    }
    // Holds a key down for so many repeats, 30 ms apart.
    void hold(MenuLine line, MenuKey key, int repeats)
    {
        ASSERT_NO_FATAL_FAILURE(goTo(line));
        for (int i = 0; i < repeats; ++i) {
            session.press(key);
            store.writeIfDue(now += 30, false);
        }
    }
    std::array<std::string, 3> shown() const
    {
        return {row(MenuLine::PositionX).value, row(MenuLine::PositionY).value, row(MenuLine::PositionZ).value};
    }

    rm::RigMaskStore store;
    StoreActions actions;
    MenuSession session;
    std::int64_t now = 1000;
};
using Shown = std::array<std::string, 3>;

const char* const kBox = "Hands and wheel (the M3 test box)";
const char* const kRim = "Wheel rim";
const char* const kButtons = "Button box";

class MenuMaskMoves : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::random_device rd;
        m_dir = fs::temp_directory_path() / ("srxr-ut39-moves-" + std::to_string(rd()) + "-" + std::to_string(rd()));
        fs::create_directories(m_dir);
        m_file = m_dir / "rig.json";
        std::ofstream(m_file, std::ios::binary) << cfg::embeddedDefault("rig.json");
    }
    void TearDown() override
    {
        std::error_code ignored;
        fs::remove_all(m_dir, ignored);
    }
    fs::path m_dir, m_file;
};
}  // namespace

TEST_F(MenuMaskMoves, UT39_TwoMasksMovedApartAreBothThereAfterARestart)
{
    cfg::RigConfig before;
    {
        Launcher l(m_file);
        before = l.store.editor().config();
        EXPECT_EQ(kBox, l.row(MenuLine::MaskToMove).value);
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::PositionX, MenuKey::Left, 12));
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::PositionY, MenuKey::Right, 3));
        ASSERT_NO_FATAL_FAILURE(l.choose(kRim));
        EXPECT_EQ((Shown{"0.0 cm", "30.0 cm down", "45.0 cm forward"}), l.shown()) << "the first mask's moves are its own";
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::PositionZ, MenuKey::Left, 7));
        l.store.flush();  // the launcher ends
    }
    Launcher next(m_file);
    EXPECT_EQ(kBox, next.row(MenuLine::MaskToMove).value);
    EXPECT_EQ((Shown{"12.0 cm left", "32.0 cm down", "50.0 cm forward"}), next.shown());
    ASSERT_NO_FATAL_FAILURE(next.choose(kRim));
    EXPECT_EQ((Shown{"0.0 cm", "30.0 cm down", "52.0 cm forward"}), next.shown());
    ASSERT_NO_FATAL_FAILURE(next.choose(kButtons));
    EXPECT_EQ((Shown{"30.0 cm right", "40.0 cm down", "45.0 cm forward"}), next.shown()) << "never moved";

    // Nothing else in the file changed.
    before.rigs[0].masks[0].positionM = {-0.12, -0.32, -0.5};
    before.rigs[0].wheels[0].masks[0].positionM = {0.0, -0.3, -0.52};
    EXPECT_TRUE(before == next.store.editor().config());
}

TEST_F(MenuMaskMoves, UT39_OneMaskThenAllTogetherAddsUp)
{
    {
        Launcher l(m_file);
        ASSERT_NO_FATAL_FAILURE(l.choose(kButtons));
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::PositionX, MenuKey::Right, 5));
        ASSERT_NO_FATAL_FAILURE(l.choose("All masks"));
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::PositionX, MenuKey::Right, 2));
        EXPECT_EQ("moved 2.0 cm right", l.row(MenuLine::PositionX).value);
        l.store.flush();
    }
    Launcher next(m_file);
    const std::map<std::string, std::string> x = {{kBox, "2.0 cm right"}, {kRim, "2.0 cm right"}, {kButtons, "37.0 cm right"}};
    for (const auto& m : x) {
        ASSERT_NO_FATAL_FAILURE(next.choose(m.first));
        EXPECT_EQ(m.second, next.row(MenuLine::PositionX).value) << m.first;
    }
}

TEST_F(MenuMaskMoves, UT39_ATurnedMaskIsThereAfterARestartAndGoesAllTheWayRound)
{
    cfg::RigConfig before;
    {
        Launcher l(m_file);
        before = l.store.editor().config();
        ASSERT_NO_FATAL_FAILURE(l.choose(kRim));
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::TurnYaw, MenuKey::Left, 5));
        ASSERT_NO_FATAL_FAILURE(l.hold(MenuLine::TurnRoll, MenuKey::Right, 3));
        l.store.flush();
    }
    Launcher next(m_file);
    const cfg::RigConfig& after = next.store.editor().config();
    const std::vector<rm::MaskListEntry> masks = rm::listMasks(after);
    ASSERT_EQ(rm::listMasks(before).size(), masks.size());
    for (const rm::MaskListEntry& e : masks) {
        std::array<double, 3> expected = rm::findMask(before, e.ref)->rotationDeg;
        if (e.name == kRim) {
            expected[0] += 2.5;
            expected[2] -= 1.5;
        }
        for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(expected[k], rm::findMask(after, e.ref)->rotationDeg[k], 1e-9) << e.name;
        EXPECT_EQ(rm::findMask(before, e.ref)->positionM, rm::findMask(after, e.ref)->positionM) << e.name;
    }

    std::string error;
    const std::string key = masks.front().key;
    ASSERT_EQ(rm::MoveResult::Moved, next.store.turnOne(key, 1, 359.9 - rm::findMask(after, masks.front().ref)->rotationDeg[1], error)) << error;
    ASSERT_EQ(rm::MoveResult::Moved, next.store.turnOne(key, 1, 0.5, error)) << error;
    EXPECT_NEAR(0.4, rm::findMask(after, masks.front().ref)->rotationDeg[1], 1e-9) << "a whole turn back";
    EXPECT_EQ(rm::MoveResult::Gone, next.store.turnOne("nowhere", 1, 0.5, error));
    EXPECT_EQ(rm::MoveResult::Failed, next.store.turnOne(key, 3, 0.5, error));
}
