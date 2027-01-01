// UT-20: WheelCalibration (SR-02, IF-02).
// Plan row: "Fit 12 rim points with 1 mm noise" -> "Centre within 1 mm, axis within 0.2 degrees".
//
// Written from docs/plan/m6-m7-wheel.md (D1) and WheelCalibration.h. "1 mm noise" here is
// an offset in a random direction, up to 1 mm long, on every point. With 12 points no fit
// can promise the row's limits for every draw of that noise, so the row is checked as:
// the fixed draw passes, and so do at least 95 of 100 draws.

#include <gtest/gtest.h>

#include "MaskGeometry.h"
#include "RigMath.h"
#include "WheelCalibration.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace
{
using namespace srxr::detection;

constexpr double kPi = 3.14159265358979323846;
const RimFitLimits kLimits{8, 0.006, 0.1, 0.25, 200.0};
const RimSamplerSettings kSampler{0.6f, 0.006f, 0.04f, 48};

// A rim as the driver sees it: tilted back by tiltDeg and turned by yawDeg.
struct Rim {
    Vec3 center{0.02f, -0.31f, -0.46f};
    double radius = 0.155;
    double tiltDeg = 20.0;
    double yawDeg = 3.0;

    Quat turn() const
    {
        const Quat yaw = fromAxisAngle({0, 1, 0}, static_cast<float>(yawDeg * kPi / 180.0));
        return yaw * fromAxisAngle({1, 0, 0}, static_cast<float>(-tiltDeg * kPi / 180.0));
    }
    Vec3 axis() const { return rotate(turn(), {0, 0, -1}); }  // away from the driver
    Vec3 at(double degrees) const
    {
        const double a = degrees * kPi / 180.0;
        return center + rotate(turn(), {static_cast<float>(radius * std::cos(a)), static_cast<float>(radius * std::sin(a)), 0.0f});
    }
    std::vector<Vec3> points(int count, double arcDeg = 360.0) const
    {
        std::vector<Vec3> out;
        for (int k = 0; k < count; ++k) {
            out.push_back(at(arcDeg * k / (arcDeg < 360.0 ? count - 1 : count)));
        }
        return out;
    }
};

double angleDeg(Vec3 a, Vec3 b)
{
    return std::atan2(static_cast<double>(length(cross(a, b))), static_cast<double>(dot(a, b))) * 180.0 / kPi;
}

std::vector<Vec3> withNoise(std::vector<Vec3> points, double metres, unsigned seed)
{
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> side(-1.0f, 1.0f);
    for (Vec3& p : points) {
        Vec3 d;
        do {
            d = {side(random), side(random), side(random)};
        } while (length(d) > 1.0f);
        p = p + d * static_cast<float>(metres);
    }
    return points;
}

bool withinTheRow(const Rim& rim, const RimFit& fit)
{
    return length(fit.center - rim.center) <= 0.001f && angleDeg(fit.axis, rim.axis()) <= 0.2;
}

TEST(WheelCalibration, UT20_TwelvePointsWithOneMillimetreNoise)
{
    const Rim rim;
    std::string error;
    const auto fit = fitRim(withNoise(rim.points(12), 0.001, 1), kLimits, error);
    ASSERT_TRUE(fit.has_value()) << error;
    EXPECT_LE(length(fit->center - rim.center), 0.001f);
    EXPECT_LE(angleDeg(fit->axis, rim.axis()), 0.2);
    EXPECT_NEAR(fit->radiusM, rim.radius, 0.001);
    EXPECT_EQ(fit->points, 12u);
    EXPECT_LE(fit->rmsM, 0.001);
    EXPECT_GE(fit->maxErrorM, fit->rmsM);
    EXPECT_LE(fit->maxErrorM, 0.002);
    EXPECT_TRUE(error.empty());

    int good = 0;
    for (unsigned seed = 1; seed <= 100; ++seed) {
        const auto one = fitRim(withNoise(rim.points(12), 0.001, seed), kLimits, error);
        ASSERT_TRUE(one.has_value()) << error;
        good += withinTheRow(rim, *one) ? 1 : 0;
    }
    EXPECT_GE(good, 95);
}

TEST(WheelCalibration, UT20_ExactPointsGiveTheRimBackForAnyTilt)
{
    for (const double tilt : {-35.0, 0.0, 20.0, 60.0, 85.0}) {
        for (const double yaw : {-25.0, 0.0, 12.0}) {
            SCOPED_TRACE(testing::Message() << "tilt " << tilt << " yaw " << yaw);
            Rim rim;
            rim.tiltDeg = tilt;
            rim.yawDeg = yaw;
            std::string error;
            const auto fit = fitRim(rim.points(9), kLimits, error);
            ASSERT_TRUE(fit.has_value()) << error;
            EXPECT_LE(length(fit->center - rim.center), 1e-5f);
            EXPECT_LE(angleDeg(fit->axis, rim.axis()), 0.01);
            EXPECT_NEAR(fit->radiusM, rim.radius, 1e-5);
            EXPECT_LT(fit->rmsM, 1e-5);
            EXPECT_NEAR(length(fit->axis), 1.0f, 1e-5f);
            EXPECT_LT(fit->axis.z, 0.0f);
            EXPECT_NEAR(fit->arcDeg, 320.0, 0.1);
        }
    }
}

// The refinement: no circle near the fitted one has a smaller error.
TEST(WheelCalibration, UT20_TheFitHasTheLeastError)
{
    const Rim rim;
    const std::vector<Vec3> points = withNoise(rim.points(10, 250.0), 0.003, 7);
    std::string error;
    const auto fit = fitRim(points, kLimits, error);
    ASSERT_TRUE(fit.has_value()) << error;
    const auto rms = [&points](Vec3 center, Vec3 axis, double radius) {
        double sum = 0.0;
        for (const Vec3& p : points) {
            const Vec3 d = p - center;
            const double along = dot(d, axis);
            const double out = length(d - axis * static_cast<float>(along)) - radius;
            sum += along * along + out * out;
        }
        return std::sqrt(sum / static_cast<double>(points.size()));
    };
    const double best = rms(fit->center, fit->axis, fit->radiusM);
    EXPECT_NEAR(best, fit->rmsM, 1e-6);
    EXPECT_LT(best, rms(rim.center, rim.axis(), rim.radius));
    for (const Vec3 step : {Vec3{0.0005f, 0, 0}, Vec3{0, 0.0005f, 0}, Vec3{0, 0, 0.0005f}}) {
        EXPECT_LT(best, rms(fit->center + step, fit->axis, fit->radiusM));
        EXPECT_LT(best, rms(fit->center - step, fit->axis, fit->radiusM));
    }
    EXPECT_LT(best, rms(fit->center, fit->axis, fit->radiusM + 0.0005));
    EXPECT_LT(best, rms(fit->center, fit->axis, fit->radiusM - 0.0005));
    for (const Vec3 about : {Vec3{1, 0, 0}, Vec3{0, 1, 0}}) {
        for (const float angle : {-0.005f, 0.005f}) {
            EXPECT_LT(best, rms(fit->center, rotate(fromAxisAngle(about, angle), fit->axis), fit->radiusM));
        }
    }
}

TEST(WheelCalibration, UT20_RefusesPointsThatGiveNoRimAndSaysWhy)
{
    const Rim rim;
    std::string error;
    EXPECT_FALSE(fitRim({}, kLimits, error).has_value());
    EXPECT_FALSE(fitRim(rim.points(7), kLimits, error).has_value());
    EXPECT_NE(error.find("at least 8 points, there are 7"), std::string::npos) << error;

    RimFitLimits none = kLimits;
    none.minPoints = 0;
    EXPECT_FALSE(fitRim(rim.points(2), none, error).has_value());
    EXPECT_NE(error.find("at least 3 points"), std::string::npos) << error;

    std::vector<Vec3> line;
    for (int k = 0; k < 10; ++k) {
        line.push_back({0.03f * static_cast<float>(k), -0.3f, -0.4f});
    }
    EXPECT_FALSE(fitRim(line, kLimits, error).has_value());
    EXPECT_NE(error.find("one line"), std::string::npos) << error;
    EXPECT_FALSE(fitRim(std::vector<Vec3>(10, Vec3{0.1f, 0.2f, 0.3f}), kLimits, error).has_value());

    EXPECT_FALSE(fitRim(rim.points(12, 150.0), kLimits, error).has_value());
    EXPECT_NE(error.find("150 degrees"), std::string::npos) << error;

    Rim wide;
    wide.radius = 0.3;
    EXPECT_FALSE(fitRim(wide.points(12), kLimits, error).has_value());
    EXPECT_NE(error.find("30.0 cm"), std::string::npos) << error;

    std::vector<Vec3> off = rim.points(12);
    off[4] = off[4] + Vec3{0.0f, 0.06f, 0.05f};
    EXPECT_FALSE(fitRim(off, kLimits, error).has_value());
    EXPECT_NE(error.find("off a circle"), std::string::npos) << error;

    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        std::vector<Vec3> points = rim.points(12);
        points[3].y = bad;
        EXPECT_FALSE(fitRim(points, kLimits, error).has_value());
        EXPECT_FALSE(error.empty());
    }
}

