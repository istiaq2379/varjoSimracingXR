// UT-01 and UT-18: calibration.json, the outline of rig.json, and a rim fit put into both
// files (M6; SR-02, SR-10, SR-14, IF-06).
//
// Written from docs/plan/m6-m7-wheel.md (D2), schemas/calibration.schema.json and
// RimCalibration.h; not from RimCalibration.cpp.

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <string>

#include "ConfigLoader.h"
#include "ConfigTestSupport.hpp"
#include "EmbeddedConfig.h"
#include "JsonValue.h"
#include "MaskGeometry.h"
#include "RigConfig.h"
#include "RimCalibration.h"

namespace cfg = srxr::config;
namespace det = srxr::detection;
namespace json = srxr::config::json;
using srxr_config_test::FakeDisk;
using srxr_config_test::replaceOnce;

namespace
{
std::string shippedCalibration() { return srxr_config_test::readRepoFile("config/calibration.json"); }

cfg::RigConfig shippedRig()
{
    cfg::RigConfig rig;
    std::string error;
    const json::ParseResult parsed = json::parse(srxr_config_test::shippedRigJson());
    EXPECT_TRUE(parsed.ok && cfg::rigFromJson(parsed.value, rig, error)) << error;
    return rig;
}

cfg::CalibrationConfig shippedCalibrationConfig()
{
    cfg::CalibrationConfig calibration;
    std::string error;
    const json::ParseResult parsed = json::parse(shippedCalibration());
    EXPECT_TRUE(parsed.ok && cfg::calibrationFromJson(parsed.value, calibration, error)) << error;
    return calibration;
}

cfg::WheelRecord record(const std::string& rig, const std::string& wheel)
{
    cfg::WheelRecord r;
    r.rig = rig;
    r.wheel = wheel;
    r.mask = "rim";
    r.hubCenterM = {0.01, -0.3, -0.46};
    r.hubAxis = {0.0, -0.342, -0.94};
    r.rimRadiusM = 0.15;
    r.rmsM = 0.002;
    r.maxErrorM = 0.004;
    r.points = 12;
    return r;
}

det::RimFit fitOf(det::Vec3 center, det::Vec3 axis, float radius)
{
    det::RimFit fit;
    fit.center = center;
    fit.axis = axis * (1.0f / det::length(axis));
    fit.radiusM = radius;
    fit.rmsM = 0.0021234;
    fit.maxErrorM = 0.0043219;
    fit.points = 14;
    fit.arcDeg = 300.0;
    return fit;
}

cfg::LoadResult checkCalibration(const std::string& text)
{
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder());
    std::string error;
    EXPECT_TRUE(cfg::registerCalibrationFile(loader, error)) << error;
    return loader.check("calibration.json", text);
}

double angleDeg(det::Vec3 a, det::Vec3 b)
{
    return std::atan2(det::length(det::cross(a, b)), det::dot(a, b)) * 180.0 / 3.14159265358979323846;
}

TEST(RimCalibrationFile, UT18_EmbeddedCopiesAreTheFilesInTheRepository)
{
    EXPECT_TRUE(cfg::embeddedSchema("calibration.json") == srxr_config_test::readRepoFileRaw("schemas/calibration.schema.json"));
    EXPECT_TRUE(cfg::embeddedDefault("calibration.json") == srxr_config_test::readRepoFileRaw("config/calibration.json"));
}

TEST(RimCalibrationFile, UT18_MissingFileGivesTheShippedDefault)
{
    FakeDisk disk;
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder(), disk.reader());
    const cfg::CalibrationLoad load = cfg::loadCalibration(loader);
    ASSERT_TRUE(load.ok) << load.load.error;
    EXPECT_EQ(cfg::Source::BuiltInDefault, load.load.source);
    EXPECT_TRUE(load.config.wheels.empty());

    const det::RimFitLimits limits = cfg::rimFitLimits(load.config.capture);
    EXPECT_EQ(8u, limits.minPoints);
    EXPECT_EQ(0.006, limits.maxRmsM);
    EXPECT_EQ(0.1, limits.minRadiusM);
    EXPECT_EQ(0.25, limits.maxRadiusM);
    EXPECT_EQ(200.0, limits.minArcDeg);
    const det::RimSamplerSettings sampler = cfg::rimSamplerSettings(load.config.capture);
    EXPECT_FLOAT_EQ(0.6f, sampler.holdSeconds);
    EXPECT_FLOAT_EQ(0.006f, sampler.holdRadiusM);
    EXPECT_FLOAT_EQ(0.04f, sampler.minSpacingM);
    EXPECT_EQ(48u, sampler.maxPoints);
}

