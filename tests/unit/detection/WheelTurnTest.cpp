// UT-04 to UT-07: RigKinematics and WheelInput (M7; SR-03, IF-03).
// Written from the plan's rows, docs/plan/m6-m7-wheel.md (E1) and the two headers.

#include <gtest/gtest.h>

#include "RigKinematics.h"
#include "WheelAxis.h"

#include <cmath>

using namespace srxr::detection;

namespace
{
// A rim as the driver sees it: a torus whose axis (+Y) points back at them, then tilted.
Torus rimTilted(float tiltRad, Vec3 center)
{
    Torus rim;
    rim.pose.orientation = fromAxisAngle({1, 0, 0}, tiltRad) * fromAxisAngle({1, 0, 0}, static_cast<float>(kPi / 2));
    rim.pose.position = center;
    rim.majorRadius = 0.15f;
    rim.minorRadius = 0.02f;
    return rim;
}

double angleDeg(Vec3 a, Vec3 b) { return std::atan2(length(cross(a, b)), dot(a, b)) * 180.0 / kPi; }

void expectNear(Vec3 want, Vec3 got, float tolerance)
{
    EXPECT_LE(length(want - got), tolerance) << got.x << ", " << got.y << ", " << got.z;
}
}  // namespace

TEST(RigKinematics, UT04_HubAxisIsTheRimNormalAwayFromTheDriver)
{
    const WheelHub hub = hubFromRim(rimTilted(-0.35f, {0, -0.3f, -0.45f}));
    // The plane's normal, worked out by hand: (0, 0, -1) tilted -0.35 rad about X.
    const Vec3 normal{0.0f, -std::sin(0.35f), -std::cos(0.35f)};
    EXPECT_LE(angleDeg(normal, hub.axis), 0.1);
    EXPECT_NEAR(1.0f, length(hub.axis), 1e-6f);

    Torus turnedOver = rimTilted(-0.35f, {0, -0.3f, -0.45f});
    turnedOver.pose.orientation = turnedOver.pose.orientation * fromAxisAngle({1, 0, 0}, static_cast<float>(kPi));
    EXPECT_LE(angleDeg(normal, hubFromRim(turnedOver).axis), 0.1) << "the same rim, its torus the other way round";

    Torus flat;  // a bus wheel: axis straight up
    expectNear({0, -1, 0}, hubFromRim(flat).axis, 1e-6f);
}

TEST(RigKinematics, UT05_HubCentreMovesWithTheRim)
{
    const Vec3 before = hubFromRim(rimTilted(-0.35f, {0.01f, -0.3f, -0.45f})).center;
    const Vec3 after = hubFromRim(rimTilted(-0.35f, {0.01f, -0.25f, -0.45f})).center;
    expectNear({0, 0.05f, 0}, after - before, 1e-6f);
}

TEST(RigKinematics, UT06_SteeringTimesRangeAboutTheHub)
{
    EXPECT_NEAR(-450.0, steeringAngle(-1.0, 900.0) * 180.0 / kPi, 1e-9);
    EXPECT_EQ(0.0, steeringAngle(0.0, 900.0));
    EXPECT_NEAR(450.0, steeringAngle(1.0, 900.0) * 180.0 / kPi, 1e-9);

    // Upright wheel: a quarter turn right takes the top of the rim to the driver's right.
    const WheelHub upright = hubFromRim(rimTilted(0.0f, {0, -0.3f, -0.45f}));
    const float quarter = static_cast<float>(kPi / 2);
    expectNear({0.15f, -0.3f, -0.45f}, transformPoint(wheelTurn(upright, quarter), {0, -0.15f, -0.45f}), 1e-6f);
    expectNear({-0.15f, -0.3f, -0.45f}, transformPoint(wheelTurn(upright, -quarter), {0, -0.15f, -0.45f}), 1e-6f);

    // Tilted: the hub's points stay, every other keeps its distance and its place along the axis.
    const WheelHub hub = hubFromRim(rimTilted(-0.35f, {0.02f, -0.3f, -0.45f}));
    const Vec3 p{0.1f, -0.2f, -0.4f};
    for (const double steering : {-1.0, -0.3, 0.0, 0.7, 1.0}) {
        const Pose turn = wheelTurn(hub, static_cast<float>(steeringAngle(steering, 900.0)));
        expectNear(hub.center, transformPoint(turn, hub.center), 1e-6f);
        expectNear(hub.center + hub.axis * 0.1f, transformPoint(turn, hub.center + hub.axis * 0.1f), 1e-6f);
        const Vec3 moved = transformPoint(turn, p);
        EXPECT_NEAR(length(p - hub.center), length(moved - hub.center), 1e-6f);
        EXPECT_NEAR(dot(p - hub.center, hub.axis), dot(moved - hub.center, hub.axis), 1e-6f);
    }
    expectNear(p, transformPoint(wheelTurn(hub, 0.0f), p), 1e-7f);
}

TEST(WheelInput, UT07_RawAxisToMinusOneToOne)
{
    const WheelAxis axis{0, 32767, 65535};
    EXPECT_EQ(-1.0, normalisedAxis(axis, 0));
    EXPECT_EQ(0.0, normalisedAxis(axis, 32767));
    EXPECT_EQ(1.0, normalisedAxis(axis, 65535));
    EXPECT_EQ(-1.0, normalisedAxis(axis, -5000));
    EXPECT_EQ(1.0, normalisedAxis(axis, 70000));
    EXPECT_NEAR(0.5, normalisedAxis(axis, 32767 + 16384), 1e-9);

    const WheelAxis lopsided{-100, 0, 300};
    EXPECT_EQ(-0.5, normalisedAxis(lopsided, -50));
    EXPECT_EQ(0.5, normalisedAxis(lopsided, 150));

    EXPECT_EQ(0.0, normalisedAxis(WheelAxis{}, 7)) << "a device without a range never turns the masks";
    EXPECT_EQ(0.0, normalisedAxis(WheelAxis{100, 0, -100}, 7));
}