// The torus mask made from the fit lies on the rim: its axis is the rim's, towards the
// driver, and its local X is level and points right.
TEST(WheelCalibration, UT20_RimPosePutsATorusOnTheRim)
{
    const Rim rim;
    std::string error;
    const auto fit = fitRim(rim.points(12), kLimits, error);
    ASSERT_TRUE(fit.has_value()) << error;
    const Pose pose = rimPose(*fit);
    EXPECT_NEAR(norm(pose.orientation), 1.0f, 1e-5f);
    EXPECT_LE(angleDeg(rotate(pose.orientation, {0, 1, 0}), -fit->axis), 0.01);
    const Vec3 right = rotate(pose.orientation, {1, 0, 0});
    EXPECT_NEAR(right.y, 0.0f, 1e-5f);
    EXPECT_GT(right.x, 0.9f);

    Mesh mesh;
    ASSERT_TRUE(appendTorus(mesh, Torus{pose, fit->radiusM, 0.0001f}, 64, 8));
    for (const Vec3& v : mesh.positions) {
        const Vec3 d = v - rim.center;
        const float along = dot(d, rim.axis());
        ASSERT_NEAR(along, 0.0f, 0.0002f);
        ASSERT_NEAR(length(d - rim.axis() * along), rim.radius, 0.0002);
    }

    RimFit flat = *fit;
    flat.axis = {0, -1, 0};
    const Pose level = rimPose(flat);
    EXPECT_LE(angleDeg(rotate(level.orientation, {0, 1, 0}), {0, 1, 0}), 0.01);
    EXPECT_LE(angleDeg(rotate(level.orientation, {1, 0, 0}), {1, 0, 0}), 0.01);
}

