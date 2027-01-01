// UT-20, the bench's part: a hand goes around a made-up rim, and the ring lands in rig.json
// and calibration.json (M6; SR-02, SR-10, IF-06).
//
// Written from docs/plan/m6-m7-wheel.md (D5) and RimCapture.hpp. The rim is known in rig
// space; the hand's positions are given in an app space where STAGE and the saved centre
// sit at odd places, so a missed transform shows.

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "JsonValue.h"
#include "RigAnchor.h"
#include "DeviceFile.h"
#include "RigConfig.h"
#include "RimCalibration.h"
#include "RimCapture.hpp"

namespace cfg = srxr::config;
namespace det = srxr::detection;

namespace
{
const det::Pose kAnchorInStage{det::fromAxisAngle({0, 1, 0}, 0.7f), {0.4f, 1.1f, -0.3f}};
const det::Pose kStageInApp{det::fromAxisAngle({0, 1, 0}, -1.9f), {-2.0f, -1.2f, 0.8f}};
const det::Vec3 kCentre{0.02f, -0.31f, -0.47f};
constexpr float kRadius = 0.155f;
#ifdef _WIN32
constexpr const char* kFolder = "C:\\config";  // ConfigLoader reads only from an absolute folder
#else
constexpr const char* kFolder = "/config";
#endif

class RimCaptureTest : public ::testing::Test
{
protected:
    std::map<std::string, std::string> files;
    std::vector<std::string> said;
    std::string failWrite;  // this file can't be written
    int writes = 0;
    double time = 100.0;

    void SetUp() override { files["rig-anchor.json"] = *det::anchorToText(kAnchorInStage); }

    RimCapture::Access access()
    {
        RimCapture::Access a;
        a.folder = kFolder;
        a.read = [this](const std::filesystem::path& path) {
            cfg::FileRead read;
            const auto it = files.find(path.filename().string());
            read.status = it == files.end() ? cfg::FileRead::Status::Missing : cfg::FileRead::Status::Ok;
            if (it != files.end()) read.text = it->second;
            return read;
        };
        a.write = [this](const std::filesystem::path& path, const std::string& text, std::string& error) {
            if (path.filename().string() == failWrite) {
                error = "UT-20 disk full";
                return false;
            }
            ++writes;
            files[path.filename().string()] = text;
            return true;
        };
        a.say = [this](const std::string& line) { said.push_back(line); };
        return a;
    }
    bool saidLast(const std::string& what) const { return !said.empty() && said.back().find(what) != std::string::npos; }

    // The rim point at this angle, in app space. The rim is tilted 20 degrees about X.
    static det::Vec3 onRim(double degrees)
    {
        const det::Quat tilt = det::fromAxisAngle({1, 0, 0}, -0.349066f);
        const float a = static_cast<float>(degrees * 3.14159265358979 / 180.0);
        const det::Vec3 inRig = kCentre + det::rotate(tilt, {kRadius * std::cos(a), kRadius * std::sin(a), 0.0f});
        return det::transformPoint(det::compose(kStageInApp, kAnchorInStage), inRig);
    }
    // Holds still there for a second with the right hand.
    void hold(RimCapture& capture, const det::Vec3& where)
    {
        for (int i = 0; i < 90; ++i) {
            time += 1.0 / 90.0;
            capture.update(kStageInApp, {std::nullopt, where}, time);
        }
    }
    void goAround(RimCapture& capture, int points = 12)
    {
        for (int i = 0; i < points; ++i) hold(capture, onRim(30.0 * i));
    }
    cfg::RigConfig savedRig()
    {
        cfg::RigConfig rig;
        std::string error;
        EXPECT_TRUE(cfg::rigFromJson(cfg::json::parse(files["rig.json"]).value, rig, error)) << error;
        return rig;
    }
};
}  // namespace

