// UT-13 HandMask: 26 valid joints, then all joints invalid -> capsules, then the fallback
// volume. UT-21 PoseFilter: a still point with jitter, then a fast move -> jitter cut at
// rest, lag under one frame at speed. Written from HandMask.h and PoseFilter.h.

#include <gtest/gtest.h>

#include "HandMask.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace
{
using namespace srxr::detection;

constexpr int64_t kFrameNs = 11'111'111;  // 90 Hz

HandMaskSettings settings()
{
    HandMaskSettings s;
    s.enabled = true;
    s.marginM = 0.01f;
    s.holdS = 0.3f;
    s.wheelGrowM = 0.06f;
    Torus rim;
    rim.pose = {fromAxisAngle({1, 0, 0}, 1.2f), {0.0f, 0.9f, -0.5f}};
    rim.majorRadius = 0.15f;
    rim.minorRadius = 0.02f;
    s.rim = rim;
    return s;
}

// A spread hand: five fingers fanning out from the wrist.
HandJoints hand(Vec3 wrist)
{
    HandJoints h;
    h.tracked = true;
    for (std::size_t j = 0; j < kHandJoints; ++j) {
        Vec3 p = wrist;
        if (j == 0) {
            p = wrist + Vec3{0.0f, 0.05f, 0.0f};
        } else if (j >= 2) {
            const bool thumb = j < 6;
            const int finger = thumb ? 0 : static_cast<int>(j - 6) / 5 + 1;
            const int along = thumb ? static_cast<int>(j) - 1 : static_cast<int>(j - 6) % 5 + 1;
            p = wrist + Vec3{0.02f * static_cast<float>(finger - 2), 0.03f * static_cast<float>(along), 0.004f * static_cast<float>(along * finger)};
        }
        h.joints[j] = {p, 0.01f, true};
    }
    return h;
}

float toSegment(Vec3 p, Vec3 a, Vec3 b)
{
    const Vec3 d = b - a;
    const float t = std::clamp(dot(p - a, d) / dot(d, d), 0.0f, 1.0f);
    return length(p - (a + d * t));
}

const Pose kRig{fromAxisAngle({0, 1, 0}, 0.7f), {0.3f, 0.1f, -0.2f}};

TEST(HandMaskTest, UT13_CapsulesAlongTheBonesThenTheRim)
{
    HandMask mask;
    const HandMaskSettings s = settings();
    std::array<HandJoints, 2> hands{hand({-0.2f, 1.0f, -0.4f}), hand({0.2f, 1.0f, -0.4f})};
    ASSERT_TRUE(mask.update(s, hands, 1, kRig));
    EXPECT_TRUE(mask.handShown(0) && mask.handShown(1));
    EXPECT_FALSE(mask.rimShown());
    ASSERT_EQ(HandMask::kShellVertices, mask.vertexCount());
    ASSERT_EQ(HandMask::kShellIndices, mask.indexCount());
    EXPECT_EQ(mask.indexCount(), mask.coreIndexCount());

    // Every vertex lies on its own capsule: 2 cm (radius and margin) from a bone.
    const uint32_t capsules = 2 * static_cast<uint32_t>(kHandBones);
    for (uint32_t c = 0; c < capsules; ++c) {
        const Vec3* v = &mask.positions()[c * HandMask::kCapsuleVertices];
        const Vec3 bottom = v[0], top = v[HandMask::kCapsuleVertices - 1];
        const Vec3 axis = (top - bottom) * (1.0f / length(top - bottom));
        const Vec3 a = bottom + axis * 0.02f, b = top - axis * 0.02f;
        for (uint32_t k = 0; k < HandMask::kCapsuleVertices; ++k) EXPECT_NEAR(0.02f, toSegment(v[k], a, b), 1e-4f) << c << " " << k;
        const HandJoints& h = hands[c / kHandBones];
        const auto isJoint = [&](Vec3 p) { return std::any_of(h.joints.begin(), h.joints.end(), [&](const HandJoint& j) { return length(j.position - p) < 1e-4f; }); };
        EXPECT_TRUE(isJoint(a) && isJoint(b)) << "capsule " << c;
    }
    // Every joint but the palm's own (inside the hand) has a bone; the palm is covered.
    for (const HandJoint& j : hands[0].joints) {
        float nearest = 1.0f;
        for (uint32_t v = 0; v < mask.vertexCount(); ++v) nearest = std::min(nearest, length(mask.positions()[v] - j.position));
        EXPECT_LT(nearest, 0.03f);
    }

    // Lost: the last place for holdS, then only the rim's wider tube.
    hands[0].tracked = hands[1].tracked = false;
    ASSERT_TRUE(mask.update(s, hands, 290'000'000, kRig));
    EXPECT_TRUE(mask.handShown(0) && !mask.rimShown());
    ASSERT_TRUE(mask.update(s, hands, 310'000'000, kRig));
    EXPECT_FALSE(mask.handShown(0) || mask.handShown(1));
    ASSERT_TRUE(mask.rimShown());
    const uint32_t rimFirst = capsules * HandMask::kCapsuleVertices;
    for (uint32_t v = 0; v < rimFirst; ++v) EXPECT_EQ(1.0f, mask.alphas()[v]);
    const Pose toRim = inverse(compose(kRig, s.rim->pose));
    for (uint32_t v = rimFirst; v < mask.vertexCount(); ++v) {
        const Vec3 p = transformPoint(toRim, mask.positions()[v]);
        EXPECT_NEAR(0.02f + 0.06f + 0.01f, std::hypot(std::hypot(p.x, p.z) - 0.15f, p.y), 1e-4f);
        EXPECT_EQ(0.0f, mask.alphas()[v]);
    }
}

TEST(HandMaskTest, UT13_EveryTriangleFacesOutwards)
{
    HandMask mask;
    HandMaskSettings s = settings();
    s.softM = 0.01f;
    s.softSteps = 3;
    std::array<HandJoints, 2> hands{hand({-0.2f, 1.0f, -0.4f}), HandJoints{}};
    ASSERT_TRUE(mask.update(s, hands, 1, kRig));
    ASSERT_TRUE(mask.handShown(0) && mask.rimShown());  // one hand lost: both volumes
    ASSERT_EQ(HandMask::kMaxVertices, mask.vertexCount());
    ASSERT_EQ(mask.indices().size(), mask.indexCount());
    int facing = 0;
    const Vec3 rimCenter = transformPoint(kRig, s.rim->pose.position);
    const Vec3 rimAxis = rotate(kRig.orientation, rotate(s.rim->pose.orientation, {0, 1, 0}));
    for (uint32_t i = 0; i < mask.indexCount(); i += 3) {
        const uint32_t* t = &mask.indices()[i];
        ASSERT_LT(std::max({t[0], t[1], t[2]}), mask.vertexCount());
        EXPECT_EQ(t[0] / HandMask::kShellVertices, i / HandMask::kShellIndices) << "shell after shell";
        const Vec3 a = mask.positions()[t[0]], b = mask.positions()[t[1]], c = mask.positions()[t[2]];
        const Vec3 normal = cross(b - a, c - a);
        if (length(normal) == 0.0f) continue;  // the lost hand
        const Vec3 middle = (a + b + c) * (1.0f / 3.0f);
        Vec3 inside;
        const uint32_t inShell = t[0] % HandMask::kShellVertices, capsule = inShell / HandMask::kCapsuleVertices;
        if (capsule < 2 * kHandBones) {
            const Vec3* v = &mask.positions()[t[0] - inShell + capsule * HandMask::kCapsuleVertices];
            const Vec3 d = v[HandMask::kCapsuleVertices - 1] - v[0];
            inside = v[0] + d * std::clamp(dot(middle - v[0], d) / dot(d, d), 0.25f, 0.75f);
        } else {
            const Vec3 out = middle - rimCenter;
            const Vec3 flat = out - rimAxis * dot(out, rimAxis);
            inside = rimCenter + flat * (0.15f / length(flat));
        }
        EXPECT_GT(dot(normal, middle - inside), 0.0f) << "triangle " << i / 3;
        ++facing;
    }
    EXPECT_EQ(static_cast<int>(4 * (kHandBones * 64 + 512)), facing);
    // The soft rings: alpha rises from the core outwards, never to 1.
    for (uint32_t shell = 0; shell < 4; ++shell) EXPECT_NEAR(0.25f * static_cast<float>(shell), mask.alphas()[shell * HandMask::kShellVertices], 1e-6f);
}

TEST(HandMaskTest, UT13_WhatShowsNothing)
{
    HandMask mask;
    HandMaskSettings s = settings();
    std::array<HandJoints, 2> hands{};
    EXPECT_TRUE(mask.update(s, hands, 1, kRig)) << "never tracked: the rim";
    s.rim.reset();
    EXPECT_FALSE(mask.update(s, hands, 2, kRig)) << "no wheel";
    hands[0] = hand({0, 1, -0.4f});
    EXPECT_TRUE(mask.update(s, hands, 3, kRig));
    s.realWorld = 0.0f;
    EXPECT_FALSE(mask.update(s, hands, 4, kRig));
    s = settings();
    s.enabled = false;
    EXPECT_FALSE(mask.update(s, hands, 5, kRig));
    EXPECT_EQ(0u, mask.vertexCount());
    // Tracked, but with no usable joint, or only broken numbers: lost.
    s.enabled = true;
    mask.reset();
    for (HandJoint& j : hands[0].joints) j.position.x = std::nanf("");
    EXPECT_TRUE(mask.update(s, hands, 6, kRig));
    EXPECT_FALSE(mask.handShown(0));
    EXPECT_TRUE(mask.rimShown());
}

TEST(HandMaskTest, UT13_AMissingFingerLeavesTheRestAndAThickRimStaysARing)
{
    HandMask mask;
    HandMaskSettings s = settings();
    s.wheelGrowM = 0.3f;
    std::array<HandJoints, 2> hands{hand({0, 1, -0.4f}), HandJoints{}};
    for (std::size_t j = 21; j < kHandJoints; ++j) hands[0].joints[j].valid = false;
    ASSERT_TRUE(mask.update(s, hands, 1, kRig));
    int shown = 0;
    for (std::size_t c = 0; c < kHandBones; ++c) shown += mask.alphas()[c * HandMask::kCapsuleVertices] == 0.0f ? 1 : 0;
    EXPECT_EQ(static_cast<int>(kHandBones) - 6, shown);  // its five bones and the last knuckle
    const Pose toRim = inverse(compose(kRig, s.rim->pose));
    for (uint32_t v = 2 * static_cast<uint32_t>(kHandBones) * HandMask::kCapsuleVertices; v < mask.vertexCount(); ++v) {
        const Vec3 p = transformPoint(toRim, mask.positions()[v]);
        EXPECT_GT(std::hypot(p.x, p.z), 0.005f);
    }
}

TEST(PoseFilterTest, UT21_JitterIsCutAtRest)
{
    PointFilter filter;
    std::mt19937 random(7);
    std::uniform_real_distribution<float> jitter(-0.001f, 0.001f);
    double raw = 0.0, filtered = 0.0;
    for (int i = 0; i < 2000; ++i) {
        const Vec3 p{jitter(random), 1.0f + jitter(random), jitter(random)};
        const Vec3 f = filter.filter({}, p, (i + 1) * kFrameNs);
        if (i < 100) continue;
        raw += dot(p - Vec3{0, 1, 0}, p - Vec3{0, 1, 0});
        filtered += dot(f - Vec3{0, 1, 0}, f - Vec3{0, 1, 0});
    }
    EXPECT_LT(std::sqrt(filtered / raw), 0.5) << "rms of the jitter left";
}

TEST(PoseFilterTest, UT21_NoFilterGivesEverySampleAsItIs)
{
    PointFilter filter;
    PointFilterSettings none;
    none.minCutoffHz = std::numeric_limits<float>::infinity();  // pipeline.json's filters.hands = "none"
    for (int i = 0; i < 5; ++i) {
        const float x = 0.1f * static_cast<float>(i * i);
        EXPECT_FLOAT_EQ(x, filter.filter(none, {x, 1, 0}, (i + 1) * kFrameNs).x) << i;
    }
}

TEST(PoseFilterTest, UT21_LagIsUnderOneFrameAtSpeed)
{
    PointFilter filter;
    const float perFrame = 1.5f * static_cast<float>(kFrameNs) * 1.0e-9f;  // 1.5 m/s: a hand going for the shifter
    Vec3 at;
    for (int i = 0; i < 20; ++i) filter.filter({}, at, (i + 1) * kFrameNs);
    for (int i = 20; i < 60; ++i) {
        at.x += perFrame;
        const Vec3 f = filter.filter({}, at, (i + 1) * kFrameNs);
        if (i >= 30) EXPECT_LT((at.x - f.x) / perFrame, 1.0f) << "frame " << i;
    }
}

TEST(PoseFilterTest, UT21_FirstSampleResetAndARepeatedTime)
{
    PointFilter filter;
    EXPECT_EQ(2.0f, filter.filter({}, {2, 0, 0}, 10).x);
    EXPECT_EQ(2.0f, filter.filter({}, {5, 0, 0}, 10).x) << "both eyes of a frame get the same place";
    EXPECT_EQ(2.0f, filter.filter({}, {5, 0, 0}, 5).x);
    filter.reset();
    EXPECT_EQ(7.0f, filter.filter({}, {7, 0, 0}, 11).x);
}

// M12: more margin while the car is still, there and back in widenS, and no step in between.
TEST(HandMaskTest, UT13_TheHandsWidenWhileTheCarIsStill)
{
    HandMask mask;
    HandMaskSettings s = settings();
    s.stillMarginM = 0.04f;
    s.widenS = 0.3f;
    const std::array<HandJoints, 2> hands{hand({-0.2f, 1.0f, -0.4f}), hand({0.2f, 1.0f, -0.4f})};
    int64_t now = 1;
    const auto halfLength = [&](bool still) {
        now += kFrameNs;
        EXPECT_TRUE(mask.update(s, hands, now, kRig, still));
        return length(mask.positions()[HandMask::kCapsuleVertices - 1] - mask.positions()[0]) * 0.5f;
    };
    const float driving = halfLength(false);
    EXPECT_FALSE(mask.widened());
    float last = driving;
    for (int i = 0; i < 27; ++i) {
        const float next = halfLength(true);
        EXPECT_GE(next, last - 1e-5f);
        EXPECT_LE(next - last, 0.04f / 26.0f);
        last = next;
    }
    EXPECT_NEAR(driving + 0.04f, halfLength(true), 1e-4f);
    EXPECT_TRUE(mask.widened());
    for (int i = 0; i < 28; ++i) halfLength(false);
    EXPECT_NEAR(driving, halfLength(false), 1e-4f);
    EXPECT_FALSE(mask.widened());
}

}  // namespace
