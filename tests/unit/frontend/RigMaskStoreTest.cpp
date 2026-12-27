// UT-39, moving all masks from the headset menu: moveActiveRigMasks and layoutMask
// (src/frontend/Launcher/RigMaskEditor.h), and RigMaskStore.h, the one copy of rig.json that
// the menu and the window's Masks panel share (SR-14, SR-19, IF-06, IF-08). Written from
// those headers and the HeadsetMenu README, not from the .cpp files. Real files in a
// temporary folder; failures come through the store's seams.

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "RigConfig.h"
#include "RigMaskEditor.h"
#include "RigMaskPanelConfig.h"
#include "RigMaskStore.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace cfg = srxr::config;
using namespace srxr::frontend::rigmask;
using Outcome = RigMaskStore::Outcome;

namespace
{
constexpr std::int64_t kInterval = 100;

RigLimits limits()
{
    const RigLimitsResult r = embeddedRigLimits();
    EXPECT_TRUE(r.ok) << r.error;
    return r.limits;
}

cfg::MaskConfig box(const std::string& id, double x, double y, double z, bool enabled = true)
{
    cfg::MaskConfig m;
    m.id = id;
    m.enabled = enabled;
    m.shape = cfg::MaskShape::Box;
    m.positionM = {x, y, z};
    m.sizeM = {0.2, 0.2, 0.2};
    return m;
}

// The built-in rig, with a second wheel and button box that aren't fitted, and a second rig.
cfg::RigConfig bigConfig()
{
    const cfg::json::ParseResult p = cfg::json::parse(cfg::embeddedDefault("rig.json"));
    EXPECT_TRUE(p.ok) << p.error;
    cfg::RigConfig c;
    std::string error;
    EXPECT_TRUE(cfg::rigFromJson(p.value, c, error)) << error;
    cfg::RigProfile other = c.rigs[0];
    other.id = "rig_b";
    cfg::RigProfile& rig = c.rigs[0];
    rig.masks.push_back(box("second", 0.123456789, 1.5, -2.25, false));
    cfg::DeviceConfig wheel = rig.wheels[0];
    wheel.id = "wheel_2";
    wheel.masks = {box("w2", -0.4, 0.1, 0.3)};
    rig.wheels.push_back(wheel);
    cfg::DeviceConfig buttons = rig.buttonBoxes[0];
    buttons.id = "box_2";
    buttons.masks = {box("b2", 0.7, -0.7, 0.07)};
    rig.buttonBoxes.push_back(buttons);
    c.rigs.push_back(other);
    return c;
}

// Every mask of a rig, fitted or not.
std::vector<cfg::MaskConfig*> all(cfg::RigProfile& rig)
{
    std::vector<cfg::MaskConfig*> masks;
    for (cfg::MaskConfig& m : rig.masks) masks.push_back(&m);
    for (cfg::DeviceConfig& w : rig.wheels) {
        for (cfg::MaskConfig& m : w.masks) masks.push_back(&m);
    }
    for (cfg::DeviceConfig& b : rig.buttonBoxes) {
        for (cfg::MaskConfig& m : b.masks) masks.push_back(&m);
    }
    return masks;
}
}  // namespace

// ---- Moving the layout ------------------------------------------------------------------------

TEST(RigMaskMove, UT39_EveryMaskOfTheActiveRigMovesAndNothingElseChanges)
{
    const cfg::RigConfig before = bigConfig();
    for (int axis = 0; axis < 3; ++axis) {
        SCOPED_TRACE(axis);
        cfg::RigConfig config = before;
        std::string error;
        ASSERT_TRUE(moveActiveRigMasks(config, axis, 0.01, limits(), error)) << error;
        cfg::RigConfig want = before;
        const std::vector<cfg::MaskConfig*> moved = all(config.rigs[0]);
        const std::vector<cfg::MaskConfig*> wanted = all(want.rigs[0]);
        ASSERT_EQ(6u, moved.size());
        for (std::size_t i = 0; i < moved.size(); ++i) {
            EXPECT_NEAR(wanted[i]->positionM[axis] + 0.01, moved[i]->positionM[axis], 1e-9) << moved[i]->id;
            wanted[i]->positionM[axis] = moved[i]->positionM[axis];
        }
        EXPECT_TRUE(want == config) << "only that axis of the active rig's masks";
    }
    // Floating point noise is cleared: -0.35 + 0.01 is written as -0.34.
    cfg::RigConfig config = before;
    std::string error;
    ASSERT_TRUE(moveActiveRigMasks(config, 1, 0.01, limits(), error));
    EXPECT_EQ(-0.34, config.rigs[0].masks[0].positionM[1]);
}