TEST_F(RimCaptureTest, UT20_AHandAroundTheRimPutsItIntoBothFiles)
{
    RimCapture capture(access(), true);
    EXPECT_FALSE(capture.handleKey('\r')) << "not its key until it is started";
    EXPECT_FALSE(capture.handleKey('p'));
    EXPECT_TRUE(capture.handleKey('o'));
    ASSERT_TRUE(capture.active()) << said.back();
    goAround(capture);
    EXPECT_TRUE(saidLast("12 points")) << said.back();
    EXPECT_EQ(0, writes) << "nothing is written before Enter";
    EXPECT_TRUE(capture.handleKey('\r'));
    EXPECT_TRUE(saidLast("Saved")) << said.back();
    EXPECT_FALSE(capture.active());
    EXPECT_EQ(3, writes) << "what was there before, for undo, and both files";

    const cfg::RigConfig rig = savedRig();
    const cfg::MaskConfig& rim = rig.rigs.at(0).wheels.at(0).masks.at(0);
    EXPECT_TRUE(rim.enabled);
    EXPECT_NEAR(kCentre.x, rim.positionM[0], 1e-4);
    EXPECT_NEAR(kCentre.y, rim.positionM[1], 1e-4);
    EXPECT_NEAR(kCentre.z, rim.positionM[2], 1e-4);
    EXPECT_NEAR(kRadius, rim.majorRadiusM, 1e-4);
    cfg::CalibrationConfig calibration;
    std::string error;
    ASSERT_TRUE(cfg::calibrationFromJson(cfg::json::parse(files["calibration.json"]).value, calibration, error)) << error;
    const cfg::WheelRecord* record = calibration.find("rig_a", "wheel_1");
    ASSERT_NE(nullptr, record);
    EXPECT_EQ(12, record->points);
    EXPECT_NEAR(-std::cos(0.349066), record->hubAxis[2], 1e-3) << "20 degrees of tilt";
}

TEST_F(RimCaptureTest, UT20_TheDrawingLiesOnTheRealRim)
{
    RimCapture capture(access(), true);
    EXPECT_TRUE(capture.drawing().points.empty());
    capture.handleKey('o');
    goAround(capture);
    const RimCapture::Drawing drawing = capture.drawing();
    ASSERT_EQ(12u, drawing.points.size());
    EXPECT_LT(det::length(drawing.points[3] - onRim(90.0)), 1e-4f);
    ASSERT_FALSE(drawing.ring.empty());
    const det::Vec3 centre = det::transformPoint(det::compose(kStageInApp, kAnchorInStage), kCentre);
    for (const det::Vec3& p : drawing.ring) EXPECT_NEAR(kRadius, det::length(p - centre), 1e-4);
    ASSERT_TRUE(drawing.hand.has_value());

    capture.update(std::nullopt, {}, time + 0.01);
    EXPECT_TRUE(capture.drawing().ring.empty()) << "nowhere to draw it";
    EXPECT_TRUE(saidLast("STAGE"));
    const std::size_t lines = said.size();
    capture.update(std::nullopt, {}, time + 0.02);
    EXPECT_EQ(lines, said.size()) << "said once";
}

TEST_F(RimCaptureTest, UT20_AddUndoAndTheOtherHand)
{
    RimCapture capture(access(), true);
    capture.handleKey('o');
    EXPECT_TRUE(capture.handleKey('p'));
    EXPECT_TRUE(saidLast("right hand isn't tracked")) << said.back();
    EXPECT_TRUE(capture.handleKey('u'));
    EXPECT_TRUE(saidLast("no point")) << said.back();
    capture.update(kStageInApp, {onRim(0), std::nullopt}, time);
    EXPECT_TRUE(capture.handleKey('p'));
    EXPECT_TRUE(capture.drawing().points.empty()) << "it follows the right hand";
    EXPECT_TRUE(capture.handleKey('l'));
    capture.update(kStageInApp, {onRim(0), std::nullopt}, time + 0.01);
    EXPECT_TRUE(capture.handleKey('p'));
    EXPECT_EQ(1u, capture.drawing().points.size());
    EXPECT_TRUE(capture.handleKey('u'));
    EXPECT_TRUE(capture.drawing().points.empty());
    EXPECT_FALSE(capture.handleKey('g')) << "the bench's other keys still work";
}

TEST_F(RimCaptureTest, UT20_ARefusedFitAndACancelWriteNothing)
{
    RimCapture capture(access(), true);
    capture.handleKey('o');
    EXPECT_TRUE(capture.handleKey('\r'));
    EXPECT_TRUE(saidLast("Not saved")) << said.back();
    goAround(capture, 5);
    capture.handleKey('\r');
    EXPECT_TRUE(saidLast("Not saved")) << said.back();
    EXPECT_TRUE(capture.active()) << "the points stay";
    capture.handleKey('o');
    EXPECT_FALSE(capture.active());
    EXPECT_EQ(0, writes);
    capture.handleKey('o');
    EXPECT_TRUE(capture.drawing().points.empty()) << "a new start has no old points";
}

