// UT-46 DeviceFile (M18; UR-08, SR-14, IF-06), written from DeviceFile.h: a wheel or button box
// goes to a file and back the same, a file that isn't one is refused with the reason, and the
// masks and the rim measurement of one wheel are put back without touching anything else.

#include <gtest/gtest.h>

#include "DeviceFile.h"
#include "EmbeddedConfig.h"

namespace cfg = srxr::config;
using cfg::MaskOwner;

namespace
{
class DeviceFileTest : public ::testing::Test
{
protected:
    cfg::RigConfig rig;
    cfg::CalibrationConfig calibration;
    std::string error;

    void SetUp() override
    {
        ASSERT_TRUE(cfg::rigFromJson(cfg::json::parse(cfg::embeddedDefault("rig.json")).value, rig, error)) << error;
        ASSERT_TRUE(cfg::calibrationFromJson(cfg::json::parse(cfg::embeddedDefault("calibration.json")).value, calibration, error)) << error;
        calibration.wheels.push_back(record(0.16));
    }
    cfg::WheelRecord record(double radius) const
    {
        cfg::WheelRecord r;
        r.rig = rig.rigs[0].id;
        r.wheel = rig.rigs[0].wheels[0].id;
        r.mask = rig.rigs[0].wheels[0].masks[0].id;
        r.hubCenterM = {0.0, -0.3, -0.5};
        r.hubAxis = {0.0, 0.0, -1.0};
        r.rimRadiusM = radius;
        r.points = 12;
        r.rotationRangeDeg = 540.0;
        return r;
    }
    cfg::DeviceFile wheel() const { return *cfg::deviceOf(rig, calibration, MaskOwner::Wheel, rig.rigs[0].id, rig.rigs[0].wheels[0].id); }
    std::string refused(const std::string& text)
    {
        cfg::DeviceFile out;
        out.rig = "as it was";
        error.clear();
        EXPECT_FALSE(cfg::deviceFromJson(text, out, error));
        EXPECT_EQ("as it was", out.rig);
        return error;
    }
};

std::string with(std::string text, const std::string& what, const std::string& instead)
{
    const std::size_t at = text.find(what);
    EXPECT_NE(std::string::npos, at) << what;
    return at == std::string::npos ? text : text.replace(at, what.size(), instead);
}
}  // namespace

TEST_F(DeviceFileTest, UT46_AWheelComesBackTheSame)
{
    const cfg::DeviceFile out = wheel();
    cfg::DeviceFile in;
    ASSERT_TRUE(cfg::deviceFromJson(cfg::deviceToJson(out), in, error)) << error;
    EXPECT_EQ(MaskOwner::Wheel, in.kind);
    EXPECT_EQ(out.rig, in.rig);
    EXPECT_TRUE(out.device == in.device);
    ASSERT_TRUE(in.record);
    EXPECT_TRUE(*out.record == *in.record);
}

TEST_F(DeviceFileTest, UT46_AButtonBoxAndAnUnmeasuredWheelHaveNoRecord)
{
    calibration.wheels.clear();
    for (const MaskOwner kind : {MaskOwner::Wheel, MaskOwner::ButtonBox}) {
        const auto& devices = kind == MaskOwner::Wheel ? rig.rigs[0].wheels : rig.rigs[0].buttonBoxes;
        const auto out = cfg::deviceOf(rig, calibration, kind, rig.rigs[0].id, devices[0].id);
        ASSERT_TRUE(out);
        cfg::DeviceFile in;
        ASSERT_TRUE(cfg::deviceFromJson(cfg::deviceToJson(*out), in, error)) << error;
        EXPECT_EQ(kind, in.kind);
        EXPECT_TRUE(devices[0] == in.device);
        EXPECT_FALSE(in.record);
    }
}