TEST(RimCalibrationFile, UT01_SavedAndLoadedWithoutLoss)
{
    cfg::CalibrationConfig config = shippedCalibrationConfig();
    config.capture.holdS = 0.123456789;
    config.capture.maxPoints = 31;
    config.wheels = {record("rig_a", "wheel_1"), record("rig_a", "wheel_2"), record("rig_b", "wheel_1")};
    config.wheels[1].hubCenterM = {0.1 + 0.2, -1.0 / 3.0, -0.46};

    const std::string text = cfg::calibrationToJson(config);
    const cfg::LoadResult checked = checkCalibration(text);
    ASSERT_TRUE(checked.accepted) << checked.error;
    cfg::CalibrationConfig again;
    std::string error;
    ASSERT_TRUE(cfg::calibrationFromJson(*checked.config, again, error)) << error;
    EXPECT_TRUE(again == config) << text;
    EXPECT_EQ(text, cfg::calibrationToJson(again));
    ASSERT_NE(nullptr, again.find("rig_b", "wheel_1"));
    EXPECT_EQ(nullptr, again.find("rig_b", "wheel_2"));

    cfg::CalibrationConfig other = config;
    other.wheels[2].maxErrorM = 0.005;
    EXPECT_FALSE(other == config);
    other = config;
    other.capture.minArcDeg = 201.0;
    EXPECT_FALSE(other == config);
}

TEST(RimCalibrationFile, UT18_BadFilesAreRefusedWithTheFieldNamed)
{
    cfg::CalibrationConfig twoWheels = shippedCalibrationConfig();
    twoWheels.wheels = {record("rig_a", "wheel_1"), record("rig_a", "wheel_1")};
    cfg::CalibrationConfig longAxis = shippedCalibrationConfig();
    longAxis.wheels = {record("rig_a", "wheel_1")};
    longAxis.wheels[0].hubAxis = {0.5, 0.0, -1.0};
    const std::string good = shippedCalibration();
    ASSERT_TRUE(checkCalibration(good).accepted);
    const struct {
        std::string text;
        const char* names;
    } cases[] = {
        {replaceOnce(good, "\"version\": 1", "\"version\": 2"), "/version"},
        {replaceOnce(good, "\"hold_s\": 0.6", "\"hold_s\": 0"), "/capture/hold_s"},
        {replaceOnce(good, "\"hold_s\": 0.6,", ""), "/capture/hold_s"},
        {replaceOnce(good, "\"max_points\": 48", "\"max_points\": 7"), "/capture/min_points"},
        {replaceOnce(good, "\"min_radius_m\": 0.1", "\"min_radius_m\": 0.25"), "/capture/min_radius_m"},
        {replaceOnce(good, "\"wheels\": []", "\"wheels\": [], \"weels\": []"), "/weels"},
        {cfg::calibrationToJson(twoWheels), "/wheels/1/wheel"},
        {cfg::calibrationToJson(longAxis), "/wheels/0/hub_axis"},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.names);
        const cfg::LoadResult result = checkCalibration(c.text);
        EXPECT_FALSE(result.accepted);
        EXPECT_NE(std::string::npos, result.error.find(std::string("calibration.json: ") + c.names + " (line")) << result.error;
    }
}

TEST(RigOutline, UT01_OutlineIsOptionalAndSurvivesSaving)
{
    cfg::RigConfig rig = shippedRig();
    EXPECT_FALSE(rig.rigs[0].outline.has_value());
    EXPECT_EQ(std::string::npos, cfg::rigToJson(rig).find("outline")) << "not written when the file had none";
    cfg::ActiveMasks active = cfg::activeMasks(rig);
    EXPECT_EQ(0.004, active.outline.widthM);
    EXPECT_EQ((std::array<double, 3>{0.1, 1.0, 0.4}), active.outline.color);

    const cfg::RigConfig without = rig;
    rig.rigs[0].outline = cfg::OutlineConfig{0.007, {1.0, 0.25, 0.0}};
    EXPECT_TRUE(rig != without);
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder());
    std::string error;
    ASSERT_TRUE(cfg::registerRigFile(loader, error)) << error;
    const cfg::LoadResult checked = loader.check("rig.json", cfg::rigToJson(rig));
    ASSERT_TRUE(checked.accepted) << checked.error;
    cfg::RigConfig again;
    ASSERT_TRUE(cfg::rigFromJson(*checked.config, again, error)) << error;
    EXPECT_TRUE(again == rig);
    active = cfg::activeMasks(again);
    EXPECT_EQ(0.007, active.outline.widthM);

    rig.rigs[0].outline->color[1] = 1.5;
    EXPECT_NE(std::string::npos, loader.check("rig.json", cfg::rigToJson(rig)).error.find("/rigs/0/outline/color/1"));
    rig.rigs[0].outline = cfg::OutlineConfig{0.0, {1.0, 0.25, 0.0}};
    EXPECT_NE(std::string::npos, loader.check("rig.json", cfg::rigToJson(rig)).error.find("/rigs/0/outline/width_m"));
}

