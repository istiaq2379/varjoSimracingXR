// UT-09 and UT-10 MaskCalibration (M8; SR-14, IF-06), written from MaskCalibration.h and the
// tests' rows in docs/v-model/phase-2.md: lining up rig.json's masks by keys, by pinching and
// by the handles, with the wheel turned; what is saved; and the key map of input.json. Real
// files in a temporary folder.

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "MaskCalibration.h"
#include "RigKinematics.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace fs = std::filesystem;
namespace cfg = srxr::config;
namespace det = srxr::detection;
using namespace srxr::frontend::calibration;
using srxr::frontend::rigmask::RigMaskStore;
using A = cfg::BenchAction;
using det::Vec3;

namespace
{
constexpr float kQuarter = 1.57079633f;

cfg::BenchConfig shippedBench()
{
    return cfg::benchConfig(cfg::InputConfig{});
}

// The built-in rig, its rim and button box on, with a spoke that turns with the wheel.
cfg::RigConfig rigWithSpoke()
{
    cfg::RigConfig c;
    std::string error;
    EXPECT_TRUE(cfg::rigFromJson(cfg::json::parse(cfg::embeddedDefault("rig.json")).value, c, error)) << error;
    cfg::DeviceConfig& wheel = c.rigs[0].wheels[0];
    wheel.masks[0].enabled = true;
    c.rigs[0].buttonBoxes[0].masks[0].enabled = true;
    c.rigs[0].activeButtonBox = c.rigs[0].buttonBoxes[0].id;
    cfg::MaskConfig spoke;
    spoke.id = "spoke";
    spoke.enabled = true;
    spoke.positionM = wheel.masks[0].positionM;
    spoke.positionM[0] += 0.08;
    spoke.rotationDeg = wheel.masks[0].rotationDeg;
    spoke.sizeM = {0.08, 0.02, 0.02};
    spoke.turnsWithWheel = true;
    wheel.masks.push_back(spoke);
    return c;
}

class MaskCalibrationTest : public ::testing::Test
{
protected:
    fs::path folder;
    std::vector<std::string> said;
    std::unique_ptr<RigMaskStore> store;
    std::unique_ptr<MaskCalibration> bench;
    MaskCalibration::Hands hands;
    float wheel = 0.0f;
    std::int64_t now = 1000;