TEST_F(DeviceFileTest, UT46_ThereIsNoFileOfWhatIsNotThere)
{
    EXPECT_FALSE(cfg::deviceOf(rig, calibration, MaskOwner::Wheel, rig.rigs[0].id, "no_such"));
    EXPECT_FALSE(cfg::deviceOf(rig, calibration, MaskOwner::Wheel, "no_such", rig.rigs[0].wheels[0].id));
    EXPECT_FALSE(cfg::deviceOf(rig, calibration, MaskOwner::Rig, rig.rigs[0].id, rig.rigs[0].wheels[0].id));
}

TEST_F(DeviceFileTest, UT46_OtherFilesAreRefusedWithTheReason)
{
    const std::string good = cfg::deviceToJson(wheel());
    EXPECT_NE(std::string::npos, refused("{ not json").find("line 1"));
    EXPECT_NE(std::string::npos, refused("[]").find("isn't a wheel"));
    EXPECT_NE(std::string::npos, refused(std::string(cfg::embeddedDefault("rig.json"))).find("isn't a wheel"));
    EXPECT_NE(std::string::npos, refused(with(good, "\"kind\": \"wheel\"", "\"kind\": \"pedals\"")).find("isn't a wheel"));
    EXPECT_NE(std::string::npos, refused(with(good, "\"kind\": \"wheel\"", "\"kind\": \"button_box\"")).find("exactly one button box"));
    // A field inside is named as in the file it belongs to.
    EXPECT_NE(std::string::npos, refused(with(good, "\"shape\": \"", "\"shape\": \"x")).find("shape"));
    EXPECT_NE(std::string::npos, refused(with(good, "\"rim_radius_m\": 0.16", "\"rim_radius_m\": -1.0")).find("rim_radius_m"));
}

TEST_F(DeviceFileTest, UT46_RestoringTouchesOnlyThatWheel)
{
    const cfg::DeviceFile before = wheel();
    const cfg::RigConfig rigBefore = rig;
    const cfg::CalibrationConfig calibrationBefore = calibration;
    rig.rigs[0].wheels[0].masks[0].majorRadiusM += 0.02;
    rig.rigs[0].wheels[0].name = "Renamed";
    rig.rigs[0].masks[0].enabled = !rig.rigs[0].masks[0].enabled;
    calibration.wheels[0] = record(0.18);
    cfg::WheelRecord other = record(0.14);
    other.wheel = "other";
    calibration.wheels.push_back(other);

    ASSERT_TRUE(cfg::restoreMasks(rig, before, error)) << error;
    EXPECT_TRUE(rigBefore.rigs[0].wheels[0].masks == rig.rigs[0].wheels[0].masks);
    EXPECT_EQ("Renamed", rig.rigs[0].wheels[0].name);
    EXPECT_NE(rigBefore.rigs[0].masks[0].enabled, rig.rigs[0].masks[0].enabled);
    cfg::restoreRecord(calibration, before);
    ASSERT_EQ(2u, calibration.wheels.size());
    EXPECT_TRUE(calibrationBefore.wheels[0] == calibration.wheels[0]);
    EXPECT_TRUE(other == calibration.wheels[1]);
}

TEST_F(DeviceFileTest, UT46_RestoringAnUnmeasuredWheelRemovesItsRecord)
{
    cfg::DeviceFile before = wheel();
    before.record.reset();
    cfg::restoreRecord(calibration, before);
    EXPECT_TRUE(calibration.wheels.empty());
    cfg::restoreRecord(calibration, before);
    EXPECT_TRUE(calibration.wheels.empty());
    cfg::restoreRecord(calibration, wheel());
    EXPECT_TRUE(calibration.wheels.empty());
}

TEST_F(DeviceFileTest, UT46_AWheelThatIsGoneCannotBeRestored)
{
    const cfg::DeviceFile before = wheel();
    rig.rigs[0].wheels.clear();
    rig.rigs[0].activeWheel.reset();
    const cfg::RigConfig now = rig;
    EXPECT_FALSE(cfg::restoreMasks(rig, before, error));
    EXPECT_NE(std::string::npos, error.find(before.device.id)) << error;
    EXPECT_TRUE(now == rig);
}
