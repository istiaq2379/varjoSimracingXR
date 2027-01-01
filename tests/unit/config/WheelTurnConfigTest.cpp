// UT-01 and UT-18: what M7 adds to the files: turns_with_wheel in rig.json, the steering range
// in calibration.json, and input.json (SR-03, SR-14, IF-03, IF-06).
// Written from docs/plan/m6-m7-wheel.md (E2), the schemas and the headers.

#include <gtest/gtest.h>

#include <string>

#include "ConfigLoader.h"
#include "ConfigTestSupport.hpp"
#include "EmbeddedConfig.h"
#include "InputConfig.h"
#include "JsonValue.h"
#include "RigConfig.h"
#include "RimCalibration.h"

namespace cfg = srxr::config;
namespace det = srxr::detection;
namespace json = srxr::config::json;
using srxr_config_test::replaceOnce;

namespace
{
cfg::RigConfig shippedRig()
{
    cfg::RigConfig rig;
    std::string error;
    const json::ParseResult parsed = json::parse(srxr_config_test::shippedRigJson());
    EXPECT_TRUE(parsed.ok && cfg::rigFromJson(parsed.value, rig, error)) << error;
    return rig;
}

cfg::LoadResult check(bool (*registerFile)(cfg::ConfigLoader&, std::string&), const char* name, const std::string& text)
{
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder());
    std::string error;
    EXPECT_TRUE(registerFile(loader, error)) << error;
    return loader.check(name, text);
}

cfg::MaskConfig spoke()
{
    cfg::MaskConfig m;
    m.id = "spoke";
    m.enabled = true;
    m.shape = cfg::MaskShape::Box;
    m.positionM = {0.0, -0.3, -0.45};
    m.sizeM = {0.28, 0.04, 0.02};
    m.turnsWithWheel = true;
    return m;
}
}  // namespace

TEST(TurnsWithWheel, UT01_SurvivesSavingAndReachesTheActiveMasks)
{
    cfg::RigConfig rig = shippedRig();
    EXPECT_EQ(std::string::npos, cfg::rigToJson(rig).find("turns_with_wheel")) << "not written when false";
    rig.rigs[0].wheels[0].masks.push_back(spoke());
    const cfg::LoadResult checked = check(cfg::registerRigFile, "rig.json", cfg::rigToJson(rig));
    ASSERT_TRUE(checked.accepted) << checked.error;
    cfg::RigConfig again;
    std::string error;
    ASSERT_TRUE(cfg::rigFromJson(*checked.config, again, error)) << error;
    EXPECT_TRUE(again == rig);
    EXPECT_TRUE(again != shippedRig());
    again.rigs[0].wheels[0].masks[1].turnsWithWheel = false;
    EXPECT_TRUE(again != rig);

    // The rim is switched off in the shipped file: the hub is still its.
    const cfg::ActiveMasks active = cfg::activeMasks(rig);
    ASSERT_EQ(2u, active.masks.size());
    EXPECT_FALSE(active.masks[0].turnsWithWheel);
    EXPECT_TRUE(active.masks[1].turnsWithWheel);
    ASSERT_TRUE(active.hub.has_value());
    EXPECT_FLOAT_EQ(-0.3f, active.hub->center.y);
    EXPECT_FLOAT_EQ(-0.45f, active.hub->center.z);
    EXPECT_LT(active.hub->axis.z, -0.9f) << "away from the driver";
    EXPECT_TRUE(active.problems.empty());
}

TEST(TurnsWithWheel, UT01_WithoutARimTheMaskStaysStillAndSaysSo)
{
    cfg::RigConfig rig = shippedRig();
    rig.rigs[0].wheels[0].masks = {spoke()};
    const cfg::ActiveMasks active = cfg::activeMasks(rig);
    ASSERT_EQ(2u, active.masks.size());
    EXPECT_FALSE(active.masks[1].turnsWithWheel);
    EXPECT_FALSE(active.hub.has_value());
    ASSERT_EQ(1u, active.problems.size());
    EXPECT_NE(std::string::npos, active.problems[0].find("spoke stays still")) << active.problems[0];
}

TEST(TurnsWithWheel, UT18_RefusedOnMasksThatAreNotAWheels)
{
    cfg::RigConfig rig = shippedRig();
    rig.rigs[0].masks.push_back(spoke());
    EXPECT_NE(std::string::npos,
        check(cfg::registerRigFile, "rig.json", cfg::rigToJson(rig)).error.find("/rigs/0/masks/3/turns_with_wheel"));
    rig = shippedRig();
    rig.rigs[0].buttonBoxes[0].masks.push_back(spoke());
    EXPECT_NE(std::string::npos,
        check(cfg::registerRigFile, "rig.json", cfg::rigToJson(rig)).error.find("/rigs/0/button_boxes/0/masks/1/turns_with_wheel"));
    const std::string wrongType = replaceOnce(srxr_config_test::shippedRigJson(), "\"id\": \"rim\",", "\"id\": \"rim\", \"turns_with_wheel\": 1,");
    EXPECT_NE(std::string::npos, check(cfg::registerRigFile, "rig.json", wrongType).error.find("turns_with_wheel"));
}

