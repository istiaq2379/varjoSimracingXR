// UT-41 SetupCheck (M8b; UR-17, SR-21), written from SetupCheck.h and the test's row in
// docs/v-model/phase-2.md: a complete set of saved files, then the same set with each part
// missing, damaged or without its fitted wheel. The files are strings.

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "RigAnchor.h"
#include "RigConfig.h"
#include "RimCalibration.h"
#include "SetupCheck.h"

#include <map>
#include <set>

namespace cfg = srxr::config;
using namespace srxr::frontend::setup;

namespace
{
class SetupCheckTest : public ::testing::Test
{
protected:
    std::map<std::string, std::string> files;
    std::set<std::string> unreadable;
    Sources sources;

    void SetUp() override
    {
        cfg::RigConfig rig = shippedRig();
        rig.rigs[0].wheels[0].masks[0].enabled = true;
        rig.rigs[0].buttonBoxes[0].masks[0].enabled = true;
        files["rig.json"] = cfg::rigToJson(rig);

        cfg::CalibrationConfig calibration;
        std::string error;
        EXPECT_TRUE(cfg::calibrationFromJson(cfg::json::parse(cfg::embeddedDefault("calibration.json")).value, calibration, error)) << error;
        cfg::WheelRecord record;
        record.rig = "rig_a";
        record.wheel = "wheel_1";
        record.mask = "rim";
        record.hubAxis = {0.0, 0.0, -1.0};
        record.rimRadiusM = 0.16;
        record.rmsM = 0.002;
        record.points = 12;
        record.rotationRangeDeg = 540.0;
        calibration.wheels.push_back(record);
        files["calibration.json"] = cfg::calibrationToJson(calibration);
        files["rig-anchor.json"] = *srxr::detection::anchorToText({{0.0f, 0.0f, 0.0f, 1.0f}, {0.1f, 1.2f, 0.3f}});
        files["mask-switches.cfg"] = "cabin = on\nwheel = on\nbutton_box = on\n";

        sources.folder = std::filesystem::temp_directory_path() / "srxr_ut41";  // never read
        sources.reader = [this](const std::filesystem::path& file) {
            const std::string name = file.filename().string();
            if (unreadable.count(name) != 0) return cfg::FileRead{cfg::FileRead::Status::Failed, {}, "access denied"};
            const auto found = files.find(name);
            if (found == files.end()) return cfg::FileRead{cfg::FileRead::Status::Missing, {}, {}};
            return cfg::FileRead{cfg::FileRead::Status::Ok, found->second, {}};
        };
        sources.masking = true;
        sources.recenterKey = "Ctrl+Alt+Home";
    }

    static cfg::RigConfig shippedRig()
    {
        cfg::RigConfig rig;
        std::string error;
        EXPECT_TRUE(cfg::rigFromJson(cfg::json::parse(cfg::embeddedDefault("rig.json")).value, rig, error)) << error;
        return rig;
    }

