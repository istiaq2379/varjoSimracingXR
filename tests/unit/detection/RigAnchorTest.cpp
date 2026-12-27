// UT-11 and UT-12: Anchoring (SR-04, IF-04).
// Plan rows:
//   UT-11 "Shift local space the way a recentre does" -> "Rig world pose unchanged".
//   UT-12 "Press the centre key, save, reload" -> "Same rig pose within 0.1 mm; a
//   damaged file is refused".
//
// Written from docs/plan/m5-locked-to-the-rig-and-menu.md (Part A), the two rows in
// docs/v-model/phase-2.md, src/detection/README.md and the API described in
// src/detection/Anchoring/RigAnchor.h. Not from RigAnchor.cpp.
//
// How UT-11 measures "world": the test keeps the truth in room space (the anchor space)
// in double, with its own quaternion math, so an error shared with RigMath.h would show.
// Only the poses a runtime would report are handed to RigAnchor, as floats, and the rig
// pose it returns is mapped back to the room and compared there.
//
// Comparisons use the rig's origin and points 1 m from it along each axis, so an error in
// orientation counts as well as one in position.

#include <gtest/gtest.h>

#include "RigAnchor.h"
#include "RigMath.h"

#include <algorithm>
#include <atomic>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <locale>
#include <new>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// --- Allocation counter (as in MaskGeometryTest.cpp) --------------------------------
// Global operator new replaced for this test binary; it counts only while armed.
namespace
{
std::atomic<bool> g_countAllocations{false};
std::atomic<long> g_allocationCount{0};

void* countedAlloc(std::size_t size)
{
    if (g_countAllocations.load(std::memory_order_relaxed)) {
        g_allocationCount.fetch_add(1, std::memory_order_relaxed);
    }
    void* p = std::malloc(size == 0 ? 1 : size);
    if (p == nullptr) {
        throw std::bad_alloc();
    }
    return p;
}
}  // namespace

void* operator new(std::size_t size) { return countedAlloc(size); }
void* operator new[](std::size_t size) { return countedAlloc(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace srxr::detection;

namespace
{
constexpr double kDeg = 3.14159265358979323846 / 180.0;

// UT-11 "unchanged": 20 micrometres. Float poses a few metres apart round at about a
// micrometre, so this leaves room for that and nothing else.
constexpr double kUnchangedM = 20e-6;
// UT-12, the plan's row: 0.1 mm.
constexpr double kReloadM = 1e-4;

const float kNaN = std::numeric_limits<float>::quiet_NaN();
const float kInf = std::numeric_limits<float>::infinity();

// --- The test's own math, in double --------------------------------------------------

struct V {
    double x = 0, y = 0, z = 0;
};
struct Q {
    double x = 0, y = 0, z = 0, w = 1;
};
struct P {  // local to parent: p = q * local + t
    Q q;
    V t;
};

Q mul(const Q& a, const Q& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

// Rotation matrix form, on purpose not the cross product form RigMath.h uses.
V turn(const Q& q, const V& v)
{
    const double xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const double xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const double wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    return {(1 - 2 * (yy + zz)) * v.x + 2 * (xy - wz) * v.y + 2 * (xz + wy) * v.z,
            2 * (xy + wz) * v.x + (1 - 2 * (xx + zz)) * v.y + 2 * (yz - wx) * v.z,
            2 * (xz - wy) * v.x + 2 * (yz + wx) * v.y + (1 - 2 * (xx + yy)) * v.z};
}

V apply(const P& p, const V& v)
{
    const V r = turn(p.q, v);
    return {r.x + p.t.x, r.y + p.t.y, r.z + p.t.z};
}
P mul(const P& a, const P& b) { return {mul(a.q, b.q), apply(a, b.t)}; }
P inv(const P& p)
{
    const Q c{-p.q.x, -p.q.y, -p.q.z, p.q.w};
    const V r = turn(c, p.t);
    return {c, {-r.x, -r.y, -r.z}};
}

Q about(double x, double y, double z, double angle)
{
    const double s = std::sin(angle / 2);
    return {x * s, y * s, z * s, std::cos(angle / 2)};
}
// Yaw about +Y, then pitch about the turned +X, then roll about the turned Z.
Q ypr(double yawDeg, double pitchDeg = 0, double rollDeg = 0)
{
    return mul(mul(about(0, 1, 0, yawDeg * kDeg), about(1, 0, 0, pitchDeg * kDeg)), about(0, 0, 1, rollDeg * kDeg));
}

Pose toFloat(const P& p)
{
    return {{static_cast<float>(p.q.x), static_cast<float>(p.q.y), static_cast<float>(p.q.z), static_cast<float>(p.q.w)},
            {static_cast<float>(p.t.x), static_cast<float>(p.t.y), static_cast<float>(p.t.z)}};
}
P toDouble(const Pose& p)
{
    return {{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w},
            {p.position.x, p.position.y, p.position.z}};
}

::testing::AssertionResult closeTo(const P& actual, const P& expected, double tolM)
{
    for (const V& v : {V{0, 0, 0}, V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}}) {
        const V p = apply(actual, v), q = apply(expected, v);
        const double d = std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z));
        if (!(d <= tolM)) {  // also catches NaN
            return ::testing::AssertionFailure() << "off by " << d * 1000 << " mm, allowed " << tolM * 1000
                                                 << " mm, at local point " << v.x << " " << v.y << " " << v.z;
        }
    }
    return ::testing::AssertionSuccess();
}

::testing::AssertionResult sameBits(const Pose& a, const Pose& b)
{
    static_assert(sizeof(Pose) == 7 * sizeof(float));
    if (std::memcmp(&a, &b, sizeof(Pose)) == 0) {
        return ::testing::AssertionSuccess();
    }
    float x[7], y[7];
    std::memcpy(x, &a, sizeof(x));
    std::memcpy(y, &b, sizeof(y));
    auto r = ::testing::AssertionFailure();
    r << "poses differ (qx qy qz qw x y z):" << std::hexfloat;
    for (int i = 0; i < 7; ++i) {
        r << " " << x[i] << (std::memcmp(&x[i], &y[i], sizeof(float)) == 0 ? "" : " (against ");
        if (std::memcmp(&x[i], &y[i], sizeof(float)) != 0) {
            r << y[i] << ")";
        }
    }
    return r;
}

// --- A room with a headset and a game space that can jump ------------------------------

struct Room {
    P gameInRoom{ypr(35), {0.8, 0.2, -1.1}};             // where the game's space is
    P headInRoom{ypr(-20, -12, 6), {0.25, 1.15, -0.4}};  // where the driver's head is

    Pose anchorSpaceInGame() const { return toFloat(inv(gameInRoom)); }
    Pose headInGame() const { return toFloat(mul(inv(gameInRoom), headInRoom)); }
    // The rig pose the module returned, seen from the room.
    P toRoom(const Pose& rigInGame) const { return mul(gameInRoom, toDouble(rigInGame)); }

    // What a runtime does on a recentre: the game's space moves and turns about the
    // vertical. Nothing in the room moves.
    void recentreGameSpace(double yawDeg, V move) { gameInRoom = mul(P{ypr(yawDeg), move}, gameInRoom); }
};

// Where the rig belongs: the head's position, with the head's yaw only.
const P kRigInRoom{ypr(-20), {0.25, 1.15, -0.4}};

::testing::AssertionResult rigStaysPut(RigAnchor& anchor, const Room& room, const P& expected = kRigInRoom)
{
    const std::optional<Pose> rig = anchor.rigPoseInGame(room.anchorSpaceInGame());
    if (!rig) {
        return ::testing::AssertionFailure() << "no rig pose";
    }
    return closeTo(room.toRoom(*rig), expected, kUnchangedM);
}

struct NamedPose {
    std::string name;
    Pose pose;
};

// Every way a pose can be invalid: each component NaN or infinite, and a zero quaternion.
std::vector<NamedPose> invalidPoses()
{
    std::vector<NamedPose> out;
    const char* const names[7] = {"qx", "qy", "qz", "qw", "x", "y", "z"};
    for (int i = 0; i < 7; ++i) {
        for (float bad : {kNaN, kInf, -kInf}) {
            float f[7] = {0, 0, 0, 1, 0.1f, 0.2f, 0.3f};
            f[i] = bad;
            out.push_back({std::string(names[i]) + " " + std::to_string(bad),
                           Pose{{f[0], f[1], f[2], f[3]}, {f[4], f[5], f[6]}}});
        }
    }
    out.push_back({"zero quaternion", Pose{{0, 0, 0, 0}, {0.1f, 0.2f, 0.3f}}});
    return out;
}

const char kGoodText[] = R"({"version": 1, "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1]})";