TEST_F(RimCaptureTest, UT20_WhatItNeedsToStart)
{
    RimCapture noHands(access(), false);
    EXPECT_TRUE(noHands.handleKey('o'));
    EXPECT_FALSE(noHands.active());
    EXPECT_TRUE(saidLast("--use-hands"));

    RimCapture::Access without = access();
    without.folder.clear();
    RimCapture noFolder(without, true);
    noFolder.handleKey('o');
    EXPECT_FALSE(noFolder.active());

    RimCapture capture(access(), true);
    files["rig-anchor.json"] = "{\"version\": 1}";
    capture.handleKey('o');
    EXPECT_FALSE(capture.active());
    EXPECT_TRUE(saidLast("rig-anchor.json can't be used")) << said.back();
    files.erase("rig-anchor.json");
    capture.handleKey('o');
    EXPECT_FALSE(capture.active());
    EXPECT_TRUE(saidLast("recenter key")) << said.back();
}

TEST_F(RimCaptureTest, UT20_ADamagedFileIsNeverOverwritten)
{
    for (const char* name : {"rig.json", "calibration.json"}) {
        SCOPED_TRACE(name);
        files.erase("rig.json");
        files.erase("calibration.json");
        files[name] = "{ not json";
        RimCapture capture(access(), true);
        capture.handleKey('o');
        EXPECT_FALSE(capture.active());
        EXPECT_TRUE(saidLast(name)) << said.back();

        files.erase(name);
        capture.handleKey('o');
        ASSERT_TRUE(capture.active());
        goAround(capture);
        files[name] = "{ not json";  // broken meanwhile
        capture.handleKey('\r');
        EXPECT_TRUE(saidLast("Not saved")) << said.back();
        EXPECT_EQ(0, writes);
        EXPECT_EQ("{ not json", files[name]);
    }
}

TEST_F(RimCaptureTest, UT20_AFailedWriteSaysWhichFileAndCanBeTriedAgain)
{
    RimCapture capture(access(), true);
    capture.handleKey('o');
    goAround(capture);
    failWrite = "calibration-undo.json";
    capture.handleKey('\r');
    EXPECT_TRUE(saidLast("calibration-undo.json can't be written")) << said.back();
    EXPECT_EQ(0, writes) << "nothing changes that can't be undone";
    failWrite = "rig.json";
    capture.handleKey('\r');
    EXPECT_TRUE(saidLast("rig.json can't be written")) << said.back();
    EXPECT_EQ(1, writes) << "the undo file only";
    const std::string undo = files["calibration-undo.json"];
    failWrite = "calibration.json";
    capture.handleKey('\r');
    EXPECT_TRUE(saidLast("calibration.json can't be written")) << said.back();
    EXPECT_TRUE(capture.active());
    failWrite.clear();
    capture.handleKey('\n');
    EXPECT_FALSE(capture.active());
    EXPECT_TRUE(saidLast("Saved")) << said.back();
    EXPECT_EQ(undo, files["calibration-undo.json"]) << "still the rim before this capture";
}

TEST_F(RimCaptureTest, UT20_TheRimBeforeTheLastCaptureCanBePutBack)
{
    for (int i = 0; i < 2; ++i) {
        RimCapture capture(access(), true);
        capture.handleKey('o');
        goAround(capture, i == 0 ? 12 : 10);
        capture.handleKey('\r');
        ASSERT_TRUE(saidLast("Saved")) << said.back();
        if (i == 0) {
            files["first.json"] = files["rig.json"];
            files["first-calibration.json"] = files["calibration.json"];
        }
    }
    cfg::DeviceFile before;
    std::string error;
    ASSERT_TRUE(cfg::deviceFromJson(files["calibration-undo.json"], before, error)) << error;
    cfg::RigConfig rig = savedRig();
    cfg::CalibrationConfig calibration, first;
    ASSERT_TRUE(cfg::calibrationFromJson(cfg::json::parse(files["calibration.json"]).value, calibration, error)) << error;
    ASSERT_TRUE(cfg::calibrationFromJson(cfg::json::parse(files["first-calibration.json"]).value, first, error)) << error;
    EXPECT_FALSE(calibration == first);
    ASSERT_TRUE(cfg::restoreMasks(rig, before, error)) << error;
    cfg::restoreRecord(calibration, before);
    files["rig.json"] = cfg::rigToJson(rig);
    EXPECT_EQ(files["first.json"], files["rig.json"]);
    EXPECT_TRUE(calibration == first);
}