TEST(RotationRange, UT01_TheWheelsOwnElseTheDefault)
{
    const std::string shipped = srxr_config_test::readRepoFile("config/calibration.json");
    cfg::CalibrationConfig config;
    std::string error;
    ASSERT_TRUE(cfg::calibrationFromJson(json::parse(shipped).value, config, error)) << error;
    EXPECT_EQ(900.0, config.rotationRangeDeg("rig_a", "wheel_1"));

    // A file from M6 has no range: still 900.
    const std::string old = replaceOnce(shipped, "\"default_rotation_range_deg\": 900.0,", "");
    const cfg::LoadResult loaded = check(cfg::registerCalibrationFile, "calibration.json", old);
    ASSERT_TRUE(loaded.accepted) << loaded.error;
    cfg::CalibrationConfig fromOld;
    ASSERT_TRUE(cfg::calibrationFromJson(*loaded.config, fromOld, error)) << error;
    EXPECT_TRUE(fromOld == config);

    // A new calibration of the rim keeps the wheel's range.
    cfg::RigConfig rig = shippedRig();
    det::RimFit fit;
    fit.center = {0, -0.3f, -0.5f};
    fit.axis = {0, 0, -1};
    fit.radiusM = 0.16f;
    fit.points = 12;
    ASSERT_TRUE(cfg::applyRimFit(rig, config, fit, error)) << error;
    config.wheels[0].rotationRangeDeg = 540.0;
    config.defaultRotationRangeDeg = 1080.0;
    ASSERT_TRUE(cfg::applyRimFit(rig, config, fit, error)) << error;
    const cfg::LoadResult saved = check(cfg::registerCalibrationFile, "calibration.json", cfg::calibrationToJson(config));
    ASSERT_TRUE(saved.accepted) << saved.error;
    cfg::CalibrationConfig again;
    ASSERT_TRUE(cfg::calibrationFromJson(*saved.config, again, error)) << error;
    EXPECT_TRUE(again == config);
    EXPECT_EQ(540.0, again.rotationRangeDeg("rig_a", "wheel_1"));
    EXPECT_EQ(1080.0, again.rotationRangeDeg("rig_a", "wheel_2"));

    EXPECT_NE(std::string::npos,
        check(cfg::registerCalibrationFile, "calibration.json", replaceOnce(shipped, "900.0", "0")).error.find("/default_rotation_range_deg"));
}

TEST(InputFile, UT18_TheShippedFileIsTheDefaultAndBadOnesAreRefused)
{
    EXPECT_TRUE(cfg::embeddedSchema("input.json") == srxr_config_test::readRepoFileRaw("schemas/input.schema.json"));
    EXPECT_TRUE(cfg::embeddedDefault("input.json") == srxr_config_test::readRepoFileRaw("config/input.json"));
    srxr_config_test::FakeDisk disk;
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder(), disk.reader());
    const cfg::InputLoad load = cfg::loadInputConfig(loader);
    ASSERT_TRUE(load.ok) << load.load.error;
    EXPECT_FALSE(load.config.device.has_value());
    EXPECT_EQ(cfg::WheelAxisName::X, load.config.axis);
    EXPECT_FALSE(load.config.invert);
    EXPECT_EQ(2, load.config.pollMs);

    const std::string good = srxr_config_test::readRepoFile("config/input.json");
    const struct {
        const char* from;
        const char* to;
        const char* names;
    } cases[] = {
        {"\"version\": 1", "\"version\": 2", "/version"},
        {"\"axis\": \"x\"", "\"axis\": \"w\"", "/wheel/axis"},
        {"\"poll_ms\": 2", "\"poll_ms\": 0", "/wheel/poll_ms"},
        {"\"invert\": false,", "", "/wheel/invert"},
        {"\"device\": null", "\"device\": \"\"", "/wheel/device"},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.names);
        const cfg::LoadResult result = check(cfg::registerInputFile, "input.json", replaceOnce(good, c.from, c.to));
        EXPECT_FALSE(result.accepted);
        EXPECT_NE(std::string::npos, result.error.find(c.names)) << result.error;
    }
}

TEST(InputFile, UT01_SavedAndLoadedWithoutLoss)
{
    for (const cfg::WheelAxisName axis : {cfg::WheelAxisName::X, cfg::WheelAxisName::Y, cfg::WheelAxisName::Z, cfg::WheelAxisName::Rx,
             cfg::WheelAxisName::Ry, cfg::WheelAxisName::Rz}) {
        cfg::InputConfig config;
        config.schemaRef = "../schemas/input.schema.json";
        config.device = "G PRO Racing Wheel \"1\"";
        config.axis = axis;
        config.invert = true;
        config.pollMs = 5;
        const cfg::LoadResult saved = check(cfg::registerInputFile, "input.json", cfg::inputToJson(config));
        ASSERT_TRUE(saved.accepted) << saved.error;
        cfg::InputConfig again;
        std::string error;
        ASSERT_TRUE(cfg::inputFromJson(*saved.config, again, error)) << error;
        EXPECT_TRUE(again == config);
        again.device.reset();
        EXPECT_TRUE(again != config);
    }
}