// Refused with an error, and the error starts with the field (RigAnchor.h: "starting with
// the field where there is one").
::testing::AssertionResult refused(std::string_view text, const std::string& field = "")
{
    const AnchorParse r = anchorFromText(text);
    const std::string_view shown = text.substr(0, 200);
    if (r.anchor) {
        return ::testing::AssertionFailure() << "accepted: " << shown;
    }
    if (r.error.empty()) {
        return ::testing::AssertionFailure() << "refused without an error: " << shown;
    }
    if (r.error.compare(0, field.size(), field) != 0) {
        return ::testing::AssertionFailure()
               << "error \"" << r.error << "\" does not start with \"" << field << "\" for: " << shown;
    }
    return ::testing::AssertionSuccess();
}

std::string withVersion(const std::string& v)
{
    return "{\"version\": " + v + ", \"position_m\": [0.25, 1.1, -0.4], \"orientation\": [0, 0, 0, 1]}";
}
std::string withPosition(const std::string& p)
{
    return "{\"version\": 1, \"position_m\": " + p + ", \"orientation\": [0, 0, 0, 1]}";
}
std::string withOrientation(const std::string& q)
{
    return "{\"version\": 1, \"position_m\": [0.25, 1.1, -0.4], \"orientation\": " + q + "}";
}
}  // namespace

// --- UT-11: a recentre leaves the rig where it is -------------------------------------

TEST(RigAnchor, UT11_CentreKeyPutsTheRigAtTheLevelHeadPose)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    ASSERT_TRUE(anchor.isSet());
    ASSERT_TRUE(anchor.anchor().has_value());
    EXPECT_TRUE(closeTo(toDouble(*anchor.anchor()), kRigInRoom, kUnchangedM));
    EXPECT_TRUE(rigStaysPut(anchor, room));
}