TEST(RigMaskMove, UT39_ThereAndBackIsTheSameConfig)
{
    const cfg::RigConfig before = bigConfig();
    cfg::RigConfig config = before;
    std::string error;
    for (int axis = 0; axis < 3; ++axis) {
        for (int i = 0; i < 137; ++i) ASSERT_TRUE(moveActiveRigMasks(config, axis, 0.01, limits(), error)) << error;
        for (int i = 0; i < 137; ++i) ASSERT_TRUE(moveActiveRigMasks(config, axis, -0.01, limits(), error)) << error;
    }
    EXPECT_TRUE(before == config);
}

TEST(RigMaskMove, UT39_UpToTheLimitIsAllowedAndPastItNothingMoves)
{
    for (const double sign : {1.0, -1.0}) {
        SCOPED_TRACE(sign);
        cfg::RigConfig config = bigConfig();
        config.rigs[0].wheels[1].masks[0].positionM[0] = sign * 9.99;  // a mask that isn't even fitted
        std::string error;
        ASSERT_TRUE(moveActiveRigMasks(config, 0, sign * 0.01, limits(), error)) << error;
        EXPECT_EQ(sign * 10.0, config.rigs[0].wheels[1].masks[0].positionM[0]);
        const cfg::RigConfig atLimit = config;
        error.clear();
        EXPECT_FALSE(moveActiveRigMasks(config, 0, sign * 0.01, limits(), error));
        EXPECT_NE(std::string::npos, error.find("w2")) << error;
        EXPECT_TRUE(atLimit == config) << "all or nothing";
        EXPECT_TRUE(moveActiveRigMasks(config, 0, sign * -0.01, limits(), error));
    }
}

TEST(RigMaskMove, UT39_BadMovesAreRefusedWithAnError)
{
    const cfg::RigConfig before = bigConfig();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const std::pair<int, double> moves[] = {{0, nan}, {1, inf}, {2, -inf}, {-1, 0.01}, {3, 0.01}};
    for (const auto& move : moves) {
        cfg::RigConfig config = before;
        std::string error;
        EXPECT_FALSE(moveActiveRigMasks(config, move.first, move.second, limits(), error)) << move.first << " " << move.second;
        EXPECT_FALSE(error.empty());
        EXPECT_TRUE(before == config);
    }
    cfg::RigConfig empty = before;
    empty.rigs[0].masks.clear();
    empty.rigs[0].wheels.clear();
    empty.rigs[0].buttonBoxes.clear();
    std::string error;
    EXPECT_FALSE(moveActiveRigMasks(empty, 0, 0.01, limits(), error));
    EXPECT_FALSE(error.empty());
    cfg::RigConfig noRig = before;
    noRig.activeRig = "rig_x";
    error.clear();
    EXPECT_FALSE(moveActiveRigMasks(noRig, 0, 0.01, limits(), error));
    EXPECT_FALSE(error.empty());
}

TEST(RigMaskMove, UT39_TheLayoutsMaskDoesNotDependOnWhatIsFitted)
{
    cfg::RigConfig c = bigConfig();
    ASSERT_NE(nullptr, layoutMask(c));
    EXPECT_EQ("test_box", layoutMask(c)->id);
    c.rigs[0].masks.clear();
    ASSERT_NE(nullptr, layoutMask(c));
    EXPECT_EQ("rim", layoutMask(c)->id);
    c.rigs[0].activeWheel = "wheel_2";
    EXPECT_EQ("rim", layoutMask(c)->id);
    c.rigs[0].wheels.clear();
    EXPECT_EQ("buttons", layoutMask(c)->id);
    c.rigs[0].buttonBoxes.clear();
    EXPECT_EQ(nullptr, layoutMask(c));
}

// ---- Moving one mask ----------------------------------------------------------------------------

