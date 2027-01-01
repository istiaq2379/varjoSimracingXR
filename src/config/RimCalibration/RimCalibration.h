// RimCalibration: calibration.json, how a wheel rim is measured and what was measured
// (M6; SR-02, SR-10, SR-14, IF-06; UT-01, UT-18).
// Owner: frontend-dev. Part of srxr_config (src/config).
//
// The layer draws the rim from rig.json only. applyRimFit puts a fit from the bench
// (src/detection, WheelCalibration) into both files' structs: the active wheel's torus
// mask in rig.json, which the headset menu can still move, and the record of the fit
// here. The caller writes the two files.
//
// The file's shape is schemas/calibration.schema.json. Portable C++17, never throws;
// nothing here runs per frame.
#pragma once

#include "ConfigLoader.h"
#include "JsonValue.h"
#include "RigConfig.h"
#include "WheelCalibration.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace srxr::config {

inline constexpr const char* kCalibrationFileName = "calibration.json";
inline constexpr long long kCalibrationFileVersion = 1;

struct CaptureConfig {
    double holdS = 0.0;
    double holdRadiusM = 0.0;
    double minSpacingM = 0.0;
    int maxPoints = 0;
    int minPoints = 0;
    double maxRmsM = 0.0;
    double minRadiusM = 0.0;
    double maxRadiusM = 0.0;
    double minArcDeg = 0.0;
};

// One calibrated wheel of one rig.
struct WheelRecord {
    std::string rig;
    std::string wheel;
    std::string mask;  // the torus mask the result went into
    std::array<double, 3> hubCenterM{};
    std::array<double, 3> hubAxis{};  // unit, away from the driver
    double rimRadiusM = 0.0;
    double rmsM = 0.0;
    double maxErrorM = 0.0;
    int points = 0;
    std::optional<double> rotationRangeDeg;  // lock to lock; empty: the file's default
};

struct CalibrationConfig {
    std::string schemaRef;  // "$schema" as written; empty: not in the file
    long long version = kCalibrationFileVersion;
    double defaultRotationRangeDeg = 900.0;  // also for a file without it; the schema says so too
    CaptureConfig capture;
    std::vector<WheelRecord> wheels;

    const WheelRecord* find(const std::string& rig, const std::string& wheel) const;
    // How far this wheel turns from lock to lock, in degrees: its own range, else the default.
    double rotationRangeDeg(const std::string& rig, const std::string& wheel) const;
};

bool operator==(const CaptureConfig& a, const CaptureConfig& b);
bool operator==(const WheelRecord& a, const WheelRecord& b);
bool operator==(const CalibrationConfig& a, const CalibrationConfig& b);

// The capture settings as the fit and the sampler take them.
detection::RimFitLimits rimFitLimits(const CaptureConfig& capture);
detection::RimSamplerSettings rimSamplerSettings(const CaptureConfig& capture);

// The checks after the schema: one entry per rig and wheel, min_points not above
// max_points, min_radius_m below max_radius_m, hub_axis a unit vector. False with the
// field named in error.
bool checkCalibrationDocument(const json::Value& document, std::string& error);

// From a document that passed the schema and checkCalibrationDocument.
bool calibrationFromJson(const json::Value& document, CalibrationConfig& out, std::string& error);
json::Value calibrationToJsonValue(const CalibrationConfig& config);
// calibrationFromJson(parse(calibrationToJson(c))) == c.
std::string calibrationToJson(const CalibrationConfig& config);

// Registers calibration.json with its embedded schema and default.
bool registerCalibrationFile(ConfigLoader& loader, std::string& error);

struct CalibrationLoad {
    bool ok = false;
    CalibrationConfig config;
    LoadResult load;
};

// loader.load("calibration.json"); registers the file first if the loader doesn't know it.
CalibrationLoad loadCalibration(ConfigLoader& loader);

// Puts the fit into the active wheel's first torus mask and switches that mask on. Its
// pose and rim radius change; grip thickness, margin, segments and blending stay. A wheel
// without a torus mask gets one, made like the built-in rig.json's. Replaces that wheel's
// entry in calibration, but keeps its rotation range. Lengths are rounded to 0.01 mm and angles to 0.001 degrees, so the
// files stay readable. False with the cause when there is no active wheel, or the result
// breaks the checks of either file; both are unchanged then.
bool applyRimFit(RigConfig& rig, CalibrationConfig& calibration, const detection::RimFit& fit, std::string& error);

// Yaw, pitch and roll in degrees, as rig.json's rotation_deg applies them (yaw * pitch * roll).
std::array<double, 3> yawPitchRollDeg(detection::Quat orientation);

// Puts a part found in the camera pictures (OutlineFinder, M7b, SR-20) into rig.json: a ring
// into the active wheel's first torus mask, a box into the first box mask of the active wheel
// or button box (owner), and switches that mask on. Its place and sizes change, the rest
// stays; a missing mask is made like the built-in rig.json's. False with the cause when
// nothing of that kind is fitted or the result breaks rig.json's checks; rig is unchanged then.
bool applyFoundRing(RigConfig& rig, const detection::Torus& ring, std::string& error);
bool applyFoundBox(RigConfig& rig, MaskOwner owner, const detection::Box& box, std::string& error);

// The same masks' sizes only, from a loaded picture (PartDetector, M7b): a picture doesn't say
// where the part is. The wheel's ring gets its outer edge on the wheel's width and keeps its
// thickness; the box gets this width and height and keeps its depth. Place and turn stay.
bool applyWheelWidth(RigConfig& rig, double widthM, std::string& error);
bool applyBoxSize(RigConfig& rig, MaskOwner owner, double widthM, double heightM, std::string& error);

}  // namespace srxr::config