TEST(RigHands, UT01_HandsAreOptionalAndSurviveSaving)
{
    cfg::RigConfig rig = shippedRig();
    EXPECT_FALSE(rig.rigs[0].hands.has_value());
    EXPECT_EQ(std::string::npos, cfg::rigToJson(rig).find("hands")) << "not written when the file had none";
    EXPECT_TRUE(cfg::activeMasks(rig).hands == cfg::HandsConfig{});

    const cfg::RigConfig without = rig;
    rig.rigs[0].hands = cfg::HandsConfig{0.02, 0.0, 1, 0.5, 0.08, 2.0, 40.0, 6.0, 0.1, 1.5, 0.7};
    EXPECT_TRUE(rig != without);
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder());
    std::string error;
    ASSERT_TRUE(cfg::registerRigFile(loader, error)) << error;
    const cfg::LoadResult checked = loader.check("rig.json", cfg::rigToJson(rig));
    ASSERT_TRUE(checked.accepted) << checked.error;
    cfg::RigConfig again;
    ASSERT_TRUE(cfg::rigFromJson(*checked.config, again, error)) << error;
    EXPECT_TRUE(again == rig);
    EXPECT_TRUE(cfg::activeMasks(again).hands == *rig.rigs[0].hands);

    // A file from before M12 has none of the last three.
    std::string older = cfg::rigToJson(rig);
    const size_t from = older.find(",", older.find("\"speed_cutoff_hz\"")), to = older.find("}", from);
    older.erase(from, to - from);
    ASSERT_EQ(std::string::npos, older.find("still_margin_m"));
    const cfg::LoadResult before = loader.check("rig.json", older);
    ASSERT_TRUE(before.accepted) << before.error;
    ASSERT_TRUE(cfg::rigFromJson(*before.config, again, error)) << error;
    EXPECT_EQ(6.0, again.rigs[0].hands->speedCutoffHz);
    EXPECT_EQ(cfg::HandsConfig{}.stillMarginM, again.rigs[0].hands->stillMarginM);

    rig.rigs[0].hands->steps = 4;  // more than the layer has room for
    EXPECT_NE(std::string::npos, loader.check("rig.json", cfg::rigToJson(rig)).error.find("/rigs/0/hands/steps"));
}

// The layer's torus, made from the saved rig.json, is the fitted circle.
TEST(ApplyRimFit, UT01_TheSavedRimMaskIsTheFittedCircle)
{
    for (const det::Vec3 axis : {det::Vec3{0.03f, -0.34f, -0.94f}, det::Vec3{-0.2f, 0.1f, -0.97f}, det::Vec3{0, 0, -1}, det::Vec3{0, -1, 0},
             det::Vec3{0.05f, -0.9f, -0.1f}}) {
        SCOPED_TRACE(testing::Message() << axis.x << ", " << axis.y << ", " << axis.z);
        cfg::RigConfig rig = shippedRig();
        cfg::CalibrationConfig calibration = shippedCalibrationConfig();
        const det::RimFit fit = fitOf({0.0123f, -0.3178f, -0.4612f}, axis, 0.1552f);
        std::string error;
        ASSERT_TRUE(cfg::applyRimFit(rig, calibration, fit, error)) << error;

        const cfg::ActiveMasks active = cfg::activeMasks(rig);
        ASSERT_EQ(2u, active.masks.size()) << "the test box and the rim, now switched on";
        const det::Torus& torus = active.masks[1].torus;
        EXPECT_LE(det::length(torus.pose.position - fit.center), 2e-5f);
        EXPECT_LE(angleDeg(det::rotate(torus.pose.orientation, {0, 1, 0}), -fit.axis), 0.02);
        EXPECT_NEAR(torus.majorRadius, fit.radiusM, 1e-5);
        EXPECT_NEAR(torus.minorRadius, 0.03f, 1e-6f) << "the grip and margin of the file stay";

        const cfg::WheelRecord* saved = calibration.find("rig_a", "wheel_1");
        ASSERT_NE(nullptr, saved);
        EXPECT_EQ("rim", saved->mask);
        EXPECT_EQ(rig.rigs[0].wheels[0].masks[0].positionM, saved->hubCenterM);
        EXPECT_NEAR(saved->hubAxis[1], fit.axis.y, 1e-6);
        EXPECT_EQ(0.00212, saved->rmsM);
        EXPECT_EQ(0.00432, saved->maxErrorM);
        EXPECT_EQ(14, saved->points);
    }
}