namespace
{
const char* const kBoxKey = "rig_a/rig/rig_a/test_box";
const char* const kSecondKey = "rig_a/rig/rig_a/second";
const char* const kRimKey = "rig_a/wheel/wheel_1/rim";
const char* const kButtonsKey = "rig_a/button box/box_1/buttons";

cfg::MaskConfig* byKey(cfg::RigConfig& c, const std::string& key)
{
    for (const MaskListEntry& e : listMasks(c)) {
        if (e.key == key) return findMask(c, e.ref);
    }
    return nullptr;
}
}  // namespace

TEST(RigMaskMoveOne, UT39_TheListNamesEveryFittedMask)
{
    cfg::RigConfig c = bigConfig();
    const std::vector<MaskListEntry> list = listMasks(c);
    const char* const keys[] = {kBoxKey, kSecondKey, kRimKey, kButtonsKey};
    ASSERT_EQ(4u, list.size());
    for (std::size_t i = 0; i < 4; ++i) EXPECT_EQ(keys[i], list[i].key);
    EXPECT_EQ("second", list[1].name) << "its id, without a name";
    EXPECT_EQ("Wheel rim", list[2].name);
    EXPECT_EQ("Wheel 1", list[2].ownerName);
    c.rigs[0].wheels[0].name.clear();
    c.rigs[0].wheels[0].masks[0].name = "Other";
    EXPECT_EQ("wheel_1", listMasks(c)[2].ownerName);
    EXPECT_EQ(kRimKey, listMasks(c)[2].key) << "whatever else changes";
}

TEST(RigMaskMoveOne, UT39_OnlyThatPositionChanges)
{
    const cfg::RigConfig before = bigConfig();
    for (const char* key : {kBoxKey, kSecondKey, kRimKey, kButtonsKey}) {
        for (int axis = 0; axis < 3; ++axis) {
            SCOPED_TRACE(testing::Message() << key << " axis " << axis);
            cfg::RigConfig config = before;
            std::string error;
            ASSERT_EQ(MoveResult::Moved, moveRigMask(config, key, axis, 0.01, limits(), error)) << error;
            cfg::RigConfig want = before;
            const double to = byKey(config, key)->positionM[axis];
            EXPECT_NEAR(byKey(want, key)->positionM[axis] + 0.01, to, 1e-9);
            byKey(want, key)->positionM[axis] = to;
            EXPECT_TRUE(want == config);
            ASSERT_EQ(MoveResult::Moved, moveRigMask(config, key, axis, -0.01, limits(), error)) << error;
            EXPECT_TRUE(before == config) << "and back";
        }
    }
    cfg::RigConfig config = before;
    std::string error;
    ASSERT_EQ(MoveResult::Moved, moveRigMask(config, kBoxKey, 1, 0.01, limits(), error));
    EXPECT_EQ(-0.34, byKey(config, kBoxKey)->positionM[1]) << "no floating point noise";
}

TEST(RigMaskMoveOne, UT39_StopsAtTheLimitWhereverTheOthersAre)
{
    for (const double sign : {1.0, -1.0}) {
        cfg::RigConfig config = bigConfig();
        byKey(config, kRimKey)->positionM[0] = sign * 9.99;
        byKey(config, kButtonsKey)->positionM[0] = sign * 10.0;
        std::string error;
        ASSERT_EQ(MoveResult::Moved, moveRigMask(config, kRimKey, 0, sign * 0.01, limits(), error)) << error;
        EXPECT_EQ(sign * 10.0, byKey(config, kRimKey)->positionM[0]);
        const cfg::RigConfig at = config;
        EXPECT_EQ(MoveResult::AtLimit, moveRigMask(config, kRimKey, 0, sign * 0.01, limits(), error));
        EXPECT_FALSE(error.empty());
        EXPECT_TRUE(at == config);
    }
}