    void SetUp() override
    {
        const ::testing::TestInfo* info = ::testing::UnitTest::GetInstance()->current_test_info();
        folder = fs::temp_directory_path() / (std::string("srxr_ut09_") + info->name());
        fs::remove_all(folder);
        fs::create_directories(folder);
        write(rigWithSpoke());
        open();
    }
    void TearDown() override
    {
        bench.reset();
        store.reset();
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    void open()
    {
        store = std::make_unique<RigMaskStore>(folder / "rig.json", srxr::frontend::rigmask::embeddedRigLimits().limits, 100, srxr::frontend::ReplaceFileFn{});
        bench = std::make_unique<MaskCalibration>(*store, shippedBench(), [this](const std::string& line) { said.push_back(line); });
        bench->start();
    }
    void write(const cfg::RigConfig& c) { std::ofstream(folder / "rig.json", std::ios::binary) << cfg::rigToJson(c); }
    cfg::RigConfig saved() const
    {
        std::ifstream in(folder / "rig.json", std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        cfg::RigConfig c;
        std::string error;
        EXPECT_TRUE(cfg::rigFromJson(cfg::json::parse(text.str()).value, c, error)) << error;
        return c;
    }
    const cfg::MaskConfig& selected() const { return *store->editor().selectedMask(); }
    void select(const std::string& id)
    {
        for (int i = 0; i < 10 && selected().id != id; ++i) bench->act(A::NextMask);
        ASSERT_EQ(id, selected().id);
    }
    void frame()
    {
        now += 11;
        bench->update(hands, wheel, now);
        for (MaskCalibration::Hand& h : hands) h.pinchStarted = h.fistStarted = false;
    }
    void pinch(std::size_t hand, Vec3 at)
    {
        hands[hand].pinching = hands[hand].pinchStarted = true;
        hands[hand].pinchInRig = at;
        frame();
    }
    void moveHand(std::size_t hand, Vec3 to)
    {
        hands[hand].pinchInRig = to;
        frame();
    }
    void open(std::size_t hand)
    {
        hands[hand].pinching = false;
        frame();
    }
    det::Torus rim() const
    {
        for (const cfg::ActiveMask& m : bench->view().masks.masks) {
            if (m.shape == cfg::MaskShape::Torus) return m.torus;
        }
        ADD_FAILURE() << "no rim";
        return {};
    }
};

void expectNear(const std::array<double, 3>& a, const std::array<double, 3>& b, double within = 2e-4)
{
    for (std::size_t i = 0; i < 3; ++i) EXPECT_NEAR(a[i], b[i], within) << i;
}
}  // namespace

// ---- UT-09: hands ---------------------------------------------------------------------------

TEST_F(MaskCalibrationTest, UT09_ARimPointIsGrabbedWithTheWheelTurned)
{
    select("test_box");
    bench->act(A::ShowCabin);  // the big box is around the wheel
    wheel = kQuarter;
    const det::Torus ring = rim();
    const Vec3 point = det::transformPoint(ring.pose, {0.0f, 0.0f, -ring.majorRadius});  // the top; the spoke is at the bottom now
    pinch(1, point);
    EXPECT_TRUE(bench->holding());
    EXPECT_EQ("rim", selected().id);
    const std::array<double, 3> from = selected().positionM;
    moveHand(1, point + Vec3{0.02f, -0.01f, 0.03f});
    expectNear({from[0] + 0.02, from[1] - 0.01, from[2] + 0.03}, selected().positionM);
    open(1);
    EXPECT_FALSE(bench->holding());
    frame();
    EXPECT_TRUE(saved() == store->editor().config()) << "saved by itself";
}

TEST_F(MaskCalibrationTest, UT09_ATurningMaskIsGrabbedWhereItIsDrawnAndMovesWithTheHand)
{
    bench->act(A::ShowCabin);
    wheel = kQuarter;
    frame();
    const det::WheelHub hub = *bench->view().masks.hub;
    const det::Pose turn = det::wheelTurn(hub, wheel);
    const std::array<double, 3> from = rigWithSpoke().rigs[0].wheels[0].masks[1].positionM;
    const Vec3 straight{static_cast<float>(from[0]), static_cast<float>(from[1]), static_cast<float>(from[2])};
    pinch(0, straight);
    EXPECT_FALSE(bench->holding() && selected().id == "spoke") << "it isn't there now";
    open(0);
    const Vec3 drawn = det::transformPoint(turn, straight);
    pinch(0, drawn);
    ASSERT_TRUE(bench->holding());
    ASSERT_EQ("spoke", selected().id);
    const Vec3 by{0.0f, 0.03f, 0.01f};
    moveHand(0, drawn + by);
    const cfg::ActiveMasks& masks = bench->view().masks;
    const Vec3 now3 = det::transformPoint(turn, masks.masks[static_cast<std::size_t>(bench->view().selected)].box.pose.position);
    EXPECT_LE(det::length(now3 - (drawn + by)), 3e-4f) << "drawn under the hand";
}

TEST_F(MaskCalibrationTest, UT09_AHandleMovesAlongItsOwnDirectionOnly)
{
    select("buttons");
    const std::array<double, 3> from = selected().positionM;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        SCOPED_TRACE(axis);
        const std::array<double, 3> before = selected().positionM;
        const Vec3 handle = bench->handles().at(axis);
        pinch(1, handle + Vec3{0.005f, 0.005f, 0.005f});
        ASSERT_EQ(static_cast<int>(axis), bench->heldHandle());
        moveHand(1, handle + Vec3{0.045f, 0.045f, 0.045f});
        std::array<double, 3> want = before;
        want[axis] += 0.04;
        expectNear(want, selected().positionM);
        open(1);
    }
    expectNear({from[0] + 0.04, from[1] + 0.04, from[2] + 0.04}, selected().positionM);
}

TEST_F(MaskCalibrationTest, UT09_HandlesTurnAndResize)
{
    select("buttons");
    bench->act(A::Turn);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        SCOPED_TRACE(axis);
        const cfg::ActiveMask before = bench->view().masks.masks[static_cast<std::size_t>(bench->view().selected)];
        const Vec3 handle = bench->handles().at(axis), middle = before.box.pose.position;
        const Vec3 about{axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f};
        const det::Quat by = det::fromAxisAngle(about, 0.5f);
        pinch(1, handle);
        ASSERT_EQ(static_cast<int>(axis), bench->heldHandle());
        moveHand(1, middle + det::rotate(by, handle - middle));
        const cfg::ActiveMask after = bench->view().masks.masks[static_cast<std::size_t>(bench->view().selected)];
        for (const Vec3 v : {Vec3{1, 0, 0}, Vec3{0, 1, 0}}) {
            EXPECT_LE(det::length(det::rotate(after.box.pose.orientation, v) - det::rotate(by, det::rotate(before.box.pose.orientation, v))), 1e-3f);
        }
        EXPECT_LE(det::length(after.box.pose.position - middle), 1e-6f);
        open(1);
    }
    bench->act(A::Size);
    const std::array<double, 3> size = selected().sizeM;
    const cfg::ActiveMask mask = bench->view().masks.masks[static_cast<std::size_t>(bench->view().selected)];
    const Vec3 depth = det::rotate(mask.box.pose.orientation, {0, 0, 1});
    const Vec3 handle = bench->handles().at(2);
    pinch(1, handle);
    moveHand(1, handle + depth * 0.02f);
    expectNear({size[0], size[1], size[2] + 0.04}, selected().sizeM);
    moveHand(1, handle - depth * 5.0f);
    EXPECT_GT(selected().sizeM[2], 0.0);
}