TEST(ApplyRimFit, UT01_OnlyTheActiveWheelsRimChanges)
{
    cfg::RigConfig rig = shippedRig();
    cfg::DeviceConfig second = rig.rigs[0].wheels[0];
    second.id = "wheel_2";
    rig.rigs[0].wheels.push_back(second);
    rig.rigs[0].activeWheel = "wheel_2";
    cfg::CalibrationConfig calibration = shippedCalibrationConfig();
    calibration.wheels = {record("rig_a", "wheel_2"), record("rig_a", "wheel_1")};
    const cfg::RigConfig before = rig;
    std::string error;
    ASSERT_TRUE(cfg::applyRimFit(rig, calibration, fitOf({0, -0.3f, -0.5f}, {0, 0, -1}, 0.16f), error)) << error;

    ASSERT_EQ(2u, calibration.wheels.size()) << "the wheel's entry is replaced, not added";
    EXPECT_EQ(0.16, calibration.wheels[0].rimRadiusM);
    EXPECT_TRUE(calibration.wheels[1] == record("rig_a", "wheel_1"));
    EXPECT_TRUE(rig.rigs[0].masks == before.rigs[0].masks);
    EXPECT_TRUE(rig.rigs[0].wheels[0] == before.rigs[0].wheels[0]);
    cfg::MaskConfig expected = before.rigs[0].wheels[1].masks[0];
    expected.enabled = true;
    expected.positionM = {0.0, -0.3, -0.5};
    expected.rotationDeg = {0.0, 90.0, 0.0};
    expected.majorRadiusM = 0.16;
    EXPECT_TRUE(rig.rigs[0].wheels[1].masks[0] == expected) << cfg::rigToJson(rig);
}

TEST(ApplyFoundPart, UT01_ThePartGoesIntoTheFittedDevicesMask)
{
    cfg::RigConfig rig = shippedRig();
    const cfg::RigConfig before = rig;
    std::string error;
    det::Torus ring;
    ring.pose = {det::fromAxisAngle({1, 0, 0}, 1.2f), {0.01f, -0.31f, -0.52f}};
    ring.majorRadius = 0.14f;
    ring.minorRadius = 0.017f;
    ASSERT_TRUE(cfg::applyFoundRing(rig, ring, error)) << error;
    cfg::MaskConfig rim = before.rigs[0].wheels[0].masks[0];
    const cfg::MaskConfig& saved = rig.rigs[0].wheels[0].masks[0];
    EXPECT_TRUE(saved.enabled);
    EXPECT_EQ(0.14, saved.majorRadiusM);
    EXPECT_EQ(0.017, saved.minorRadiusM);
    EXPECT_EQ(rim.marginM, saved.marginM) << "the rest of the mask stays";
    EXPECT_TRUE(rig.rigs[0].masks == before.rigs[0].masks);

    // A box for each kind of device; the layer gets it where it was found.
    for (const cfg::MaskOwner owner : {cfg::MaskOwner::Wheel, cfg::MaskOwner::ButtonBox}) {
        rig = before;
        if (owner == cfg::MaskOwner::ButtonBox) {
            ASSERT_FALSE(rig.rigs[0].buttonBoxes.empty());
            rig.rigs[0].activeButtonBox = rig.rigs[0].buttonBoxes[0].id;
        }
        det::Box box;
        box.pose = {det::fromAxisAngle({0, 1, 0}, 0.4f), {0.3f, -0.2f, -0.4f}};
        box.halfExtents = {0.11f, 0.07f, 0.03f};
        ASSERT_TRUE(cfg::applyFoundBox(rig, owner, box, error)) << error;
        int found = 0;
        for (const cfg::ActiveMask& mask : cfg::activeMasks(rig).masks) {
            if (mask.owner != owner || mask.shape != cfg::MaskShape::Box) continue;
            ++found;
            EXPECT_LE(det::length(mask.box.pose.position - box.pose.position), 2e-5f);
            EXPECT_LE(angleDeg(det::rotate(mask.box.pose.orientation, {0, 0, 1}), det::rotate(box.pose.orientation, {0, 0, 1})), 0.02);
            EXPECT_GE(mask.box.halfExtents.x, 0.11f - 1e-5f);
        }
        EXPECT_EQ(1, found);
    }

    // Nothing fitted, or sizes rig.json refuses: unchanged.
    rig = before;
    rig.rigs[0].activeButtonBox.reset();
    const cfg::RigConfig none = rig;
    EXPECT_FALSE(cfg::applyFoundBox(rig, cfg::MaskOwner::ButtonBox, det::Box{}, error));
    EXPECT_NE(std::string::npos, error.find("button box"));
    ring.majorRadius = 90.0f;
    EXPECT_FALSE(cfg::applyFoundRing(rig, ring, error));
    EXPECT_FALSE(error.empty());
    EXPECT_TRUE(rig == none);
}