TEST(RigMaskMoveOne, UT39_AMaskThatIsntFittedOrDoesntExistIsGone)
{
    const cfg::RigConfig before = bigConfig();
    for (const char* key : {"rig_a/wheel/wheel_2/w2", "rig_a/button box/box_2/b2", "rig_b/wheel/wheel_1/rim", "rig_a/wheel/wheel_1/rim2", "rim", ""}) {
        cfg::RigConfig config = before;
        std::string error;
        EXPECT_EQ(MoveResult::Gone, moveRigMask(config, key, 0, 0.01, limits(), error)) << key;
        EXPECT_FALSE(error.empty());
        EXPECT_TRUE(before == config);
    }
    cfg::RigConfig other = before;
    other.activeRig = "rig_b";
    std::string error;
    EXPECT_EQ(MoveResult::Gone, moveRigMask(other, kRimKey, 0, 0.01, limits(), error)) << "another rig is active";
    cfg::RigConfig off = before;
    off.rigs[0].activeWheel.reset();
    EXPECT_EQ(MoveResult::Gone, moveRigMask(off, kRimKey, 0, 0.01, limits(), error)) << "no wheel fitted";
}

TEST(RigMaskMoveOne, UT39_BadInputFails)
{
    const cfg::RigConfig before = bigConfig();
    const double inf = std::numeric_limits<double>::infinity();
    const std::pair<int, double> moves[] = {{0, std::numeric_limits<double>::quiet_NaN()}, {1, inf}, {2, -inf}, {-1, 0.01}, {3, 0.01}};
    for (const auto& move : moves) {
        cfg::RigConfig config = before;
        std::string error;
        EXPECT_EQ(MoveResult::Failed, moveRigMask(config, kRimKey, move.first, move.second, limits(), error)) << move.first << " " << move.second;
        EXPECT_FALSE(error.empty());
        EXPECT_TRUE(before == config);
    }
}

// ---- The store ----------------------------------------------------------------------------------

namespace
{
class RigMaskStoreFile : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::random_device rd;
        m_dir = fs::temp_directory_path() / ("srxr-ut39-rig-" + std::to_string(rd()) + "-" + std::to_string(rd()));
        fs::create_directories(m_dir);
        m_file = m_dir / "rig.json";
        put(cfg::rigToJson(bigConfig()));
    }
    void TearDown() override
    {
        std::error_code ignored;
        fs::remove_all(m_dir, ignored);
    }

    RigMaskStore makeStore()
    {
        return RigMaskStore(m_file, limits(), kInterval, [this](const fs::path& from, const fs::path& to, std::string& error) {
            ++m_writes;
            if (m_failWrites) {
                error = "UT-39 the disk is full";
                return false;
            }
            return srxr::frontend::replaceFileStd(from, to, error);
        });
    }
    void put(const std::string& text)
    {
        std::ofstream out(m_file, std::ios::binary | std::ios::trunc);
        out << text;
    }
    std::string text() const
    {
        std::ifstream in(m_file, std::ios::binary);
        std::ostringstream out;
        out << in.rdbuf();
        return out.str();
    }
    // position_m[axis] of the layout's mask as the file has it.
    double onDisk(int axis) const
    {
        const cfg::json::ParseResult p = cfg::json::parse(text());
        cfg::RigConfig c;
        std::string error;
        EXPECT_TRUE(p.ok && cfg::rigFromJson(p.value, c, error)) << p.error << error;
        return c.rigs.empty() || c.rigs[0].masks.empty() ? 99.0 : c.rigs[0].masks[0].positionM[axis];
    }
    // Another program changes the file: the first mask's x.
    void changeOutside(double x)
    {
        cfg::RigConfig c = bigConfig();
        c.rigs[0].masks[0].positionM[0] = x;
        put(cfg::rigToJson(c));
    }
    void move(RigMaskStore& store, int axis = 1, double metres = 0.01)
    {
        std::string error;
        ASSERT_TRUE(store.moveAll(axis, metres, error)) << error;
    }

    fs::path m_dir, m_file;
    int m_writes = 0;
    bool m_failWrites = false;
};
}  // namespace

TEST_F(RigMaskStoreFile, UT39_ReadsNothingUntilReload)
{
    RigMaskStore store = makeStore();
    EXPECT_TRUE(store.ok());
    EXPECT_FALSE(store.editable());
    EXPECT_FALSE(store.position().has_value());
    std::string error;
    EXPECT_FALSE(store.pending());
    store.reload();
    EXPECT_EQ(FileState::Loaded, store.state());
    ASSERT_TRUE(store.position().has_value());
    EXPECT_EQ(-0.35, (*store.position())[1]);
    EXPECT_EQ(Outcome::Nothing, store.writeIfDue(0, false));
    EXPECT_EQ(0, m_writes);
}