TEST(RigAnchor, UT11_GameSpaceJumpLeavesTheRigInPlace)
{
    struct Jump {
        double yawDeg;
        V move;
    };
    for (const Jump& j : {Jump{0, {0.5, 0, -0.3}}, Jump{25, {0, 0, 0}}, Jump{-140, {1.5, -0.4, 2.0}},
                          Jump{180, {-2.0, 1.2, 0.1}}, Jump{0.5, {0.001, 0.001, 0.001}}}) {
        SCOPED_TRACE(::testing::Message() << "yaw " << j.yawDeg << " move " << j.move.x << " " << j.move.y << " "
                                          << j.move.z);
        Room room;
        RigAnchor anchor;
        ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
        const std::optional<Pose> before = anchor.rigPoseInGame(room.anchorSpaceInGame());
        ASSERT_TRUE(before.has_value());
        room.recentreGameSpace(j.yawDeg, j.move);
        EXPECT_TRUE(rigStaysPut(anchor, room));
        // The jump was real: the pose from before it would now be wrong in the room.
        EXPECT_FALSE(closeTo(room.toRoom(*before), kRigInRoom, kUnchangedM));
    }
}

TEST(RigAnchor, UT11_SeveralJumpsInARowDoNotAddUp)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    for (int i = 0; i < 5; ++i) {
        room.recentreGameSpace(37, {0.3, -0.05, 0.2});
        ASSERT_TRUE(rigStaysPut(anchor, room)) << "after chained jump " << i + 1;
    }
    // Many more, each landing within a few metres, as in a room.
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> yaw(-180, 180), at(-2, 2);
    for (int i = 0; i < 1000; ++i) {
        room.gameInRoom = P{ypr(yaw(rng)), {at(rng), at(rng), at(rng)}};
        ASSERT_TRUE(rigStaysPut(anchor, room)) << "after jump " << i + 1;
    }
}

TEST(RigAnchor, UT11_CentreKeyAfterAJumpUsesTheNewHeadPose)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    room.recentreGameSpace(-70, {0.6, 0.1, 0.9});
    room.headInRoom = P{ypr(48, 20, -9), {-0.3, 1.05, 0.7}};
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    const P moved{ypr(48), {-0.3, 1.05, 0.7}};
    EXPECT_TRUE(rigStaysPut(anchor, room, moved));
    room.recentreGameSpace(15, {-0.2, 0, 0.4});
    EXPECT_TRUE(rigStaysPut(anchor, room, moved));
}

TEST(RigAnchor, UT11_PitchAndRollAreDropped)
{
    for (double yawDeg : {-170.0, -90.0, -20.0, 0.0, 45.0, 90.0, 179.0}) {
        for (double pitchDeg : {-80.0, -30.0, 0.0, 30.0, 80.0}) {
            for (double rollDeg : {-60.0, 0.0, 25.0}) {
                SCOPED_TRACE(::testing::Message() << "yaw " << yawDeg << " pitch " << pitchDeg << " roll " << rollDeg);
                const V at{0.25, 1.15, -0.4};
                const P level{ypr(yawDeg), at};
                const std::optional<Pose> direct = levelHeadPose(toFloat(P{ypr(yawDeg, pitchDeg, rollDeg), at}));
                ASSERT_TRUE(direct.has_value());
                EXPECT_TRUE(closeTo(toDouble(*direct), level, kUnchangedM));

                Room room;
                room.headInRoom = P{ypr(yawDeg, pitchDeg, rollDeg), at};
                RigAnchor anchor;
                ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
                EXPECT_TRUE(rigStaysPut(anchor, room, level));
            }
        }
    }
}

TEST(RigAnchor, UT11_LookingStraightUpOrDownGivesYawZero)
{
    for (double pitchDeg : {-90.0, 90.0}) {
        for (double yawDeg : {0.0, 40.0}) {
            SCOPED_TRACE(::testing::Message() << "pitch " << pitchDeg << " yaw " << yawDeg);
            const std::optional<Pose> level = levelHeadPose(toFloat(P{ypr(yawDeg, pitchDeg), {0.1, 1.2, 0.3}}));
            ASSERT_TRUE(level.has_value());
            EXPECT_TRUE(closeTo(toDouble(*level), P{ypr(0), {0.1, 1.2, 0.3}}, kUnchangedM));
        }
    }
}

TEST(RigAnchor, UT11_RigIsLevelToTheRoomWhenGameSpaceIsTilted)
{
    Room room;
    room.gameInRoom = P{ypr(35, 10, -7), {0.8, 0.2, -1.1}};
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    EXPECT_TRUE(rigStaysPut(anchor, room));
}

TEST(RigAnchor, UT11_HeadMotionDoesNotMoveTheRig)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    const std::optional<Pose> first = anchor.rigPoseInGame(room.anchorSpaceInGame());
    ASSERT_TRUE(first.has_value());
    const auto headAt = [](int i) {
        return P{ypr(0.9 * i, 30 * std::sin(0.1 * i), 10 * std::cos(0.1 * i)), {0.25 + 0.2 * std::sin(0.05 * i), 1.15, -0.4}};
    };
    // Game space stays while the head moves: the very same rig pose every frame.
    for (int i = 0; i < 200; ++i) {
        room.headInRoom = headAt(i);
        const std::optional<Pose> rig = anchor.rigPoseInGame(room.anchorSpaceInGame());
        ASSERT_TRUE(rig.has_value());
        ASSERT_TRUE(sameBits(*rig, *first)) << "frame " << i;
    }
    // A game space that travels with the head: the rig still stays in the room.
    for (int i = 0; i < 200; ++i) {
        room.gameInRoom = headAt(i);
        ASSERT_TRUE(rigStaysPut(anchor, room)) << "frame " << i;
    }
}