TEST(ApplyRimFit, UT01_SizesFromAPictureLeaveThePlaceAlone)
{
    cfg::RigConfig rig = shippedRig();
    const cfg::RigConfig before = rig;
    std::string error;
    ASSERT_TRUE(cfg::applyWheelWidth(rig, 0.31, error)) << error;
    cfg::MaskConfig rim = before.rigs[0].wheels[0].masks[0];
    rim.enabled = true;
    rim.majorRadiusM = 0.155 - rim.minorRadiusM;  // the ring's outer edge is the wheel's
    EXPECT_NEAR(rim.majorRadiusM, rig.rigs[0].wheels[0].masks[0].majorRadiusM, 1e-5);
    rim.majorRadiusM = rig.rigs[0].wheels[0].masks[0].majorRadiusM;
    EXPECT_TRUE(rim == rig.rigs[0].wheels[0].masks[0]);

    rig = before;
    EXPECT_FALSE(cfg::applyWheelWidth(rig, 0.03, error)) << "thinner than its own ring";
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(cfg::applyWheelWidth(rig, 200.0, error));
    EXPECT_TRUE(rig == before);

    rig.rigs[0].activeButtonBox = rig.rigs[0].buttonBoxes.at(0).id;
    const cfg::RigConfig fitted = rig;
    ASSERT_TRUE(cfg::applyBoxSize(rig, cfg::MaskOwner::ButtonBox, 0.24, 0.13, error)) << error;
    const cfg::MaskConfig& box = rig.rigs[0].buttonBoxes[0].masks.at(0);
    const cfg::MaskConfig& was = fitted.rigs[0].buttonBoxes[0].masks.at(0);
    EXPECT_TRUE(box.enabled);
    EXPECT_EQ((std::array<double, 3>{0.24, 0.13, was.sizeM[2]}), box.sizeM);
    EXPECT_EQ(was.positionM, box.positionM);
    EXPECT_EQ(was.rotationDeg, box.rotationDeg);
    EXPECT_FALSE(cfg::applyBoxSize(rig, cfg::MaskOwner::ButtonBox, 0.24, 0.0, error));
}

TEST(ApplyRimFit, UT01_AWheelWithoutARimGetsOne)
{
    cfg::RigConfig rig = shippedRig();
    cfg::MaskConfig box = rig.rigs[0].masks[0];
    box.id = "rim";  // the name is taken by another shape
    rig.rigs[0].wheels[0].masks = {box};
    cfg::CalibrationConfig calibration = shippedCalibrationConfig();
    std::string error;
    ASSERT_TRUE(cfg::applyRimFit(rig, calibration, fitOf({0, -0.3f, -0.5f}, {0, 0, -1}, 0.16f), error)) << error;
    ASSERT_EQ(2u, rig.rigs[0].wheels[0].masks.size());
    const cfg::MaskConfig& made = rig.rigs[0].wheels[0].masks[1];
    EXPECT_EQ("rim_2", made.id);
    EXPECT_EQ(cfg::MaskShape::Torus, made.shape);
    EXPECT_TRUE(made.enabled);
    EXPECT_EQ(0.02, made.minorRadiusM);
    EXPECT_EQ("rim_2", calibration.wheels[0].mask);
}