TEST_F(RigMaskStoreFile, UT39_HeldKeyWritesAtMostOncePerIntervalAndTheLastPositionAlways)
{
    RigMaskStore store = makeStore();
    store.reload();
    std::vector<std::int64_t> writtenAt;
    std::int64_t now = 1000;
    for (int i = 0; i < 40; ++i, now += 30) {  // key repeat: 40 moves of 1 cm in 1.2 s
        ASSERT_NO_FATAL_FAILURE(move(store));
        EXPECT_NEAR(-0.35 + 0.01 * (i + 1), (*store.position())[1], 1e-9) << "shown at once";
        if (store.writeIfDue(now, true) == Outcome::Written) writtenAt.push_back(now);
    }
    ASSERT_GE(writtenAt.size(), 5u);
    for (std::size_t i = 1; i < writtenAt.size(); ++i) EXPECT_GE(writtenAt[i] - writtenAt[i - 1], kInterval);
    for (int i = 0; i < 10; ++i, now += 30) store.writeIfDue(now, false);
    EXPECT_FALSE(store.pending());
    EXPECT_NEAR(0.05, onDisk(1), 1e-9);
    const int writes = m_writes;
    EXPECT_EQ(Outcome::Nothing, store.writeIfDue(now + 1000, false));
    EXPECT_EQ(writes, m_writes);
}

TEST_F(RigMaskStoreFile, UT39_AnEditInTheWindowAndAMoveInTheMenuAreWrittenTogether)
{
    RigMaskStore store = makeStore();
    store.reload();
    ASSERT_TRUE(store.editor().setRigSteps(2));
    store.edited();
    ASSERT_NO_FATAL_FAILURE(move(store));
    EXPECT_EQ(Outcome::Written, store.writeIfDue(1000, false));
    EXPECT_EQ(1, m_writes);
    EXPECT_NEAR(-0.34, onDisk(1), 1e-9);
    RigMaskStore again = makeStore();
    again.reload();
    EXPECT_TRUE(again.editor().config() == store.editor().config());
    EXPECT_EQ(2, again.editor().config().rigs[0].edges.steps);
}

TEST_F(RigMaskStoreFile, UT39_AFileChangedOutsideWinsOverMovesAlone)
{
    RigMaskStore store = makeStore();
    store.reload();
    ASSERT_NO_FATAL_FAILURE(move(store));
    changeOutside(0.77);
    const std::string outside = text();
    EXPECT_EQ(Outcome::ReadAgain, store.writeIfDue(1000, false));
    EXPECT_EQ(outside, text());
    EXPECT_FALSE(store.pending());
    EXPECT_FALSE(store.conflict());
    ASSERT_TRUE(store.position().has_value());
    EXPECT_EQ(0.77, (*store.position())[0]);
    EXPECT_EQ(-0.35, (*store.position())[1]) << "the move was dropped";
    // The next press works on what the file holds.
    ASSERT_NO_FATAL_FAILURE(move(store));
    EXPECT_EQ(Outcome::Written, store.writeIfDue(2000, false));
    EXPECT_EQ(0.77, onDisk(0));
    EXPECT_NEAR(-0.34, onDisk(1), 1e-9);
}

TEST_F(RigMaskStoreFile, UT39_AMoveStartsFromAFileChangedOutsideBefore)
{
    RigMaskStore store = makeStore();
    store.reload();
    changeOutside(0.77);
    ASSERT_NO_FATAL_FAILURE(move(store, 0));
    EXPECT_NEAR(0.78, (*store.position())[0], 1e-9);
    EXPECT_EQ(Outcome::Written, store.writeIfDue(1000, false));
    EXPECT_NEAR(0.78, onDisk(0), 1e-9);
}