// Holds still at p from start for seconds at 90 Hz; how many points were added.
int hold(RimSampler& sampler, Vec3 p, double start, double seconds)
{
    int added = 0;
    const int frames = static_cast<int>(seconds * 90.0);
    for (int k = 0; k <= frames; ++k) {
        const float shake = (k % 2 == 0 ? 0.001f : -0.001f);
        added += sampler.update(p + Vec3{shake, 0, 0}, start + k / 90.0) ? 1 : 0;
    }
    return added;
}

TEST(WheelCalibration, UT20_SamplerAddsOnePointPerStillHand)
{
    const Rim rim;
    RimSampler sampler(kSampler);
    EXPECT_EQ(hold(sampler, rim.at(0), 0.0, 0.5), 0) << "held too short";
    EXPECT_EQ(hold(sampler, rim.at(90), 1.0, 3.0), 1) << "one place is one point";
    ASSERT_EQ(sampler.points().size(), 1u);
    EXPECT_LE(length(sampler.points()[0] - rim.at(90)), 0.0005f);
    EXPECT_EQ(hold(sampler, rim.at(95), 5.0, 2.0), 0) << "13 mm from the first point";
    EXPECT_EQ(hold(sampler, rim.at(120), 8.0, 2.0), 1);
}

TEST(WheelCalibration, UT20_SamplerAddsNothingWhileTheHandMovesOrIsLost)
{
    const Rim rim;
    RimSampler sampler(kSampler);
    for (int k = 0; k < 360; ++k) {
        ASSERT_FALSE(sampler.update(rim.at(k), k / 90.0));  // 24 cm a second
    }
    // A hand that is lost halfway starts its hold again.
    EXPECT_EQ(hold(sampler, rim.at(0), 10.0, 0.4), 0);
    EXPECT_FALSE(sampler.update(std::nullopt, 10.45));
    EXPECT_EQ(hold(sampler, rim.at(0), 10.5, 0.4), 0);
    EXPECT_FALSE(sampler.update(Vec3{std::nanf(""), 0, 0}, 10.95));
    EXPECT_EQ(hold(sampler, rim.at(0), 9.0, 0.4), 0) << "time went back";
    EXPECT_TRUE(sampler.points().empty());
}

TEST(WheelCalibration, UT20_SamplerKeysAddTakeBackAndClear)
{
    const Rim rim;
    RimSampler sampler(kSampler);
    EXPECT_FALSE(sampler.addNow()) << "no hand yet";
    EXPECT_FALSE(sampler.undo());
    sampler.update(rim.at(0), 0.0);
    EXPECT_TRUE(sampler.addNow());
    sampler.update(std::nullopt, 0.1);
    EXPECT_FALSE(sampler.addNow());

    EXPECT_EQ(hold(sampler, rim.at(60), 1.0, 1.0), 1);
    EXPECT_TRUE(sampler.undo());
    EXPECT_EQ(sampler.points().size(), 1u);
    EXPECT_EQ(hold(sampler, rim.at(60), 2.5, 2.0), 0) << "the point just taken back doesn't return by itself";
    EXPECT_EQ(hold(sampler, rim.at(120), 5.0, 1.0), 1);
    EXPECT_EQ(hold(sampler, rim.at(60), 7.0, 1.0), 1) << "the hand had left it";

    sampler.clear();
    EXPECT_TRUE(sampler.points().empty());
}

TEST(WheelCalibration, UT20_SamplerStopsAtMaxPoints)
{
    const Rim rim;
    RimSamplerSettings settings = kSampler;
    settings.maxPoints = 2;
    RimSampler sampler(settings);
    EXPECT_EQ(hold(sampler, rim.at(0), 0.0, 1.0), 1);
    EXPECT_FALSE(sampler.full());
    EXPECT_EQ(hold(sampler, rim.at(60), 2.0, 1.0), 1);
    EXPECT_TRUE(sampler.full());
    EXPECT_EQ(hold(sampler, rim.at(120), 4.0, 1.0), 0);
    EXPECT_FALSE(sampler.addNow());
    EXPECT_EQ(sampler.points().size(), 2u);
}
}  // namespace