// --- UT-11: tracking lost --------------------------------------------------------------

TEST(RigAnchor, UT11_TrackingLostHoldsTheRigAndComesBack)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    const std::optional<Pose> before = anchor.rigPoseInGame(room.anchorSpaceInGame());
    ASSERT_TRUE(before.has_value());
    for (int i = 0; i < 100; ++i) {
        const std::optional<Pose> held = anchor.rigPoseInGame(std::nullopt);
        ASSERT_TRUE(held.has_value()) << "lost frame " << i;
        ASSERT_TRUE(sameBits(*held, *before));
    }
    EXPECT_TRUE(rigStaysPut(anchor, room));
}

TEST(RigAnchor, UT11_HoldUsesTheLastLocatedFrame)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    ASSERT_TRUE(rigStaysPut(anchor, room));
    room.recentreGameSpace(60, {0.4, 0, 0.4});
    ASSERT_TRUE(rigStaysPut(anchor, room));
    const std::optional<Pose> held = anchor.rigPoseInGame(std::nullopt);
    ASSERT_TRUE(held.has_value());
    EXPECT_TRUE(closeTo(room.toRoom(*held), kRigInRoom, kUnchangedM));
}

TEST(RigAnchor, UT11_JumpWhileLostIsRightAgainOnTheFirstLocatedFrame)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    const std::optional<Pose> before = anchor.rigPoseInGame(room.anchorSpaceInGame());
    ASSERT_TRUE(before.has_value());
    const Pose stored = *anchor.anchor();
    room.recentreGameSpace(-55, {0.7, 0.1, -0.2});
    // Not told about the jump, it holds the old pose (documented in RigAnchor.h).
    const std::optional<Pose> held = anchor.rigPoseInGame(std::nullopt);
    ASSERT_TRUE(held.has_value());
    EXPECT_TRUE(sameBits(*held, *before));
    EXPECT_TRUE(sameBits(*anchor.anchor(), stored));
    EXPECT_TRUE(rigStaysPut(anchor, room));
}

TEST(RigAnchor, UT11_ForgetHeldPoseGivesNoPoseUntilLocated)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    ASSERT_TRUE(rigStaysPut(anchor, room));
    const Pose stored = *anchor.anchor();

    ASSERT_TRUE(anchor.rigPoseInGame(std::nullopt).has_value());
    room.recentreGameSpace(-55, {0.7, 0.1, -0.2});
    anchor.forgetHeldPose();
    for (int i = 0; i < 5; ++i) {
        EXPECT_FALSE(anchor.rigPoseInGame(std::nullopt).has_value()) << "lost frame " << i;
    }
    ASSERT_TRUE(anchor.isSet());
    EXPECT_TRUE(sameBits(*anchor.anchor(), stored));

    EXPECT_TRUE(rigStaysPut(anchor, room));
    // Holding works again from there.
    const std::optional<Pose> held = anchor.rigPoseInGame(std::nullopt);
    ASSERT_TRUE(held.has_value());
    EXPECT_TRUE(closeTo(room.toRoom(*held), kRigInRoom, kUnchangedM));
}

TEST(RigAnchor, UT11_ForgetHeldPoseWhileLocatedChangesNothing)
{
    Room room;
    RigAnchor anchor;
    anchor.forgetHeldPose();  // nothing held yet
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    ASSERT_TRUE(rigStaysPut(anchor, room));
    room.recentreGameSpace(20, {0.1, 0, 0.1});
    anchor.forgetHeldPose();
    EXPECT_TRUE(rigStaysPut(anchor, room));
}

// --- UT-11: not set, not located, invalid ----------------------------------------------

TEST(RigAnchor, UT11_NoRigPoseWhileNoAnchorIsSet)
{
    Room room;
    RigAnchor anchor;
    EXPECT_FALSE(anchor.isSet());
    EXPECT_FALSE(anchor.anchor().has_value());
    EXPECT_FALSE(anchor.rigPoseInGame(std::nullopt).has_value());
    EXPECT_FALSE(anchor.rigPoseInGame(room.anchorSpaceInGame()).has_value());
    EXPECT_FALSE(anchor.rigPoseInGame(std::nullopt).has_value());
    EXPECT_FALSE(anchor.isSet());
}

TEST(RigAnchor, UT11_NoRigPoseWhileAnchorSpaceWasNeverLocated)
{
    RigAnchor anchor;
    ASSERT_TRUE(anchor.set(toFloat(kRigInRoom)));
    EXPECT_TRUE(anchor.isSet());
    EXPECT_FALSE(anchor.rigPoseInGame(std::nullopt).has_value());
    for (const NamedPose& bad : invalidPoses()) {
        EXPECT_FALSE(anchor.rigPoseInGame(bad.pose).has_value()) << bad.name;
    }
    EXPECT_TRUE(rigStaysPut(anchor, Room{}));
}