TEST_F(RigMaskStoreFile, UT39_AnUnwrittenEditWaitsForReloadOrOverwrite)
{
    for (const bool overwrite : {true, false}) {
        SCOPED_TRACE(overwrite ? "Overwrite" : "Reload");
        put(cfg::rigToJson(bigConfig()));
        RigMaskStore store = makeStore();
        store.reload();
        ASSERT_TRUE(store.editor().setRigSteps(2));
        store.edited();
        ASSERT_NO_FATAL_FAILURE(move(store));
        changeOutside(0.77);
        const std::string outside = text();
        EXPECT_EQ(Outcome::Conflict, store.writeIfDue(1000, false));
        EXPECT_TRUE(store.conflict());
        for (std::int64_t now = 1100; now < 3000; now += 200) EXPECT_EQ(Outcome::Nothing, store.writeIfDue(now, false));
        store.flush();
        EXPECT_FALSE(store.refresh());
        EXPECT_EQ(outside, text()) << "nothing overwritten unseen";
        EXPECT_EQ(2, store.editor().config().rigs[0].edges.steps) << "and nothing dropped";
        if (overwrite) {
            EXPECT_TRUE(store.overwrite());
            EXPECT_NEAR(-0.34, onDisk(1), 1e-9);
            EXPECT_EQ(0.0, onDisk(0));
        } else {
            store.reload();
            EXPECT_EQ(outside, text());
            EXPECT_EQ(0.77, (*store.position())[0]);
        }
        EXPECT_FALSE(store.conflict());
        EXPECT_FALSE(store.pending());
        ASSERT_NO_FATAL_FAILURE(move(store));
        EXPECT_EQ(Outcome::Written, store.writeIfDue(5000, false));
    }
}

TEST_F(RigMaskStoreFile, UT39_AFailedWriteIsTriedAgainAfterTheInterval)
{
    RigMaskStore store = makeStore();
    store.reload();
    const std::string before = text();
    m_failWrites = true;
    ASSERT_NO_FATAL_FAILURE(move(store));
    EXPECT_EQ(Outcome::Failed, store.writeIfDue(1000, false));
    EXPECT_NE(std::string::npos, store.writeError().find("UT-39 the disk is full")) << store.writeError();
    EXPECT_TRUE(store.pending());
    EXPECT_EQ(Outcome::Nothing, store.writeIfDue(1000 + kInterval - 1, false));
    EXPECT_EQ(1, m_writes);
    EXPECT_EQ(before, text());
    m_failWrites = false;
    EXPECT_EQ(Outcome::Written, store.writeIfDue(1000 + kInterval, false));
    EXPECT_TRUE(store.writeError().empty());
    EXPECT_NEAR(-0.34, onDisk(1), 1e-9);
}

TEST_F(RigMaskStoreFile, UT39_AFileThatIsGoneCountsAtTheSecondLook)
{
    RigMaskStore store = makeStore();
    store.reload();
    const std::string before = text();
    fs::remove(m_file);
    EXPECT_FALSE(store.refresh()) << "an editor may be replacing it";
    EXPECT_EQ(FileState::Loaded, store.state());
    put(before);
    store.refresh();
    EXPECT_EQ(FileState::Loaded, store.state());
    fs::remove(m_file);
    EXPECT_FALSE(store.refresh());
    EXPECT_TRUE(store.refresh());
    EXPECT_EQ(FileState::Missing, store.state());
    EXPECT_TRUE(store.editable());
    ASSERT_TRUE(store.position().has_value());
    EXPECT_EQ(-0.35, (*store.position())[1]) << "the default the layer uses too";
    ASSERT_NO_FATAL_FAILURE(move(store));
    EXPECT_EQ(Outcome::Written, store.writeIfDue(1000, false));
    EXPECT_NEAR(-0.34, onDisk(1), 1e-9);
}

TEST_F(RigMaskStoreFile, UT39_RefreshPicksUpAChangeButNotOverUnwrittenWork)
{
    RigMaskStore store = makeStore();
    store.reload();
    EXPECT_FALSE(store.refresh()) << "nothing changed";
    changeOutside(0.5);
    EXPECT_TRUE(store.refresh());
    EXPECT_EQ(0.5, (*store.position())[0]);
    ASSERT_NO_FATAL_FAILURE(move(store, 0));
    changeOutside(0.6);
    EXPECT_FALSE(store.refresh());
    EXPECT_NEAR(0.51, (*store.position())[0], 1e-9);
}