TEST_F(MaskCalibrationTest, UT09_BothHandsResizeAndAFistPutsItBack)
{
    bench->act(A::ShowCabin);
    const det::Torus ring = rim();
    const Vec3 left = det::transformPoint(ring.pose, {-ring.majorRadius, 0, 0}), right = det::transformPoint(ring.pose, {ring.majorRadius, 0, 0});
    const cfg::RigConfig before = store->editor().config();
    pinch(1, right);
    pinch(0, left);
    moveHand(0, left - Vec3{2 * ring.majorRadius * 0.1f, 0, 0});
    EXPECT_NEAR(before.rigs[0].wheels[0].masks[0].majorRadiusM * 1.1, selected().majorRadiusM, 2e-4);
    EXPECT_NEAR(before.rigs[0].wheels[0].masks[0].minorRadiusM * 1.1, selected().minorRadiusM, 2e-4);
    open(0);
    frame();
    EXPECT_NEAR(before.rigs[0].wheels[0].masks[0].majorRadiusM * 1.1, selected().majorRadiusM, 2e-4) << "stays when one hand lets go";
    hands[0].fistStarted = true;
    frame();
    EXPECT_FALSE(bench->holding());
    EXPECT_TRUE(store->editor().config() == before);
    for (int i = 0; i < 30; ++i) frame();
    EXPECT_TRUE(saved() == before);
}

TEST_F(MaskCalibrationTest, UT09_NothingIsGrabbedInTheAirInAHiddenMaskOrWithHandsOff)
{
    pinch(1, {3, 3, 3});
    EXPECT_FALSE(bench->holding());
    open(1);
    const det::Torus ring = rim();
    const Vec3 point = det::transformPoint(ring.pose, {0.0f, 0.0f, ring.majorRadius});
    bench->act(A::ShowCabin);
    bench->act(A::ShowWheel);
    pinch(1, point);
    EXPECT_FALSE(bench->holding());
    open(1);
    bench->act(A::ShowWheel);
    bench->act(A::Hands);
    pinch(1, point);
    EXPECT_FALSE(bench->holding());
    open(1);
    bench->act(A::Hands);
    pinch(1, point);
    EXPECT_TRUE(bench->holding());
    bench->act(A::MaskOnOff);
    EXPECT_FALSE(bench->holding()) << "a mask that is off doesn't follow the hand";
}