TEST(RigAnchor, UT11_AnchorSpaceLocatedBeforeTheAnchorIsSetIsHeld)
{
    // RigAnchor.h: "Call it every frame, also before an anchor is set."
    Room room;
    RigAnchor anchor;
    EXPECT_FALSE(anchor.rigPoseInGame(room.anchorSpaceInGame()).has_value());
    ASSERT_TRUE(anchor.set(toFloat(kRigInRoom)));
    const std::optional<Pose> held = anchor.rigPoseInGame(std::nullopt);
    ASSERT_TRUE(held.has_value());
    EXPECT_TRUE(closeTo(room.toRoom(*held), kRigInRoom, kUnchangedM));
}

TEST(RigAnchor, UT11_InvalidInputKeepsTheOldAnchor)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    const Pose stored = *anchor.anchor();
    // A valid pose elsewhere, so that a half-used call would show.
    Room other;
    other.headInRoom = P{ypr(100), {-1, 1, 1}};

    for (const NamedPose& bad : invalidPoses()) {
        SCOPED_TRACE(bad.name);
        EXPECT_FALSE(levelHeadPose(bad.pose).has_value());
        EXPECT_FALSE(anchor.recenter(bad.pose, other.anchorSpaceInGame()));
        EXPECT_FALSE(anchor.recenter(other.headInGame(), bad.pose));
        EXPECT_FALSE(anchor.recenter(bad.pose, bad.pose));
        EXPECT_FALSE(anchor.set(bad.pose));
        ASSERT_TRUE(anchor.isSet());
        EXPECT_TRUE(sameBits(*anchor.anchor(), stored));
        EXPECT_TRUE(rigStaysPut(anchor, room));

        RigAnchor fresh;
        EXPECT_FALSE(fresh.recenter(bad.pose, room.anchorSpaceInGame()));
        EXPECT_FALSE(fresh.recenter(room.headInGame(), bad.pose));
        EXPECT_FALSE(fresh.set(bad.pose));
        EXPECT_FALSE(fresh.isSet());
        EXPECT_FALSE(fresh.anchor().has_value());
    }
}

TEST(RigAnchor, UT11_InvalidAnchorSpaceCountsAsNotLocated)
{
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.recenter(room.headInGame(), room.anchorSpaceInGame()));
    const std::optional<Pose> before = anchor.rigPoseInGame(room.anchorSpaceInGame());
    ASSERT_TRUE(before.has_value());
    for (const NamedPose& bad : invalidPoses()) {
        SCOPED_TRACE(bad.name);
        const std::optional<Pose> held = anchor.rigPoseInGame(bad.pose);
        ASSERT_TRUE(held.has_value());
        EXPECT_TRUE(sameBits(*held, *before));
    }
    anchor.forgetHeldPose();
    for (const NamedPose& bad : invalidPoses()) {
        EXPECT_FALSE(anchor.rigPoseInGame(bad.pose).has_value()) << bad.name;
    }
}

TEST(RigAnchor, UT11_SetAnchorIsUsedAsItIsNotLevelled)
{
    const P tilted{ypr(30, 15, -8), {0.4, 0.9, -0.6}};
    Room room;
    RigAnchor anchor;
    ASSERT_TRUE(anchor.set(toFloat(tilted)));
    EXPECT_TRUE(rigStaysPut(anchor, room, tilted));
    room.recentreGameSpace(80, {0.3, 0, 0.3});
    EXPECT_TRUE(rigStaysPut(anchor, room, tilted));
}

// --- UT-11: per-frame path --------------------------------------------------------------

TEST(RigAnchor, UT11_MembersDoNotAllocate)
{
    static_assert(noexcept(std::declval<RigAnchor&>().rigPoseInGame(std::declval<const std::optional<Pose>&>())));
    static_assert(noexcept(std::declval<RigAnchor&>().recenter(std::declval<const Pose&>(), std::declval<const Pose&>())));
    static_assert(noexcept(std::declval<RigAnchor&>().set(std::declval<const Pose&>())));
    static_assert(noexcept(std::declval<RigAnchor&>().forgetHeldPose()));

    // The counter works in this binary.
    g_allocationCount = 0;
    g_countAllocations = true;
    ::operator delete(::operator new(16));
    g_countAllocations = false;
    ASSERT_EQ(g_allocationCount.load(), 1);

    Room room;
    const Pose head = room.headInGame();
    const Pose spaceA = room.anchorSpaceInGame();
    room.recentreGameSpace(40, {0.2, 0, 0.2});
    const Pose spaceB = room.anchorSpaceInGame();
    const Pose saved = toFloat(kRigInRoom);
    const Pose bad{{0, 0, 0, 0}, {0, 0, 0}};

    // No warm-up: the first call must not allocate either.
    int posed = 0;
    bool ok = true;
    g_allocationCount = 0;
    g_countAllocations = true;
    {
        RigAnchor anchor;
        posed += anchor.rigPoseInGame(spaceA).has_value() ? 1 : 0;  // not set: no pose
        ok = anchor.recenter(head, spaceA) && ok;
        for (int frame = 0; frame < 100; ++frame) {
            posed += anchor.rigPoseInGame(frame % 2 ? spaceA : spaceB).has_value() ? 1 : 0;
            posed += anchor.rigPoseInGame(std::nullopt).has_value() ? 1 : 0;
            posed += anchor.rigPoseInGame(bad).has_value() ? 1 : 0;
        }
        ok = anchor.set(saved) && ok;
        ok = !anchor.set(bad) && ok;
        anchor.forgetHeldPose();
        posed += anchor.rigPoseInGame(std::nullopt).has_value() ? 1 : 0;  // forgotten: no pose
    }
    g_countAllocations = false;

    EXPECT_TRUE(ok);
    EXPECT_EQ(posed, 300);
    EXPECT_EQ(g_allocationCount.load(), 0) << "heap allocations on the per-frame path";
}