TEST_F(RigMaskStoreFile, UT39_FlushWritesWhatIsWaitingAtOnce)
{
    RigMaskStore store = makeStore();
    store.reload();
    ASSERT_NO_FATAL_FAILURE(move(store));
    EXPECT_EQ(Outcome::Written, store.writeIfDue(1000, true));
    ASSERT_NO_FATAL_FAILURE(move(store));
    EXPECT_EQ(Outcome::Nothing, store.writeIfDue(1010, true));
    store.flush();
    EXPECT_FALSE(store.pending());
    EXPECT_NEAR(-0.33, onDisk(1), 1e-9);
}

TEST_F(RigMaskStoreFile, UT39_ARefusedFileCantBeMovedOrOverwrittenByAMove)
{
    put("{\"version\": 1}");
    RigMaskStore store = makeStore();
    store.reload();
    EXPECT_EQ(FileState::Refused, store.state());
    EXPECT_FALSE(store.readError().empty());
    EXPECT_FALSE(store.position().has_value());
    std::string error;
    EXPECT_FALSE(store.moveAll(0, 0.01, error));
    EXPECT_FALSE(error.empty());
    store.flush();
    EXPECT_EQ(Outcome::Nothing, store.writeIfDue(1000, false));
    EXPECT_EQ("{\"version\": 1}", text());
}

// ---- One mask through the store --------------------------------------------------------------------

namespace
{
// The number of lines in which two texts differ; -1: not the same number of lines.
int differentLines(const std::string& a, const std::string& b)
{
    std::istringstream x(a), y(b);
    std::string p, q;
    int count = 0;
    for (;;) {
        const bool more = static_cast<bool>(std::getline(x, p));
        if (more != static_cast<bool>(std::getline(y, q))) return -1;
        if (!more) return count;
        if (p != q) ++count;
    }
}

class RigMaskStoreOne : public RigMaskStoreFile
{
protected:
    void moveOne(RigMaskStore& store, const std::string& key, int axis, double metres = 0.01)
    {
        std::string error;
        ASSERT_EQ(MoveResult::Moved, store.moveOne(key, axis, metres, error)) << error;
    }
    cfg::RigConfig fileConfig() const
    {
        const cfg::json::ParseResult p = cfg::json::parse(text());
        cfg::RigConfig c;
        std::string error;
        EXPECT_TRUE(p.ok && cfg::rigFromJson(p.value, c, error)) << p.error << error;
        return c;
    }
};
}  // namespace

TEST_F(RigMaskStoreOne, UT39_TheFileDiffersOnlyInThatPosition)
{
    const std::string before = text();
    for (const char* key : {kBoxKey, kSecondKey, kRimKey, kButtonsKey}) {
        SCOPED_TRACE(key);
        put(before);
        RigMaskStore store = makeStore();
        store.reload();
        ASSERT_NO_FATAL_FAILURE(moveOne(store, key, 0, 0.03));
        EXPECT_EQ(Outcome::Written, store.writeIfDue(1000, false));
        EXPECT_EQ(1, differentLines(before, text()));
        cfg::RigConfig want = bigConfig();
        cfg::RigConfig got = fileConfig();
        ASSERT_NE(nullptr, byKey(got, key));
        EXPECT_NEAR(byKey(want, key)->positionM[0] + 0.03, byKey(got, key)->positionM[0], 1e-9);
        byKey(want, key)->positionM[0] = byKey(got, key)->positionM[0];
        EXPECT_TRUE(want == got);
    }
}

TEST_F(RigMaskStoreOne, UT39_TheWindowsSelectionAndUnwrittenEditStay)
{
    RigMaskStore store = makeStore();
    store.reload();
    const auto selected = store.editor().selected();
    const double scale = store.editor().scalePercent();
    ASSERT_TRUE(store.editor().setRigSteps(2));
    store.edited();
    ASSERT_NO_FATAL_FAILURE(moveOne(store, kButtonsKey, 2));
    EXPECT_TRUE(selected == store.editor().selected());
    EXPECT_EQ(scale, store.editor().scalePercent());
    EXPECT_EQ(2, store.editor().config().rigs[0].edges.steps);
    EXPECT_EQ(Outcome::Written, store.writeIfDue(1000, false));
    EXPECT_EQ(1, m_writes);
    cfg::RigConfig want = bigConfig();
    want.rigs[0].edges.steps = 2;
    cfg::RigConfig got = fileConfig();
    EXPECT_NEAR(-0.44, byKey(got, kButtonsKey)->positionM[2], 1e-9);
    byKey(want, kButtonsKey)->positionM[2] = byKey(got, kButtonsKey)->positionM[2];
    EXPECT_TRUE(want == got);
}