    // Only `part` isn't ready, and the one message names it.
    void expectOnly(Part part, State state)
    {
        const Report report = checkSetup(sources);
        for (const Item& item : report.items) {
            EXPECT_EQ(std::string(toString(item.part == part ? state : State::Ready)), toString(item.state)) << item.name << ": " << item.text;
        }
        ASSERT_NE(nullptr, report.next());
        EXPECT_TRUE(report.next()->part == part);
        EXPECT_FALSE(report.ready());
        EXPECT_NE(std::string::npos, report.message().find(report.next()->name));
    }
};

TEST_F(SetupCheckTest, UT41_ACompleteSetIsReadyAndAsksNothing)
{
    const Report report = checkSetup(sources);
    EXPECT_EQ(7u, report.items.size());
    for (const Item& item : report.items) EXPECT_TRUE(item.state == State::Ready) << item.name << ": " << item.text;
    EXPECT_TRUE(report.ready());
    EXPECT_EQ("", report.message());
}

TEST_F(SetupCheckTest, UT41_TheTextsSayWhatIsSaved)
{
    std::string all;
    for (const Item& item : checkSetup(sources).items) all += item.text + "\n";
    for (const char* part : {"Rig A", "Wheel 1, 1 mask on", "Button box 1, 1 mask on", "16.0 cm", "540 degrees"}) {
        EXPECT_NE(std::string::npos, all.find(part)) << part << " not in\n" << all;
    }
}

TEST_F(SetupCheckTest, UT41_AMissingFileNamesOnlyItsPart)
{
    const auto saved = files;
    files.erase("rig-anchor.json");
    expectOnly(Part::Centre, State::Missing);
    EXPECT_NE(std::string::npos, checkSetup(sources).message().find("Ctrl+Alt+Home"));
    files = saved;
    files.erase("calibration.json");
    expectOnly(Part::Rim, State::Missing);
    files = saved;
    files.erase("mask-switches.cfg");  // every mask is on without it
    EXPECT_TRUE(checkSetup(sources).ready());
}

TEST_F(SetupCheckTest, UT41_ADamagedFileNamesOnlyItsPart)
{
    const auto saved = files;
    for (const auto& [name, part] : {std::pair<std::string, Part>{"rig-anchor.json", Part::Centre}, {"calibration.json", Part::Rim},
                                     {"mask-switches.cfg", Part::Switches}}) {
        files[name] = "{ damaged";
        expectOnly(part, State::Refused);
        files = saved;
        unreadable = {name};
        expectOnly(part, State::Refused);
        unreadable.clear();
    }
}

TEST_F(SetupCheckTest, UT41_WithoutARigTheRestIsStillJudged)
{
    for (const bool damaged : {false, true}) {
        if (damaged) files["rig.json"] = "{}";
        else files.erase("rig.json");
        const Report report = checkSetup(sources);
        for (const Item& item : report.items) {
            const bool needsRig = item.part == Part::Wheel || item.part == Part::ButtonBox || item.part == Part::Rim;
            const State expected = item.part == Part::Rig ? (damaged ? State::Refused : State::Missing) : needsRig ? State::Waiting : State::Ready;
            EXPECT_EQ(std::string(toString(expected)), toString(item.state)) << item.name;
        }
        ASSERT_NE(nullptr, report.next());
        EXPECT_TRUE(report.next()->part == Part::Rig);
    }
}

TEST_F(SetupCheckTest, UT41_AFittedWheelThatIsGoneNamesOnlyTheWheel)
{
    std::string& text = files["rig.json"];
    const std::string from = "\"active_wheel\": \"wheel_1\"";
    ASSERT_NE(std::string::npos, text.find(from));
    text.replace(text.find(from), from.size(), "\"active_wheel\": \"wheel_9\"");
    expectOnly(Part::Wheel, State::Missing);
    EXPECT_NE(std::string::npos, checkSetup(sources).message().find("wheel_9"));
}

TEST_F(SetupCheckTest, UT41_TheLayerStillDrawsTheRestWithoutTheFittedWheel)
{
    cfg::RigConfig rig = shippedRig();
    rig.rigs[0].wheels[0].masks[0].enabled = true;
    rig.rigs[0].buttonBoxes[0].masks[0].enabled = true;
    rig.rigs[0].activeWheel = "wheel_9";
    cfg::ConfigLoader loader(sources.folder, [&](const std::filesystem::path&) {
        return cfg::FileRead{cfg::FileRead::Status::Ok, cfg::rigToJson(rig), {}};
    });
    const cfg::RigLoad load = cfg::loadRigConfig(loader);
    ASSERT_TRUE(load.load.accepted) << load.load.error;
    const cfg::ActiveMasks masks = cfg::activeMasks(load.config);
    EXPECT_TRUE(masks.ok);
    ASSERT_EQ(2u, masks.masks.size());
    EXPECT_EQ("test_box", masks.masks[0].id);
    EXPECT_EQ("buttons", masks.masks[1].id);
    ASSERT_EQ(1u, masks.problems.size());
    EXPECT_NE(std::string::npos, masks.problems[0].find("wheel_9"));
}

TEST_F(SetupCheckTest, UT41_NoWheelFittedIsAChoice)
{
    cfg::RigConfig rig = shippedRig();
    rig.rigs[0].activeWheel.reset();
    rig.rigs[0].activeButtonBox.reset();
    files["rig.json"] = cfg::rigToJson(rig);
    EXPECT_TRUE(checkSetup(sources).ready());
}

TEST_F(SetupCheckTest, UT41_AWheelWithNoMaskOnIsNotSetUp)
{
    cfg::RigConfig rig = shippedRig();
    rig.rigs[0].buttonBoxes[0].masks[0].enabled = true;
    files["rig.json"] = cfg::rigToJson(rig);
    expectOnly(Part::Wheel, State::Missing);
}

TEST_F(SetupCheckTest, UT41_WhatNoLongerHoldsIsAskedForAgain)
{
    sources.centreNeeded = true;
    expectOnly(Part::Centre, State::NotTrusted);
    sources.centreNeeded = false;

    std::string& text = files["calibration.json"];
    const std::string from = "\"rms_m\": 0.002";
    ASSERT_NE(std::string::npos, text.find(from));
    text.replace(text.find(from), from.size(), "\"rms_m\": 0.02");
    expectOnly(Part::Rim, State::NotTrusted);
}

TEST_F(SetupCheckTest, UT41_MaskingOffIsNamed)
{
    sources.masking = false;
    expectOnly(Part::Masking, State::Missing);
    sources.maskingError = "test-mask.cfg can't be read";
    expectOnly(Part::Masking, State::Refused);
}

}  // namespace