// --- UT-12: save and reload --------------------------------------------------------------

TEST(RigAnchorText, UT12_CentreSaveReloadGivesTheSameRigPose)
{
    std::mt19937 rng(12);
    std::uniform_real_distribution<double> yaw(-180, 180), tilt(-40, 40), at(-3, 3);
    for (int i = 0; i < 500; ++i) {
        SCOPED_TRACE(i);
        // First session: press the key, save.
        Room room;
        room.gameInRoom = P{ypr(yaw(rng)), {at(rng), at(rng), at(rng)}};
        room.headInRoom = P{ypr(yaw(rng), tilt(rng), tilt(rng)), {at(rng), at(rng), at(rng)}};
        RigAnchor first;
        ASSERT_TRUE(first.recenter(room.headInGame(), room.anchorSpaceInGame()));
        const std::optional<Pose> rigBefore = first.rigPoseInGame(room.anchorSpaceInGame());
        ASSERT_TRUE(rigBefore.has_value());
        const P before = room.toRoom(*rigBefore);
        const std::optional<std::string> text = anchorToText(*first.anchor());
        ASSERT_TRUE(text.has_value());

        // Second session: the game's space starts somewhere else.
        const AnchorParse loaded = anchorFromText(*text);
        ASSERT_TRUE(loaded.anchor.has_value()) << loaded.error << " in " << *text;
        RigAnchor second;
        ASSERT_TRUE(second.set(*loaded.anchor));
        room.gameInRoom = P{ypr(yaw(rng)), {at(rng), at(rng), at(rng)}};
        const std::optional<Pose> rigAfter = second.rigPoseInGame(room.anchorSpaceInGame());
        ASSERT_TRUE(rigAfter.has_value());
        ASSERT_TRUE(closeTo(room.toRoom(*rigAfter), before, kReloadM));
    }
}

TEST(RigAnchorText, UT12_FloatsComeBackBitForBit)
{
    using Limits = std::numeric_limits<float>;
    std::vector<Pose> poses{
        Pose{},
        Pose{{0, 0, 0, 1}, {0.1f, -0.0f, 1.0f / 3.0f}},
        Pose{{0, 1, 0, 0}, {Limits::max(), Limits::lowest(), Limits::min()}},
        Pose{{0, 0, 0, -1}, {Limits::denorm_min(), 16777216.0f, -1e-7f}},
    };
    std::mt19937 rng(1212);
    std::normal_distribution<float> n;
    std::uniform_real_distribution<float> exponent(-30, 30);
    for (int i = 0; i < 5000; ++i) {
        poses.push_back({{n(rng), n(rng), n(rng), n(rng)},
                         {n(rng), n(rng) * std::pow(10.0f, exponent(rng)), n(rng) * 1e-3f}});
    }
    int differ = 0;
    for (const Pose& p : poses) {
        RigAnchor a;
        ASSERT_TRUE(a.set(p));  // the module's own unit quaternion, which is what gets saved
        const std::optional<std::string> text = anchorToText(*a.anchor());
        ASSERT_TRUE(text.has_value());
        ASSERT_LE(text->size(), kMaxAnchorTextLength);
        const AnchorParse r = anchorFromText(*text);
        ASSERT_TRUE(r.anchor.has_value()) << r.error << " in " << *text;
        ASSERT_TRUE(r.error.empty()) << r.error;
        if (!sameBits(*r.anchor, *a.anchor()) && ++differ == 1) {
            EXPECT_TRUE(sameBits(*r.anchor, *a.anchor())) << "first difference, text " << *text;
        }
    }
    EXPECT_EQ(differ, 0) << "of " << poses.size() << " poses came back with other bits";
}

TEST(RigAnchorText, UT12_DoesNotDependOnTheLocale)
{
    struct CommaNumbers : std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
        char do_thousands_sep() const override { return '.'; }
        std::string do_grouping() const override { return "\3"; }
    };
    struct Restore {
        std::string c = std::setlocale(LC_ALL, nullptr);
        std::locale cpp;
        ~Restore()
        {
            std::locale::global(cpp);
            std::setlocale(LC_ALL, c.c_str());
        }
    } restore;

    const Pose pose{{0, 0.6f, 0, 0.8f}, {1234.5f, 1.1f, -0.4f}};
    const std::optional<std::string> plain = anchorToText(pose);
    ASSERT_TRUE(plain.has_value());
    std::locale::global(std::locale(std::locale::classic(), new CommaNumbers));
    bool cLocale = false;
    for (const char* name : {"de-DE", "de_DE.UTF-8", "de_DE"}) {
        cLocale = cLocale || std::setlocale(LC_ALL, name) != nullptr;
    }
    RecordProperty("german_c_locale", cLocale ? "yes" : "no");

    const std::optional<std::string> text = anchorToText(pose);
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ(*text, *plain);
    const AnchorParse r = anchorFromText(kGoodText);
    ASSERT_TRUE(r.anchor.has_value()) << r.error;
    EXPECT_EQ(r.anchor->position.x, 0.25f);
    EXPECT_EQ(r.anchor->position.y, 1.1f);
    EXPECT_EQ(r.anchor->position.z, -0.4f);
}

