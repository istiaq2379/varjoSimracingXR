#pragma once

// WheelCalibration: the wheel rim's centre, axis and radius from points on it (plan:
// Module design, WheelCalibration, UT-20; SR-02, IF-02).
//
// The points are in rig space (metres, +X right, +Y up, +Z back towards the driver). The
// bench collects them with RimSampler from a hand that holds the rim, and fitRim turns
// them into the circle through the middle of the grip: a plane fit, a circle fit in that
// plane, then least squares on the distance of each point to the circle in 3D.
//
// Plain C++17, double inside, no dependency (the fits are 3x3 and 6x6). Nothing here
// throws for bad input. Nothing tunable lives here: the limits come from calibration.json.

#include "RigMath.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace srxr::detection
{
// What a fit must meet to be accepted.
struct RimFitLimits {
    std::size_t minPoints = 0;  // at least 3 are needed whatever this says
    double maxRmsM = 0.0;
    double minRadiusM = 0.0;
    double maxRadiusM = 0.0;
    double minArcDeg = 0.0;
};

struct RimFit {
    Vec3 center;
    Vec3 axis;               // unit, away from the driver: z < 0 (or, for a flat wheel, y < 0)
    float radiusM = 0.0f;
    double rmsM = 0.0;       // root mean square distance of the points to the circle
    double maxErrorM = 0.0;  // the largest one
    std::size_t points = 0;
    double arcDeg = 0.0;     // 360 minus the largest gap between neighbouring points
};

// nullopt with the cause, one sentence for the person, in error.
std::optional<RimFit> fitRim(const std::vector<Vec3>& pointsInRig, const RimFitLimits& limits, std::string& error);

// The pose of a torus (MaskGeometry) on the rim: local +Y along -axis, towards the driver,
// and local +X as level as it can be, pointing right.
Pose rimPose(const RimFit& fit);

struct RimSamplerSettings {
    float holdSeconds = 0.0f;
    float holdRadiusM = 0.0f;
    float minSpacingM = 0.0f;
    std::size_t maxPoints = 0;
};

// Turns the tracked position of a hand that holds the rim into rim points. Setup on the
// bench, not the game's frame path: it may allocate.
class RimSampler
{
public:
    explicit RimSampler(const RimSamplerSettings& settings);

    // One position per frame, nullopt while the hand isn't tracked. True when a point was
    // added: the hand stayed within holdRadiusM of its mean position for holdSeconds, and
    // that mean is at least minSpacingM from every earlier point.
    bool update(std::optional<Vec3> positionInRig, double timeSeconds);

    // Adds the latest position at once, however short the hand was there and however near
    // another point. False when the hand isn't tracked or maxPoints is reached.
    bool addNow();

    // Takes the last point back. That place gives no new point by itself until the hand
    // has left it.
    bool undo();
    void clear();

    const std::vector<Vec3>& points() const { return m_points; }
    bool full() const { return m_points.size() >= m_settings.maxPoints; }

private:
    struct Sample {
        Vec3 position;
        double time = 0.0;
    };

    RimSamplerSettings m_settings;
    std::vector<Vec3> m_points;
    std::vector<Sample> m_held;      // the last holdSeconds, oldest first
    std::optional<Vec3> m_latest;    // nullopt: not tracked
    std::optional<Vec3> m_takenBack;  // undo's point, until the hand has left it
};
}  // namespace srxr::detection