TEST_F(MaskCalibrationTest, UT09_TheDistanceIsToTheSurface)
{
    cfg::ActiveMask m;
    m.shape = cfg::MaskShape::Box;
    m.box.halfExtents = {0.5f, 0.4f, 0.3f};
    EXPECT_NEAR(0.3f, surfaceDistance(m, {0, 0, 0}), 1e-6f);
    EXPECT_NEAR(0.1f, surfaceDistance(m, {0.6f, 0, 0}), 1e-6f);
    EXPECT_NEAR(0.05f, surfaceDistance(m, {0.53f, 0.44f, 0}), 1e-6f);
    m.shape = cfg::MaskShape::Cylinder;
    m.cylinder.radius = 0.2f;
    m.cylinder.halfHeight = 0.1f;
    EXPECT_NEAR(0.1f, surfaceDistance(m, {0, 0, 0}), 1e-6f);
    EXPECT_NEAR(0.05f, surfaceDistance(m, {0, 0.14f, 0.23f}), 1e-6f);
    EXPECT_NEAR(0.03f, surfaceDistance(m, {0.1f, 0.13f, 0}), 1e-6f);
    EXPECT_NEAR(0.02f, surfaceDistance(m, {0.18f, 0, 0}), 1e-6f);
}

// ---- Keys --------------------------------------------------------------------------------------

TEST_F(MaskCalibrationTest, UT09_KeysMoveTurnAndResizeByAStep)
{
    select("buttons");
    const cfg::MaskConfig before = selected();
    const cfg::BenchConfig b = shippedBench();
    bench->act(A::AxisZ);
    bench->act(A::More);
    bench->act(A::More);
    bench->act(A::Finer);
    bench->act(A::Less);
    EXPECT_NEAR(before.positionM[2] + 1.5 * b.moveStepM, selected().positionM[2], 1e-6);
    bench->act(A::Coarser);
    bench->act(A::Turn);
    bench->act(A::AxisY);
    bench->act(A::More);
    EXPECT_NEAR(before.rotationDeg[0] + b.turnStepDeg, selected().rotationDeg[0], 1e-9) << "up/down turns yaw";
    bench->act(A::Size);
    bench->act(A::AxisX);
    bench->act(A::Less);
    EXPECT_NEAR(before.sizeM[0] - 2 * b.moveStepM, selected().sizeM[0], 1e-6);
    bench->act(A::MaskOnOff);
    EXPECT_NE(before.enabled, selected().enabled);
    frame();
    EXPECT_TRUE(saved() == store->editor().config());
    EXPECT_EQ("Saved.", said.back());
}

TEST_F(MaskCalibrationTest, UT09_OnlyAWheelsMaskTurnsWithIt)
{
    select("buttons");
    bench->act(A::WithWheel);
    EXPECT_FALSE(selected().turnsWithWheel);
    select("spoke");
    bench->act(A::WithWheel);
    EXPECT_FALSE(selected().turnsWithWheel);
}

TEST_F(MaskCalibrationTest, UT09_AChangeMadeElsewhereIsKept)
{
    cfg::RigConfig other = rigWithSpoke();
    other.rigs[0].masks[0].positionM[0] = 0.3;
    write(other);
    now += 1000;
    frame();
    EXPECT_TRUE(store->editor().config() == other) << "picked up";
    // At the same time as a change here: the file wins, and the person is told.
    other.rigs[0].masks[0].positionM[0] = 0.4;
    write(other);
    bench->act(A::More);
    frame();
    EXPECT_TRUE(store->editor().config() == other);
    EXPECT_TRUE(saved() == other);
    EXPECT_NE(std::string::npos, said.back().find("outside")) << said.back();
    bench->act(A::More);
    frame();
    EXPECT_TRUE(saved() == store->editor().config()) << "and editing goes on";
    EXPECT_FALSE(saved() == other);
}