TEST(RigAnchorText, UT12_BadAnchorIsNeverWritten)
{
    for (const NamedPose& bad : invalidPoses()) {
        EXPECT_FALSE(anchorToText(bad.pose).has_value()) << bad.name;
    }
    // Only non-finite and zero are refused, so a longer quaternion is written, and what is
    // written must load again.
    const std::optional<std::string> text = anchorToText(Pose{{0, 1.2f, 0, 1.6f}, {1, 2, 3}});
    ASSERT_TRUE(text.has_value());
    const AnchorParse r = anchorFromText(*text);
    ASSERT_TRUE(r.anchor.has_value()) << r.error << " in " << *text;
    EXPECT_TRUE(closeTo(toDouble(*r.anchor), P{{0, 0.6, 0, 0.8}, {1, 2, 3}}, kReloadM));
}

// --- UT-12: what the reader accepts -----------------------------------------------------

TEST(RigAnchorText, UT12_ReadsTheDocumentedForm)
{
    const AnchorParse r = anchorFromText(kGoodText);
    ASSERT_TRUE(r.anchor.has_value()) << r.error;
    EXPECT_TRUE(r.error.empty());
    EXPECT_TRUE(sameBits(*r.anchor, Pose{{0, 0, 0, 1}, {0.25f, 1.1f, -0.4f}}));
}

TEST(RigAnchorText, UT12_FieldsInAnyOrderWithJsonWhitespace)
{
    for (const char* text : {R"({"orientation":[0,0,0,1],"version":1,"position_m":[0.25,1.1,-0.4]})",
                             "\r\n\t { \"position_m\"\n:\t[ 2.5e-1 ,\r\n1.1 , -4E-1 ] ,\n \"orientation\" : "
                             "[ 0 , 0 , 0 , 1 ] , \"version\" : 1 }\r\n"}) {
        const AnchorParse r = anchorFromText(text);
        ASSERT_TRUE(r.anchor.has_value()) << r.error;
        EXPECT_TRUE(sameBits(*r.anchor, Pose{{0, 0, 0, 1}, {0.25f, 1.1f, -0.4f}}));
    }
}

TEST(RigAnchorText, UT12_NearUnitQuaternionIsNormalised)
{
    struct Case {
        const char* text;
        Q unit;
    };
    const double h = std::sqrt(0.5);
    for (const Case& c : {Case{"[0, 0.7071, 0, 0.7071]", {0, h, 0, h}}, Case{"[0, 0, 0, 1.0009]", {0, 0, 0, 1}},
                          Case{"[0, 0, 0, 0.9991]", {0, 0, 0, 1}}}) {
        const AnchorParse r = anchorFromText(withOrientation(c.text));
        ASSERT_TRUE(r.anchor.has_value()) << r.error << " for " << c.text;
        EXPECT_NEAR(norm(r.anchor->orientation), 1.0f, 1e-6f);
        EXPECT_TRUE(closeTo(toDouble(*r.anchor), P{c.unit, {0.25, 1.1, -0.4}}, kUnchangedM)) << c.text;
    }
}

// --- UT-12: what the reader refuses -----------------------------------------------------

TEST(RigAnchorText, UT12_EveryTruncationIsRefused)
{
    const std::optional<std::string> written = anchorToText(toFloat(P{ypr(33), {0.123456, 1.2, -0.7}}));
    ASSERT_TRUE(written.has_value());
    for (const std::string& text : {std::string(kGoodText), *written}) {
        const std::size_t end = text.find_last_of('}');
        ASSERT_NE(end, std::string::npos);
        for (std::size_t n = 0; n <= end; ++n) {
            EXPECT_TRUE(refused(std::string_view(text).substr(0, n)));
        }
    }
}

TEST(RigAnchorText, UT12_DamagedTextIsRefused)
{
    const std::string good = kGoodText;
    const std::vector<std::string> texts{
        " ", "null", "1", "[]", "{}", "\"version\"", "garbage", good + "x", good + good, good + ",", "[" + good + "]",
        "\xEF\xBB\xBF" + good, good + std::string(1, '\0'), std::string(80, '\0'),
        R"({"version": 1, "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1],})",
        R"({"version": 1 "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1]})",
        R"({"version" 1, "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1]})",
        R"({version: 1, "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1]})",
        R"({'version': 1, 'position_m': [0.25, 1.1, -0.4], 'orientation': [0, 0, 0, 1]})",
        R"({"version": 1, /* c */ "position_m": [0.25, 1.1, -0.4], "orientation": [0, 0, 0, 1]})",
        "{\v\"version\": 1, \"position_m\": [0.25, 1.1, -0.4], \"orientation\": [0, 0, 0, 1]}",
    };
    for (const std::string& text : texts) {
        EXPECT_TRUE(refused(text));
    }
}

TEST(RigAnchorText, UT12_AnyChangedByteIsRefusedOrStillAValidAnchor)
{
    const std::string good = kGoodText;
    for (std::size_t i = 0; i < good.size(); ++i) {
        for (int b = 0; b < 256; ++b) {
            std::string text = good;
            text[i] = static_cast<char>(b);
            const AnchorParse r = anchorFromText(text);
            if (r.anchor) {
                ASSERT_TRUE(isFinite(*r.anchor)) << text;
                ASSERT_NEAR(norm(r.anchor->orientation), 1.0f, 1e-6f) << text;
                ASSERT_TRUE(r.error.empty()) << text;
            } else {
                ASSERT_FALSE(r.error.empty()) << text;
            }
        }
    }
}