TEST(ApplyRimFit, UT01_ARefusedFitChangesNothing)
{
    const cfg::CalibrationConfig calibrationBefore = shippedCalibrationConfig();
    const det::RimFit good = fitOf({0, -0.3f, -0.5f}, {0, 0, -1}, 0.16f);
    const auto refused = [&](cfg::RigConfig rig, const det::RimFit& fit, const char* says) {
        SCOPED_TRACE(says);
        const cfg::RigConfig before = rig;
        cfg::CalibrationConfig calibration = calibrationBefore;
        std::string error;
        EXPECT_FALSE(cfg::applyRimFit(rig, calibration, fit, error));
        EXPECT_NE(std::string::npos, error.find(says)) << error;
        EXPECT_TRUE(rig == before);
        EXPECT_TRUE(calibration == calibrationBefore);
    };
    cfg::RigConfig noWheel = shippedRig();
    noWheel.rigs[0].activeWheel.reset();
    refused(noWheel, good, "no active wheel");
    refused(shippedRig(), fitOf({0, -0.3f, -0.5f}, {0, 0, -1}, 0.025f), "/rigs/0/wheels/0/masks/0/minor_radius_m");
    refused(shippedRig(), fitOf({0, -0.3f, -20.0f}, {0, 0, -1}, 0.16f), "/rigs/0/wheels/0/masks/0/position_m/2");
    refused(shippedRig(), fitOf({0, std::numeric_limits<float>::quiet_NaN(), -0.5f}, {0, 0, -1}, 0.16f), "position_m");
}
}  // namespace

TEST(RigLight, UT01_TheLightIsOptionalOffAndSurvivesSaving)
{
    cfg::RigConfig rig = shippedRig();
    EXPECT_FALSE(rig.rigs[0].light.has_value());
    EXPECT_EQ(std::string::npos, cfg::rigToJson(rig).find("\"light\"")) << "not written when the file had none";
    EXPECT_FALSE(cfg::activeMasks(rig).light.enabled);

    const cfg::RigConfig without = rig;
    cfg::LightConfig light;
    light.enabled = true;
    light.strength = 0.9;
    light.darkest = 0.3;
    light.tint = 0.4;
    light.darkLevel = 0.01;
    light.brightLevel = 0.3;
    light.grey = 0.2;
    light.adaptS = 0.7;
    light.area = {{0.1, 0.15, 0.95, 0.5}};
    rig.rigs[0].light = light;
    EXPECT_TRUE(rig != without);
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder());
    std::string error;
    ASSERT_TRUE(cfg::registerRigFile(loader, error)) << error;
    const cfg::LoadResult checked = loader.check("rig.json", cfg::rigToJson(rig));
    ASSERT_TRUE(checked.accepted) << checked.error;
    cfg::RigConfig again;
    ASSERT_TRUE(cfg::rigFromJson(*checked.config, again, error)) << error;
    EXPECT_TRUE(again == rig);
    const srxr::detection::GameLightSettings used = cfg::activeMasks(again).light;
    EXPECT_TRUE(used.enabled);
    EXPECT_FLOAT_EQ(0.9f, used.strength);
    EXPECT_FLOAT_EQ(0.3f, used.darkest);
    EXPECT_FLOAT_EQ(0.4f, used.tint);
    EXPECT_FLOAT_EQ(0.01f, used.darkLevel);
    EXPECT_FLOAT_EQ(0.3f, used.brightLevel);
    EXPECT_FLOAT_EQ(0.2f, used.grey);
    EXPECT_FLOAT_EQ(0.7f, used.adaptS);
    EXPECT_FLOAT_EQ(0.95f, used.area[2]);

    const auto refused = [&](const cfg::LightConfig& bad, const char* field) {
        rig.rigs[0].light = bad;
        const cfg::LoadResult result = loader.check("rig.json", cfg::rigToJson(rig));
        EXPECT_FALSE(result.accepted) << field;
        EXPECT_NE(std::string::npos, result.error.find(std::string("/rigs/0/light/") + field)) << result.error;
    };
    cfg::LightConfig bad = light;
    bad.darkLevel = bad.brightLevel;
    refused(bad, "dark_level");
    bad = light;
    bad.area = {{0.5, 0.1, 0.5, 0.9}};
    refused(bad, "area");
    bad = light;
    bad.darkest = 0.0;  // a mask that shows nothing
    refused(bad, "darkest");
}