TEST_F(RigMaskStoreOne, UT39_ARefusedMoveWritesNothing)
{
    RigMaskStore store = makeStore();
    store.reload();
    const std::string before = text();
    std::string error;
    EXPECT_EQ(MoveResult::AtLimit, store.moveOne(kRimKey, 0, 10.5, error));
    EXPECT_EQ(MoveResult::Gone, store.moveOne("rig_a/wheel/wheel_2/w2", 0, 0.01, error));
    EXPECT_EQ(MoveResult::Failed, store.moveOne(kRimKey, 3, 0.01, error));
    EXPECT_FALSE(store.pending());
    store.flush();
    EXPECT_EQ(0, m_writes);
    EXPECT_EQ(before, text());

    put("{\"version\": 1}");
    store.reload();
    EXPECT_EQ(MoveResult::Failed, store.moveOne(kRimKey, 0, 0.01, error)) << "a file that can't be used";
    EXPECT_FALSE(error.empty());
    store.flush();
    EXPECT_EQ("{\"version\": 1}", text());
}

TEST_F(RigMaskStoreOne, UT39_AWheelTakenOffOutsideIsGoneAndNoOtherMaskMoves)
{
    RigMaskStore store = makeStore();
    store.reload();
    cfg::RigConfig c = bigConfig();
    c.rigs[0].activeWheel = "wheel_2";
    put(cfg::rigToJson(c));
    const std::string outside = text();
    const std::uint32_t reads = store.readCount();
    std::string error;
    EXPECT_EQ(MoveResult::Gone, store.moveOne(kRimKey, 0, 0.01, error));
    EXPECT_EQ(reads + 1, store.readCount());
    EXPECT_FALSE(store.pending());
    store.flush();
    EXPECT_EQ(outside, text());
}

TEST_F(RigMaskStoreOne, UT39_AFileChangedOutsideIsTreatedAsForAllMasks)
{
    RigMaskStore store = makeStore();
    store.reload();
    ASSERT_NO_FATAL_FAILURE(moveOne(store, kRimKey, 1));
    changeOutside(0.77);
    const std::uint32_t reads = store.readCount();
    EXPECT_EQ(Outcome::ReadAgain, store.writeIfDue(1000, false)) << "only a move was waiting: the file wins";
    EXPECT_GT(store.readCount(), reads);

    ASSERT_TRUE(store.editor().setRigSteps(2));
    store.edited();
    ASSERT_NO_FATAL_FAILURE(moveOne(store, kRimKey, 1));
    changeOutside(0.5);
    const std::string outside = text();
    EXPECT_EQ(Outcome::Conflict, store.writeIfDue(2000, false));
    std::string error;
    EXPECT_EQ(MoveResult::Failed, store.moveOne(kRimKey, 1, 0.01, error)) << "waits for the window";
    EXPECT_FALSE(error.empty());
    store.flush();
    EXPECT_EQ(outside, text());
}

TEST_F(RigMaskStoreOne, UT39_TheLastPositionOfAHeldKeyIsWrittenAlsoWhenTheLauncherEnds)
{
    RigMaskStore store = makeStore();
    store.reload();
    std::int64_t now = 1000;
    for (int i = 0; i < 20; ++i, now += 30) {
        ASSERT_NO_FATAL_FAILURE(moveOne(store, kButtonsKey, 0));
        store.writeIfDue(now, false);
    }
    EXPECT_LE(m_writes, 7) << "at most one per 100 ms";
    ASSERT_NO_FATAL_FAILURE(moveOne(store, kRimKey, 0, 0.02));
    EXPECT_TRUE(store.pending());
    store.flush();
    EXPECT_FALSE(store.pending());
    cfg::RigConfig got = fileConfig();
    EXPECT_NEAR(0.5, byKey(got, kButtonsKey)->positionM[0], 1e-9);
    EXPECT_NEAR(0.02, byKey(got, kRimKey)->positionM[0], 1e-9);
}