TEST(RigAnchorText, UT12_MissingRepeatedAndUnknownFieldsAreRefused)
{
    const std::string v = R"("version": 1)", p = R"("position_m": [0, 0, 0])", q = R"("orientation": [0, 0, 0, 1])";
    const auto object = [](const std::vector<std::string>& fields) {
        std::string text;
        for (const std::string& f : fields) {
            text += (text.empty() ? "{" : ", ") + f;
        }
        return text + "}";
    };
    ASSERT_TRUE(anchorFromText(object({v, p, q})).anchor.has_value());

    EXPECT_TRUE(refused(object({p, q}), "version"));
    EXPECT_TRUE(refused(object({v, q}), "position_m"));
    EXPECT_TRUE(refused(object({v, p}), "orientation"));

    EXPECT_TRUE(refused(object({v, v, p, q}), "version"));
    EXPECT_TRUE(refused(object({v, p, p, q}), "position_m"));
    EXPECT_TRUE(refused(object({v, q, p, q}), "orientation"));

    EXPECT_TRUE(refused(object({v, p, q, R"("scale": 1)"}), "scale"));
    EXPECT_TRUE(refused(object({R"("yaw_deg": 5)", v, p, q}), "yaw_deg"));
    EXPECT_TRUE(refused(object({v, R"("Position_m": [0, 0, 0])", q}), "Position_m"));
}

TEST(RigAnchorText, UT12_OtherVersionsAreRefused)
{
    for (const char* v : {"0", "2", "-1", "10", "1.5", "4294967297", "1e99", "\"1\"", "true", "null", "[1]", "{}"}) {
        EXPECT_TRUE(refused(withVersion(v), "version"));
    }
}

TEST(RigAnchorText, UT12_WrongCountsAndTypesAreRefused)
{
    for (const char* p : {"[]", "[0, 0]", "[0, 0, 0, 0]", "0", "null", "\"0 0 0\"", "{}", "[0, null, 0]",
                          "[0, \"1\", 0]", "[0, true, 0]", "[[0, 0, 0]]", "[0, 0, 0,]", "[0,, 0]"}) {
        EXPECT_TRUE(refused(withPosition(p), "position_m"));
    }
    for (const char* q : {"[]", "[0, 0, 1]", "[0, 0, 0, 1, 0]", "1", "null", "\"0 0 0 1\"", "[0, 0, 0, null]",
                          "[0, 0, 0, \"1\"]"}) {
        EXPECT_TRUE(refused(withOrientation(q), "orientation"));
    }
}

TEST(RigAnchorText, UT12_NonFiniteAndMalformedNumbersAreRefused)
{
    for (const char* n : {"NaN", "nan", "nan(ind)", "Infinity", "-Infinity", "inf", "-inf", "1e39", "-1e39", "1e999",
                          "-1e999", "3.5e38", "+1", "01", ".5", "1.", "1e", "1e+", "-", "0x10", "1,5", "1.2.3", "1_0"}) {
        const std::string s = n;
        for (const std::string& p : {"[" + s + ", 0, 0]", "[0, " + s + ", 0]", "[0, 0, " + s + "]"}) {
            EXPECT_TRUE(refused(withPosition(p), "position_m"));
        }
        EXPECT_TRUE(refused(withOrientation("[0, 0, 0, " + s + "]"), "orientation"));
        EXPECT_TRUE(refused(withOrientation("[" + s + ", 0, 0, 1]"), "orientation"));
    }
}

TEST(RigAnchorText, UT12_NonUnitQuaternionsAreRefused)
{
    for (const char* q : {"[0, 0, 0, 0]", "[0, 0, 0, 2]", "[0, 0, 0, 0.5]", "[1, 1, 1, 1]", "[0, 0, 0, 1.0011]",
                          "[0, 0, 0, 0.9989]", "[0, 0.7071, 0, 0.7171]", "[1e30, 0, 0, 0]", "[1e-30, 0, 0, 0]"}) {
        EXPECT_TRUE(refused(withOrientation(q), "orientation"));
    }
}

TEST(RigAnchorText, UT12_OverLongTextIsRefused)
{
    std::string text = kGoodText;
    text.append(kMaxAnchorTextLength - text.size(), ' ');
    const AnchorParse longest = anchorFromText(text);
    EXPECT_TRUE(longest.anchor.has_value()) << longest.error;
    EXPECT_TRUE(refused(text + " "));
    EXPECT_TRUE(refused(text + std::string(1 << 20, ' ')));
    EXPECT_TRUE(refused(std::string(1 << 20, '[')));
    EXPECT_TRUE(refused(withPosition("[0, 0, 0." + std::string(2000, '0') + "]")));
}

TEST(RigAnchorText, UT12_ReaderAndWriterNeverThrow)
{
    static_assert(noexcept(anchorFromText(std::declval<const std::string_view&>())));
    static_assert(noexcept(anchorToText(std::declval<const Pose&>())));
    EXPECT_TRUE(refused(std::string_view()));
}