TEST_F(MaskCalibrationTest, UT09_ABrokenFileIsLeftAlone)
{
    std::ofstream(folder / "rig.json", std::ios::binary) << "{ not json";
    open();
    EXPECT_TRUE(bench->view().masks.masks.empty());
    EXPECT_TRUE(bench->handles().empty());
    for (std::size_t i = 0; i < cfg::kBenchActions; ++i) bench->act(static_cast<A>(i));
    pinch(1, {0, -0.3f, -0.45f});
    bench->flush();
    std::ifstream in(folder / "rig.json");
    std::string text;
    std::getline(in, text);
    EXPECT_EQ("{ not json", text);
}

// ---- UT-10: the key map ------------------------------------------------------------------------

TEST(BenchKeys, UT10_NoShippedKeyDoesTwoThings)
{
    const cfg::BenchConfig b = shippedBench();
    const std::set<char> keys(b.keys.begin(), b.keys.end());
    EXPECT_EQ(cfg::kBenchActions, keys.size());
    EXPECT_EQ(0u, keys.count('\0'));
    for (std::size_t i = 0; i < cfg::kBenchActions; ++i) EXPECT_EQ(static_cast<A>(i), cfg::benchAction(b, b.keys[i]));
    EXPECT_EQ(A::More, cfg::benchAction(b, '='));
    EXPECT_EQ(A::Less, cfg::benchAction(b, '_'));
    EXPECT_EQ(A::Move, cfg::benchAction(b, 'G'));
    EXPECT_FALSE(cfg::benchAction(b, '\0').has_value());
    EXPECT_FALSE(cfg::benchAction(b, '9').has_value());
}

TEST(BenchKeys, UT10_AKeyForTwoActionsIsRefusedWithBothNamed)
{
    const std::string shipped(cfg::embeddedDefault("input.json"));
    const auto refused = [&](const std::string& from, const std::string& to) {
        std::string text = shipped;
        const std::size_t at = text.find(from);
        EXPECT_NE(std::string::npos, at) << from;
        text.replace(at, from.size(), to);
        cfg::ConfigLoader loader{fs::path()};
        std::string error;
        EXPECT_TRUE(cfg::registerInputFile(loader, error)) << error;
        const cfg::LoadResult r = loader.check("input.json", text);
        EXPECT_FALSE(r.accepted) << to;
        return r.error;
    };
    const std::string twice = refused("\"axis_x\": \"x\"", "\"axis_x\": \"G\"");
    EXPECT_NE(std::string::npos, twice.find("/bench/keys/axis_x")) << twice;
    EXPECT_NE(std::string::npos, twice.find("/bench/keys/move")) << twice;
    EXPECT_NE(std::string::npos, refused("\"less\": \"-\"", "\"less\": \"=\"").find("/bench/keys/less")) << "= is the + key";
    EXPECT_NE(std::string::npos, refused("\"less\": \"-\"", "\"less\": \"f12\"").find("/bench/keys/less"));
    EXPECT_NE(std::string::npos, refused("\"less\": \"-\",", "").find("less"));
    EXPECT_NE(std::string::npos, refused("\"move_step_m\": 0.005", "\"move_step_m\": 0").find("/bench/move_step_m"));
}

TEST(BenchKeys, UT10_AFileWithoutTheSectionGetsTheBuiltInKeysAndItIsKeptWhenSaved)
{
    cfg::InputConfig old;
    old.pollMs = 2;
    cfg::InputConfig again;
    std::string error;
    ASSERT_TRUE(cfg::inputFromJson(cfg::json::parse(cfg::inputToJson(old)).value, again, error)) << error;
    EXPECT_FALSE(again.bench.has_value());
    EXPECT_TRUE(cfg::benchConfig(again) == shippedBench());
    old.bench = shippedBench();
    old.bench->keys[static_cast<std::size_t>(A::NextMask)] = ' ';
    old.bench->keys[static_cast<std::size_t>(A::Help)] = '\r';
    old.bench->moveStepM = 0.002;
    ASSERT_TRUE(cfg::inputFromJson(cfg::json::parse(cfg::inputToJson(old)).value, again, error)) << error;
    EXPECT_TRUE(again == old);
}
