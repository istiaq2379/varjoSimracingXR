// UT-35 (proposed; not yet in the plan), M4 additions: the portable parts of the masks
// from rig.json. LayerMasks (buildMaskMesh, MaskMeshStore, layerMasksFromSettings) and
// RigMasks (layerMasksFromRig, RigMaskReader, RigMaskWatcher, buildLayerMesh).
//
// Written from src/varjo/FrameHook/LayerMasks.h, RigMasks.h, src/varjo/README.md (M4),
// src/config/RigConfig/RigConfig.h and src/detection/MaskGeometry/MaskGeometry.h at
// 1bf6684; not from the .cpp files. Design points checked:
//   buildMaskMesh: per mask the core shell (primitive inflated by marginM, alpha
//     a0 = 1 - realWorld), then ring i = 1..softSteps inflated by marginM + softM * i /
//     softSteps with alpha a0 + (1 - a0) * i / (softSteps + 1); one alpha per vertex;
//     counts per shell (box 8/36, cylinder 2N+2/12N, torus MN/6MN); the mesh closed; a
//     mask with a bad value, an invalid primitive, a refused core or ring is refused on its
//     own with a line naming it; masks past the vertex or index cap are refused in list
//     order; true only when a mask was drawn, and an empty mesh when none was.
//   MaskMeshStore: generation 0 until a publish, +1 per publish; a publish whose alphas
//     don't match the vertices is refused with nothing changed; tryTakeNewer hands over a
//     newer mesh once, returns false at once when the writer holds the lock, and neither
//     it nor a publish within the reserved size allocates; read gives the newest mesh.
//   layerMasksFromRig: activeMasks' order, names "<owner> <owner id>/<id>", marginM 0,
//     softM, edge steps, realWorld, segments and the primitive as activeMasks gave them.
//   RigMaskReader: missing file -> the built-in default (the M3 test box with a 2 cm soft
//     edge in 4 rings); a refused file keeps the last good masks with the field named.
//   RigMaskWatcher: an unchanged stamp isn't read; a change is loaded and published; a
//     stamp that moves during the read is left for the next check; a refused, missing,
//     empty or unreadable file publishes nothing and keeps the masks, a refusal logged once
//     per distinct error; the thread polls and stops (twice safely).

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "FrameHookTestSupport.hpp"
#include "LayerMasks.h"
#include "MaskGeometry.h"
#include "MaskSettings.h"
#include "RigConfig.h"
#include "RigMasks.h"

namespace det = srxr::detection;
namespace cfg = srxr::config;

namespace
{
srxr::LayerMask boxMask(const char* name, det::Vec3 centre, det::Vec3 half, float margin = 0.0f, float soft = 0.0f, uint32_t steps = 0,
    float realWorld = 1.0f)
{
    srxr::LayerMask m;
    m.name = name;
    det::Box b;
    b.pose.position = centre;
    b.halfExtents = half;
    m.primitive = b;
    m.marginM = margin;
    m.softM = soft;
    m.softSteps = steps;
    m.realWorld = realWorld;
    return m;
}

srxr::LayerMask cylinderMask(const char* name, float radius, float halfHeight, uint32_t segments)
{
    srxr::LayerMask m;
    m.name = name;
    det::Cylinder c;
    c.radius = radius;
    c.halfHeight = halfHeight;
    m.primitive = c;
    m.radialSegments = segments;
    return m;
}

srxr::LayerMask torusMask(const char* name, float major, float minor, uint32_t majorSegments, uint32_t minorSegments)
{
    srxr::LayerMask m;
    m.name = name;
    det::Torus t;
    t.majorRadius = major;
    t.minorRadius = minor;
    m.primitive = t;
    m.majorSegments = majorSegments;
    m.minorSegments = minorSegments;
    return m;
}

struct Built {
    bool drawn = false;
    det::Mesh mesh;
    std::vector<float> alphas;
    srxr::MaskMeshReport report;
};

Built build(const std::vector<srxr::LayerMask>& masks, srxr::MaskMeshLimits limits = {}, const srxr::MaskOutline* outline = nullptr)
{
    Built b;
    b.drawn = srxr::buildMaskMesh(masks, limits, b.mesh, b.alphas, b.report, outline);
    return b;
}

// Bounds of vertices [first, first + count).
det::Aabb blockBounds(const det::Mesh& mesh, size_t first, size_t count)
{
    det::Mesh part;
    for (size_t i = first; i < first + count && i < mesh.positions.size(); ++i) part.positions.push_back(mesh.positions[i]);
    return det::bounds(part);
}

std::string joinedLines(const std::vector<std::string>& lines)
{
    std::string all;
    for (const std::string& l : lines) all += l + "\n";
    return all;
}

size_t linesWith(const std::vector<std::string>& lines, const std::string& what)
{
    size_t n = 0;
    for (const std::string& l : lines) n += l.find(what) != std::string::npos ? 1 : 0;
    return n;
}

// The watcher's own refusal lines ("change not applied") that name what. ConfigLoader's
// line for the same load comes with it.
size_t refusals(const std::vector<std::string>& lines, const std::string& what)
{
    size_t n = 0;
    for (const std::string& l : lines) n += l.find("not applied") != std::string::npos && l.find(what) != std::string::npos ? 1 : 0;
    return n;
}
}  // namespace

// --- buildMaskMesh ---------------------------------------------------------------------------

TEST(LayerMaskMesh, UT35_HardBoxIsOneShellWithAlphaOneMinusRealWorld)
{
    const Built b = build({boxMask("hard", {0, -0.35f, -0.5f}, {0.3f, 0.175f, 0.2f})});
    ASSERT_TRUE(b.drawn);
    EXPECT_EQ(8u, b.mesh.positions.size());
    EXPECT_EQ(36u, b.mesh.indices.size());
    ASSERT_EQ(8u, b.alphas.size());
    for (float a : b.alphas) EXPECT_EQ(0.0f, a);
    EXPECT_EQ(1u, b.report.drawn);
    EXPECT_EQ(0u, b.report.refused);
    EXPECT_EQ(1u, b.report.shells);
    ASSERT_EQ(1u, b.report.lines.size());
    EXPECT_NE(std::string::npos, b.report.lines[0].find("hard")) << b.report.lines[0];
    EXPECT_TRUE(det::isClosed(b.mesh));
    const det::Aabb box = det::bounds(b.mesh);
    EXPECT_NEAR(-0.3f, box.min.x, 1e-6f);
    EXPECT_NEAR(0.3f, box.max.x, 1e-6f);
    EXPECT_NEAR(-0.35f - 0.175f, box.min.y, 1e-6f);
    EXPECT_NEAR(-0.5f + 0.2f, box.max.z, 1e-6f);
}

TEST(LayerMaskMesh, UT35_SoftRingsAreInflatedShellsWithRisingAlpha)
{
    struct Case {
        float margin, soft, realWorld;
        uint32_t steps;
    };
    const Case cases[] = {{0.0f, 0.02f, 1.0f, 4}, {0.01f, 0.03f, 0.5f, 3}, {-0.05f, 0.1f, 0.25f, 1}, {0.0f, 0.04f, 0.1f, 8}};  // real_world 0 is skipped since 38899e3
    for (const Case& c : cases) {
        SCOPED_TRACE(testing::Message() << "margin " << c.margin << " soft " << c.soft << " steps " << c.steps << " real_world " << c.realWorld);
        const det::Vec3 half{0.3f, 0.175f, 0.2f};
        const det::Vec3 centre{0.1f, -0.35f, -0.5f};
        const Built b = build({boxMask("soft", centre, half, c.margin, c.soft, c.steps, c.realWorld)});
        ASSERT_TRUE(b.drawn) << joinedLines(b.report.lines);
        const uint32_t shells = c.steps + 1;
        EXPECT_EQ(shells, b.report.shells);
        ASSERT_EQ(8u * shells, b.mesh.positions.size());
        EXPECT_EQ(36u * shells, b.mesh.indices.size());
        ASSERT_EQ(b.mesh.positions.size(), b.alphas.size());
        EXPECT_TRUE(det::isClosed(b.mesh));
        const float a0 = 1.0f - c.realWorld;
        for (uint32_t k = 0; k < shells; ++k) {
            SCOPED_TRACE(testing::Message() << "shell " << k);
            const float grow = c.margin + (k == 0 ? 0.0f : c.soft * static_cast<float>(k) / static_cast<float>(c.steps));
            const float alpha = k == 0 ? a0 : a0 + (1.0f - a0) * static_cast<float>(k) / static_cast<float>(c.steps + 1);
            for (uint32_t v = 8 * k; v < 8 * k + 8; ++v) EXPECT_NEAR(alpha, b.alphas[v], 1e-6f) << "vertex " << v;
            const det::Aabb bb = blockBounds(b.mesh, 8 * k, 8);
            EXPECT_NEAR(centre.x - half.x - grow, bb.min.x, 1e-5f);
            EXPECT_NEAR(centre.x + half.x + grow, bb.max.x, 1e-5f);
            EXPECT_NEAR(centre.y - half.y - grow, bb.min.y, 1e-5f);
            EXPECT_NEAR(centre.y + half.y + grow, bb.max.y, 1e-5f);
            EXPECT_NEAR(centre.z - half.z - grow, bb.min.z, 1e-5f);
            EXPECT_NEAR(centre.z + half.z + grow, bb.max.z, 1e-5f);
        }
        for (uint32_t i : b.mesh.indices) EXPECT_LT(i, b.mesh.positions.size());
    }
}

TEST(LayerMaskMesh, UT35_ZeroSoftWidthDrawsNoRingsWhateverTheSteps)
{
    const Built b = build({boxMask("hard", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0.0f, 0.0f, 4, 1.0f)});
    ASSERT_TRUE(b.drawn);
    EXPECT_EQ(1u, b.report.shells);
    EXPECT_EQ(8u, b.mesh.positions.size());
}

TEST(LayerMaskMesh, UT35_CylinderAndTorusShellSizesAndOrder)
{
    srxr::LayerMask cyl = cylinderMask("cyl", 0.04f, 0.06f, 12);
    cyl.softM = 0.01f;
    cyl.softSteps = 2;
    srxr::LayerMask tor = torusMask("tor", 0.15f, 0.02f, 16, 8);
    tor.marginM = 0.01f;
    const Built b = build({cyl, tor});
    ASSERT_TRUE(b.drawn) << joinedLines(b.report.lines);
    EXPECT_EQ(2u, b.report.drawn);
    EXPECT_EQ(4u, b.report.shells);
    const size_t cylVerts = 3 * (2 * 12 + 2), torVerts = 16 * 8;
    ASSERT_EQ(cylVerts + torVerts, b.mesh.positions.size());
    EXPECT_EQ(3u * 12 * 12 + 6u * 16 * 8, b.mesh.indices.size());
    ASSERT_EQ(b.mesh.positions.size(), b.alphas.size());
    EXPECT_TRUE(det::isClosed(b.mesh));
    // Cylinder shells in order: radius 0.04, 0.045, 0.05 (vertices on the true circle).
    for (int k = 0; k < 3; ++k) {
        const det::Aabb bb = blockBounds(b.mesh, static_cast<size_t>(k) * 26, 26);
        EXPECT_NEAR(0.04f + 0.005f * static_cast<float>(k), bb.max.x, 1e-5f) << "shell " << k;
        EXPECT_NEAR(0.06f + 0.005f * static_cast<float>(k), bb.max.y, 1e-5f) << "shell " << k;
        EXPECT_NEAR(k == 0 ? 0.0f : static_cast<float>(k) / 3.0f, b.alphas[static_cast<size_t>(k) * 26], 1e-6f);
    }
    // The torus: tube 0.02 + margin 0.01, outer radius 0.18, top at 0.03.
    const det::Aabb tb = blockBounds(b.mesh, cylVerts, torVerts);
    EXPECT_NEAR(0.18f, tb.max.x, 1e-5f);
    EXPECT_NEAR(0.03f, tb.max.y, 1e-5f);
    for (size_t v = cylVerts; v < b.alphas.size(); ++v) EXPECT_EQ(0.0f, b.alphas[v]);
}

TEST(LayerMaskMesh, UT35_BadMasksAreRefusedOnTheirOwn)
{
    std::vector<srxr::LayerMask> masks;
    masks.push_back(boxMask("good_a", {0, 0, -1}, {0.1f, 0.1f, 0.1f}));
    srxr::LayerMask m = boxMask("real_world_above_1", {0, 0, -1}, {0.1f, 0.1f, 0.1f});
    m.realWorld = 1.5f;
    masks.push_back(m);
    m = boxMask("real_world_nan", {0, 0, -1}, {0.1f, 0.1f, 0.1f});
    m.realWorld = std::nanf("");
    masks.push_back(m);
    masks.push_back(boxMask("negative_soft", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0.0f, -0.01f, 2));
    masks.push_back(boxMask("soft_without_steps", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0.0f, 0.02f, 0));
    masks.push_back(cylinderMask("cylinder_2_segments", 0.05f, 0.05f, 2));
    masks.push_back(torusMask("torus_two_segments", 0.15f, 0.02f, 16, 2));
    masks.push_back(boxMask("zero_size", {0, 0, -1}, {0.1f, 0.0f, 0.1f}));
    masks.push_back(boxMask("core_shrunk_away", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, -0.2f));
    srxr::LayerMask ring = torusMask("ring_reaches_axis", 0.15f, 0.1f, 16, 8);
    ring.softM = 0.06f;  // ring 2: tube 0.16 >= 0.15
    ring.softSteps = 2;
    masks.push_back(ring);
    masks.push_back(cylinderMask("good_b", 0.05f, 0.05f, 8));
    const Built b = build(masks);
    ASSERT_TRUE(b.drawn);
    EXPECT_EQ(2u, b.report.drawn);
    EXPECT_EQ(9u, b.report.refused);
    EXPECT_EQ(2u, b.report.shells);
    EXPECT_EQ(8u + 18u, b.mesh.positions.size());
    EXPECT_EQ(36u + 96u, b.mesh.indices.size());
    EXPECT_EQ(b.mesh.positions.size(), b.alphas.size());
    EXPECT_TRUE(det::isClosed(b.mesh));
    ASSERT_EQ(masks.size(), b.report.lines.size()) << joinedLines(b.report.lines);
    for (const srxr::LayerMask& mask : masks) EXPECT_EQ(1u, linesWith(b.report.lines, mask.name)) << mask.name << "\n" << joinedLines(b.report.lines);
}

TEST(LayerMaskMesh, UT35_NoMaskDrawnGivesFalseAndAnEmptyMesh)
{
    Built b;
    b.mesh.positions.push_back({1, 2, 3});  // stale content is replaced
    b.alphas.push_back(0.5f);
    srxr::LayerMask bad = boxMask("bad", {0, 0, -1}, {0.1f, 0.1f, 0.1f});
    bad.realWorld = -0.1f;
    b.drawn = srxr::buildMaskMesh({bad}, {}, b.mesh, b.alphas, b.report);
    EXPECT_FALSE(b.drawn);
    EXPECT_TRUE(b.mesh.positions.empty());
    EXPECT_TRUE(b.mesh.indices.empty());
    EXPECT_TRUE(b.alphas.empty());
    EXPECT_EQ(0u, b.report.drawn);
    EXPECT_EQ(1u, b.report.refused);

    const Built none = build({});
    EXPECT_FALSE(none.drawn);
    EXPECT_TRUE(none.mesh.positions.empty());
}

TEST(LayerMaskMesh, UT35_MasksPastTheCapAreRefusedInListOrder)
{
    {
        SCOPED_TRACE("vertex cap 20");
        srxr::MaskMeshLimits limits;
        limits.maxVertices = 20;
        limits.maxIndices = 1000;
        const Built b = build({boxMask("first", {0, 0, -1}, {0.1f, 0.1f, 0.1f}),
                                  boxMask("ringed", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0.0f, 0.01f, 1),  // 16 more: 24 > 20
                                  boxMask("third", {0, 0, -1}, {0.2f, 0.2f, 0.2f})},                 // 16 fits
            limits);
        ASSERT_TRUE(b.drawn);
        EXPECT_EQ(2u, b.report.drawn);
        EXPECT_EQ(1u, b.report.refused);
        EXPECT_EQ(16u, b.mesh.positions.size());
        EXPECT_EQ(1u, linesWith(b.report.lines, "ringed"));
        EXPECT_NEAR(0.2f, det::bounds(b.mesh).max.x, 1e-6f);  // the third is in
    }
    {
        SCOPED_TRACE("index cap 40");
        srxr::MaskMeshLimits limits;
        limits.maxVertices = 1000;
        limits.maxIndices = 40;
        const Built b = build({boxMask("first", {0, 0, -1}, {0.1f, 0.1f, 0.1f}), boxMask("second", {0, 0, -1}, {0.2f, 0.2f, 0.2f})}, limits);
        EXPECT_EQ(1u, b.report.drawn);
        EXPECT_EQ(1u, b.report.refused);
        EXPECT_EQ(36u, b.mesh.indices.size());
    }
    EXPECT_EQ(65536u, srxr::kMaxMaskVertices);
    EXPECT_EQ(6u * 65536u, srxr::kMaxMaskIndices);
    EXPECT_EQ(srxr::kMaxMaskVertices, srxr::MaskMeshLimits{}.maxVertices);
    EXPECT_EQ(srxr::kMaxMaskIndices, srxr::MaskMeshLimits{}.maxIndices);
}

TEST(LayerMaskMesh, UT35_TestBoxFromSettingsIsTheM3Hole)
{
    const srxr::MaskSettings s = srxr::defaultMaskSettings();
    const std::vector<srxr::LayerMask> masks = srxr::layerMasksFromSettings(s);
    ASSERT_EQ(1u, masks.size());
    EXPECT_EQ(0.0f, masks[0].marginM);
    EXPECT_EQ(0.0f, masks[0].softM);
    EXPECT_EQ(1.0f, masks[0].realWorld);
    ASSERT_TRUE(std::holds_alternative<det::Box>(masks[0].primitive));
    EXPECT_STREQ("box", srxr::shapeName(masks[0].primitive));
    const Built b = build(masks);
    EXPECT_EQ(8u, b.mesh.positions.size());
    const det::Aabb bb = det::bounds(b.mesh);
    for (int a = 0; a < 3; ++a) {
        const float lo = a == 0 ? bb.min.x : a == 1 ? bb.min.y : bb.min.z;
        EXPECT_NEAR(s.boxCenterM[a] - 0.5f * s.boxSizeM[a], lo, 1e-5f);
    }
}

// --- MaskMeshStore ---------------------------------------------------------------------------

TEST(LayerMaskStore, UT35_GenerationsAndHandOver)
{
    srxr::MaskMeshStore store;
    store.reserve(64, 512);
    EXPECT_EQ(0u, store.generation());
    bool called = false;
    EXPECT_EQ(0u, store.read([&](const srxr::MaskMeshView&) { called = true; }));
    EXPECT_FALSE(called);
    uint64_t seen = 0;
    EXPECT_FALSE(store.tryTakeNewer(seen, [&](const srxr::MaskMeshView&) { called = true; }));
    EXPECT_FALSE(called);

    const Built b = build({boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0.0f, 0.02f, 2, 0.5f)});
    srxr::MaskMeshCounts counts{1, 0, 3};
    ASSERT_TRUE(store.publish(b.mesh, b.alphas, counts));
    EXPECT_EQ(1u, store.generation());
    srxr::MaskMeshView got;
    EXPECT_TRUE(store.tryTakeNewer(seen, [&](const srxr::MaskMeshView& v) { got = v; }));
    EXPECT_EQ(1u, seen);
    EXPECT_EQ(24u, got.vertexCount);
    EXPECT_EQ(108u, got.indexCount);
    EXPECT_EQ(3u, got.counts.shells);
    EXPECT_EQ(1u, got.counts.masks);
    // Nothing newer: no second hand-over.
    EXPECT_FALSE(store.tryTakeNewer(seen, [&](const srxr::MaskMeshView&) { ADD_FAILURE() << "handed over twice"; }));

    // The view holds what was published.
    store.read([&](const srxr::MaskMeshView& v) {
        ASSERT_EQ(24u, v.vertexCount);
        for (uint32_t i = 0; i < v.vertexCount; ++i) {
            EXPECT_EQ(b.mesh.positions[i].x, v.positions[3 * i]);
            EXPECT_EQ(b.mesh.positions[i].y, v.positions[3 * i + 1]);
            EXPECT_EQ(b.mesh.positions[i].z, v.positions[3 * i + 2]);
            EXPECT_EQ(b.alphas[i], v.alphas[i]);
        }
        for (uint32_t i = 0; i < v.indexCount; ++i) EXPECT_EQ(b.mesh.indices[i], v.indices[i]);
    });

    // An empty mesh is a mesh too (every mask off).
    ASSERT_TRUE(store.publish(det::Mesh{}, {}, srxr::MaskMeshCounts{}));
    EXPECT_EQ(2u, store.generation());
    EXPECT_TRUE(store.tryTakeNewer(seen, [&](const srxr::MaskMeshView& v) {
        EXPECT_EQ(0u, v.vertexCount);
        EXPECT_EQ(0u, v.indexCount);
    }));
    EXPECT_EQ(2u, seen);
}

TEST(LayerMaskStore, UT35_PublishWithTheWrongAlphaCountChangesNothing)
{
    srxr::MaskMeshStore store;
    const Built b = build({boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f})});
    ASSERT_TRUE(store.publish(b.mesh, b.alphas, {1, 0, 1}));
    std::vector<float> fewer(b.alphas.begin(), b.alphas.end() - 1);
    std::vector<float> more = b.alphas;
    more.push_back(0.0f);
    det::Mesh other = b.mesh;
    other.positions[0].x = 9.0f;
    EXPECT_FALSE(store.publish(other, fewer, {1, 0, 1}));
    EXPECT_FALSE(store.publish(other, more, {1, 0, 1}));
    EXPECT_EQ(1u, store.generation());
    store.read([&](const srxr::MaskMeshView& v) { EXPECT_EQ(b.mesh.positions[0].x, v.positions[0]); });
}

TEST(LayerMaskStore, UT35_TryTakeNewerReturnsAtOnceWhileTheWriterHoldsTheLock)
{
    srxr::MaskMeshStore store;
    const Built b = build({boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f})});
    ASSERT_TRUE(store.publish(b.mesh, b.alphas, {1, 0, 1}));
    std::atomic<bool> holding{false}, release{false};
    std::thread writer([&]() {
        store.read([&](const srxr::MaskMeshView&) {
            holding = true;
            while (!release) std::this_thread::yield();
        });
    });
    while (!holding) std::this_thread::yield();
    uint64_t seen = 0;
    const auto before = std::chrono::steady_clock::now();
    EXPECT_FALSE(store.tryTakeNewer(seen, [&](const srxr::MaskMeshView&) { ADD_FAILURE() << "taken while locked"; }));
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::milliseconds(100));
    EXPECT_EQ(0u, seen);
    release = true;
    writer.join();
    EXPECT_TRUE(store.tryTakeNewer(seen, [](const srxr::MaskMeshView&) {}));  // the next frame gets it
    EXPECT_EQ(1u, seen);
}

TEST(LayerMaskStore, UT35_PublishWithinTheReserveAndTakingDontAllocate)
{
    srxr::MaskMeshStore store;
    store.reserve(srxr::kMaxMaskVertices, srxr::kMaxMaskIndices);
    const Built small = build({boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0.0f, 0.02f, 4)});
    const Built large = build({torusMask("t", 0.15f, 0.02f, 64, 32), boxMask("b", {0, 0, -1}, {0.1f, 0.1f, 0.1f})});
    uint64_t seen = 0;
    srxr_test::startCountingAllocations();
    const bool p1 = store.publish(small.mesh, small.alphas, {1, 0, 5});
    const bool t1 = store.tryTakeNewer(seen, [](const srxr::MaskMeshView&) {});
    const bool p2 = store.publish(large.mesh, large.alphas, {2, 0, 2});
    const bool t2 = store.tryTakeNewer(seen, [](const srxr::MaskMeshView&) {});
    const bool t3 = store.tryTakeNewer(seen, [](const srxr::MaskMeshView&) {});
    const uint64_t allocations = srxr_test::stopCountingAllocations();
    EXPECT_TRUE(p1 && t1 && p2 && t2);
    EXPECT_FALSE(t3);
    EXPECT_EQ(0u, allocations);
}

// --- layerMasksFromRig -----------------------------------------------------------------------

TEST(RigLayerMasks, UT35_ActiveMasksBecomeLayerMasksWithMarginZero)
{
    cfg::RigConfig c;
    c.activeRig = "rig_a";
    cfg::RigProfile r;
    r.id = "rig_a";
    r.activeWheel = "wheel_1";
    r.activeButtonBox = "box_1";
    r.edges.softM = 0.02;
    r.edges.steps = 3;
    r.realWorld = 0.8;
    cfg::MaskConfig box;
    box.id = "frame";
    box.enabled = true;
    box.shape = cfg::MaskShape::Box;
    box.positionM = {0.0, -0.35, -0.5};
    box.sizeM = {0.6, 0.35, 0.4};
    box.marginM = 0.01;
    r.masks.push_back(box);
    cfg::DeviceConfig wheel;
    wheel.id = "wheel_1";
    cfg::MaskConfig rim;
    rim.id = "rim";
    rim.enabled = true;
    rim.shape = cfg::MaskShape::Torus;
    rim.majorRadiusM = 0.15;
    rim.minorRadiusM = 0.02;
    rim.majorSegments = 32;
    rim.minorSegments = 10;
    rim.marginM = 0.005;
    rim.softM = 0.0;
    wheel.masks.push_back(rim);
    r.wheels.push_back(wheel);
    cfg::DeviceConfig bb;
    bb.id = "box_1";
    cfg::MaskConfig knob;
    knob.id = "knob";
    knob.enabled = true;
    knob.shape = cfg::MaskShape::Cylinder;
    knob.radiusM = 0.02;
    knob.lengthM = 0.03;
    knob.segments = 16;
    knob.realWorld = 0.5;
    bb.masks.push_back(knob);
    r.buttonBoxes.push_back(bb);
    c.rigs.push_back(r);

    const cfg::ActiveMasks active = cfg::activeMasks(c);
    ASSERT_TRUE(active.ok);
    ASSERT_EQ(3u, active.masks.size());
    const std::vector<srxr::LayerMask> masks = srxr::layerMasksFromRig(active);
    ASSERT_EQ(3u, masks.size());
    EXPECT_EQ("rig rig_a/frame", masks[0].name);
    EXPECT_EQ("wheel wheel_1/rim", masks[1].name);
    EXPECT_EQ("button box box_1/knob", masks[2].name);
    // The launcher's switches (MaskSwitches.h) by owner: the rig's own masks are the cabin.
    EXPECT_EQ(srxr::MaskGroup::Cabin, masks[0].group);
    EXPECT_EQ(srxr::MaskGroup::Wheel, masks[1].group);
    EXPECT_EQ(srxr::MaskGroup::ButtonBox, masks[2].group);
    for (size_t i = 0; i < masks.size(); ++i) {
        SCOPED_TRACE(masks[i].name);
        EXPECT_EQ(0.0f, masks[i].marginM) << "activeMasks already inflated by margin_m";
        EXPECT_EQ(active.masks[i].softM, masks[i].softM);
        EXPECT_EQ(active.masks[i].edgeSteps, masks[i].softSteps);
        EXPECT_EQ(active.masks[i].realWorld, masks[i].realWorld);
    }
    ASSERT_TRUE(std::holds_alternative<det::Box>(masks[0].primitive));
    const det::Box& b = std::get<det::Box>(masks[0].primitive);
    EXPECT_EQ(active.masks[0].box.halfExtents.x, b.halfExtents.x);
    EXPECT_NEAR(0.31f, b.halfExtents.x, 1e-6f);
    EXPECT_EQ(active.masks[0].box.pose.position.y, b.pose.position.y);
    ASSERT_TRUE(std::holds_alternative<det::Torus>(masks[1].primitive));
    EXPECT_NEAR(0.025f, std::get<det::Torus>(masks[1].primitive).minorRadius, 1e-6f);
    EXPECT_EQ(32u, masks[1].majorSegments);
    EXPECT_EQ(10u, masks[1].minorSegments);
    EXPECT_EQ(0.0f, masks[1].softM);
    ASSERT_TRUE(std::holds_alternative<det::Cylinder>(masks[2].primitive));
    EXPECT_EQ(16u, masks[2].radialSegments);
    EXPECT_FLOAT_EQ(0.5f, masks[2].realWorld);
    EXPECT_FLOAT_EQ(0.8f, masks[0].realWorld);
    EXPECT_EQ(3u, masks[0].softSteps);

    // Built as the layer builds it: the box is not inflated a second time.
    const Built built = build({masks[0]});
    ASSERT_EQ(8u * 4u, built.mesh.positions.size());  // core and 3 rings
    EXPECT_NEAR(0.31f, blockBounds(built.mesh, 0, 8).max.x, 1e-5f);  // the core shell is the file's size + margin, once
}

// --- RigMaskReader ---------------------------------------------------------------------------

namespace
{
// config/rig.json as the tests' starting point, with the test box's width and the rim switch set.
std::string rigText(double boxWidth = 0.6, bool rimOn = false, bool boxOn = true)
{
    char text[2048];
    std::snprintf(text, sizeof(text),
        "{\n  \"version\": 1,\n  \"active_rig\": \"rig_a\",\n  \"rigs\": [\n    {\n      \"id\": \"rig_a\",\n"
        "      \"active_wheel\": \"wheel_1\",\n      \"active_button_box\": null,\n"
        "      \"edges\": { \"soft_m\": 0.02, \"steps\": 4 },\n      \"real_world\": 1.0,\n"
        "      \"masks\": [\n        { \"id\": \"test_box\", \"enabled\": %s, \"shape\": \"box\", \"position_m\": [0.0, -0.35, -0.5],\n"
        "          \"rotation_deg\": [0.0, 0.0, 0.0], \"size_m\": [%.3f, 0.35, 0.4], \"margin_m\": 0.0 }\n      ],\n"
        "      \"wheels\": [\n        { \"id\": \"wheel_1\", \"masks\": [\n"
        "          { \"id\": \"rim\", \"enabled\": %s, \"shape\": \"torus\", \"position_m\": [0.0, -0.3, -0.45],\n"
        "            \"rotation_deg\": [0.0, 70.0, 0.0], \"major_radius_m\": 0.15, \"minor_radius_m\": 0.02,\n"
        "            \"major_segments\": 8, \"minor_segments\": 4, \"margin_m\": 0.01, \"soft_m\": 0.0 } ] }\n      ]\n    }\n  ]\n}\n",
        boxOn ? "true" : "false", boxWidth, rimOn ? "true" : "false");
    return text;
}
}  // namespace

TEST(RigMaskReading, UT35_MissingFileGivesTheBuiltInDefaultTestBox)
{
    auto file = std::make_shared<srxr_test::FakeRigFile>();
    srxr::RigMaskReader reader(srxr_test::fakeRigMaskSource(file));
    const srxr::RigMaskLoad load = reader.loadFromSource();
    EXPECT_FALSE(load.accepted);
    EXPECT_TRUE(load.usable);
    EXPECT_EQ(cfg::Source::BuiltInDefault, load.source);
    EXPECT_EQ(srxr_test::fakeRigFolder() / "rig.json", file->lastReadPath);
    ASSERT_EQ(1u, load.masks.size());
    const srxr::LayerMask& m = load.masks[0];
    EXPECT_EQ("rig rig_a/test_box", m.name);
    EXPECT_EQ(0.0f, m.marginM);
    EXPECT_FLOAT_EQ(0.0f, m.softM) << "the default is hard-edged since 80b6a6b";
    EXPECT_EQ(4u, m.softSteps);
    EXPECT_FLOAT_EQ(1.0f, m.realWorld);
    ASSERT_TRUE(std::holds_alternative<det::Box>(m.primitive));
    EXPECT_NEAR(0.3f, std::get<det::Box>(m.primitive).halfExtents.x, 1e-6f);
    EXPECT_NEAR(-0.35f, std::get<det::Box>(m.primitive).pose.position.y, 1e-6f);
}

TEST(RigMaskReading, UT35_RefusedFileKeepsTheLastGoodMasksAndNamesTheField)
{
    auto file = std::make_shared<srxr_test::FakeRigFile>();
    srxr::RigMaskReader reader(srxr_test::fakeRigMaskSource(file));
    cfg::FileRead good;
    good.status = cfg::FileRead::Status::Ok;
    good.text = rigText(0.7, true);
    const srxr::RigMaskLoad first = reader.load(good);
    ASSERT_TRUE(first.accepted) << first.error;
    EXPECT_EQ(cfg::Source::File, first.source);
    ASSERT_EQ(2u, first.masks.size());
    EXPECT_EQ("wheel wheel_1/rim", first.masks[1].name);
    EXPECT_EQ(0.0f, first.masks[1].softM);

    cfg::FileRead bad = good;
    bad.text = rigText(0.0, true);  // size 0
    const srxr::RigMaskLoad refused = reader.load(bad);
    EXPECT_FALSE(refused.accepted);
    EXPECT_TRUE(refused.usable);
    EXPECT_EQ(cfg::Source::LastGood, refused.source);
    EXPECT_NE(std::string::npos, refused.error.find("/rigs/0/masks/0/size_m/0")) << refused.error;
    ASSERT_EQ(2u, refused.masks.size());
    EXPECT_NEAR(0.35f, std::get<det::Box>(refused.masks[0].primitive).halfExtents.x, 1e-6f);
    EXPECT_FALSE(refused.logLines.empty());
}

// --- RigMaskWatcher ----------------------------------------------------------------------------

namespace
{
class RigWatch : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_file->write(rigText(), 100);
        auto reader = std::make_unique<srxr::RigMaskReader>(srxr_test::fakeRigMaskSource(m_file));
        const srxr::RigMaskLoad start = reader->loadFromSource();
        ASSERT_TRUE(start.accepted) << start.error;
        m_store.reserve(srxr::kMaxMaskVertices, srxr::kMaxMaskIndices);
        m_watcher = std::make_unique<srxr::RigMaskWatcher>(std::move(reader), srxr::MaskFileStamp{100, rigText().size()}, m_store,
            srxr::MaskMeshLimits{}, 0);
    }

    std::vector<std::string> poll()
    {
        std::vector<std::string> lines;
        m_watcher->poll(m_now += 1000, lines);
        return lines;
    }

    uint32_t publishedVertices()
    {
        uint32_t n = 0;
        m_store.read([&](const srxr::MaskMeshView& v) { n = v.vertexCount; });
        return n;
    }

    std::shared_ptr<srxr_test::FakeRigFile> m_file = std::make_shared<srxr_test::FakeRigFile>();
    srxr::MaskMeshStore m_store;
    std::unique_ptr<srxr::RigMaskWatcher> m_watcher;
    int64_t m_now = 0;
};
}  // namespace

TEST_F(RigWatch, UT35_UnchangedStampIsNotRead)
{
    const int reads = m_file->reads();
    poll();
    poll();
    EXPECT_EQ(reads, m_file->reads());
    EXPECT_EQ(0u, m_store.generation());
    EXPECT_EQ(0u, m_watcher->appliedChanges());
    EXPECT_EQ(2u, m_watcher->checks());
}

TEST_F(RigWatch, UT35_ChangedFileIsLoadedBuiltAndPublished)
{
    m_file->write(rigText(0.7, true), 101);
    const std::vector<std::string> lines = poll();
    EXPECT_EQ(1u, m_watcher->appliedChanges());
    EXPECT_EQ(1u, m_store.generation());
    // test box: 5 shells of 8; rim: 8 x 4 torus, soft 0 -> one shell.
    EXPECT_EQ(5u * 8u + 32u, publishedVertices());
    EXPECT_GE(linesWith(lines, "Rig masks now (live)"), 1u) << joinedLines(lines);
    m_store.read([&](const srxr::MaskMeshView& v) {
        EXPECT_EQ(2u, v.counts.masks);
        EXPECT_EQ(6u, v.counts.shells);
        EXPECT_NEAR(0.35f, std::fabs(v.positions[0]), 1e-5f);  // the core box is 0.7 wide
    });
    // The same stamp again: nothing more.
    poll();
    EXPECT_EQ(1u, m_store.generation());
}

TEST_F(RigWatch, UT35_StampMovingDuringTheReadIsLeftForTheNextCheck)
{
    // The first stat sees the file mid-write (stamp 101); by the stat after the read it is 102.
    m_file->write(rigText(0.7), 102);
    {
        std::lock_guard<std::mutex> lock(m_file->mutex);
        m_file->statQueue = {srxr::MaskFileStamp{101, 5}};
    }
    poll();
    EXPECT_EQ(0u, m_store.generation()) << "a file still being written was taken";
    poll();
    EXPECT_EQ(1u, m_store.generation());
}

TEST_F(RigWatch, UT35_RefusedMissingEmptyOrUnreadableFilesPublishNothing)
{
    m_file->write(rigText(0.0), 101);
    std::vector<std::string> lines = poll();
    EXPECT_EQ(0u, m_store.generation());
    EXPECT_EQ(1u, refusals(lines, "/rigs/0/masks/0/size_m/0 (line 13 ")) << joinedLines(lines);
    // The same error again (a new save with the same mistake): not logged again.
    m_file->write(rigText(0.0) + " ", 102);
    lines = poll();
    EXPECT_EQ(0u, refusals(lines, "/rigs/0/masks/0/size_m/0")) << joinedLines(lines);
    // Another error is.
    m_file->write(rigText(5.5), 103);
    lines = poll();
    EXPECT_EQ(1u, refusals(lines, "must be <= 5")) << joinedLines(lines);
    m_file->remove();
    poll();
    m_file->write("", 104);
    poll();
    m_file->failReads(105);
    poll();
    EXPECT_EQ(0u, m_store.generation());
    EXPECT_EQ(0u, m_watcher->appliedChanges());
    // A good file after all that is taken.
    m_file->write(rigText(0.65), 106);
    poll();
    EXPECT_EQ(1u, m_store.generation());
}

TEST_F(RigWatch, UT35_AllMasksOffPublishesAnEmptyMesh)
{
    m_file->write(rigText(0.6, false, false), 101);
    poll();
    EXPECT_EQ(1u, m_store.generation());
    EXPECT_EQ(0u, publishedVertices());
}

// A button's mask shows only the real world while the button is held (M17; UR-08, SR-01, IF-05).
TEST_F(RigWatch, UT35_AHeldButtonLightsItsMaskOnly)
{
    srxr::LayerMask plain = boxMask("plain", {0, 0, 0}, {0.1f, 0.1f, 0.1f}, 0, 0, 0, 0.25f);
    srxr::LayerMask dial = boxMask("dial", {1, 0, 0}, {0.1f, 0.1f, 0.1f}, 0, 0, 0, 0.25f);
    srxr::LayerMask knob = boxMask("knob", {2, 0, 0}, {0.1f, 0.1f, 0.1f}, 0, 0, 0, 0.25f);
    dial.group = knob.group = srxr::MaskGroup::ButtonBox;
    dial.buttonKey = 7;
    knob.buttonKey = 8;
    srxr::wheel::PressedButtons held{};
    uint32_t switches = 0;
    m_watcher->setMaskSwitches([&] { return switches; }, {plain, dial, knob}, 0u, {}, {});
    m_watcher->setButtons([&] { return held; });
    const auto alphas = [&] {
        std::vector<float> out;
        m_store.read([&](const srxr::MaskMeshView& v) {
            for (uint32_t i = 0; i < v.vertexCount; i += 8) out.push_back(v.alphas[i]);
        });
        return out;
    };
    poll();
    EXPECT_EQ(0u, m_store.generation()) << "nothing is held";
    held[0] = 99;  // another mask's, of another rig
    poll();
    EXPECT_EQ(0u, m_store.generation());
    held[1] = 7;
    EXPECT_EQ(1u, poll().size()) << "the first is logged";
    EXPECT_EQ((std::vector<float>{0.75f, 0.0f, 0.75f}), alphas());
    poll();
    EXPECT_EQ(1u, m_store.generation()) << "still held: no new mesh";
    held = {8, 7};
    EXPECT_TRUE(poll().empty());
    EXPECT_EQ((std::vector<float>{0.75f, 0.0f, 0.0f}), alphas());
    held = {7, 8};
    poll();
    EXPECT_EQ(2u, m_store.generation()) << "the same two in another order";
    held = {};
    poll();
    EXPECT_EQ((std::vector<float>{0.75f, 0.75f, 0.75f}), alphas());
    EXPECT_EQ(3u, m_watcher->lightChanges());
    EXPECT_EQ(0u, m_watcher->switchChanges());

    m_file->write(rigText(), 200);  // a new rig.json without buttons
    poll();
    const uint64_t generation = m_store.generation();
    held = {7};
    poll();
    EXPECT_EQ(generation, m_store.generation());
}

TEST_F(RigWatch, UT35_ThreadPollsAndStopsTwice)
{
    std::atomic<int> sunk{0};
    std::string error;
    ASSERT_TRUE(m_watcher->start(1, []() { return int64_t(0); }, [&](const std::string&) { ++sunk; }, error)) << error;
    m_file->write(rigText(0.7), 101);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (m_store.generation() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    EXPECT_EQ(1u, m_store.generation());
    m_watcher->stop();
    m_watcher->stop();
    const uint64_t checks = m_watcher->checks();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_EQ(checks, m_watcher->checks());
    EXPECT_GT(sunk.load(), 0);
}

TEST(RigLayerMesh, UT35_BuildLayerMeshEndsWithOneSummaryLine)
{
    det::Mesh mesh;
    std::vector<float> alphas;
    std::vector<std::string> lines;
    srxr::LayerMask bad = boxMask("bad", {0, 0, -1}, {0.1f, 0.1f, 0.1f});
    bad.realWorld = 2.0f;
    const srxr::MaskMeshCounts counts = srxr::buildLayerMesh({boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f}, 0, 0.01f, 2), bad}, {}, mesh, alphas, lines,
        "UT summary");
    EXPECT_EQ(1u, counts.masks);
    EXPECT_EQ(1u, counts.refused);
    EXPECT_EQ(3u, counts.shells);
    EXPECT_EQ(24u, mesh.positions.size());
    EXPECT_EQ(24u, alphas.size());
    ASSERT_EQ(3u, lines.size()) << joinedLines(lines);
    EXPECT_EQ(0u, lines.back().rfind("UT summary", 0)) << lines.back();
}

// --- The outline view (M6) -----------------------------------------------------------------
// From LayerMasks.h: each mask drawn gets one more shell, grown by the outline's width, as
// the last index section; no rings and alpha 0 cores meanwhile; a mask whose line doesn't
// fit or can't be inflated is drawn without it.

TEST(LayerMaskOutline, UT35_EachMaskGetsALineShellAsTheLastIndices)
{
    const srxr::MaskOutline outline{0.004f, {0.1f, 1.0f, 0.4f}};
    const Built b = build({boxMask("a", {0, 0, -1}, {0.1f, 0.2f, 0.3f}, 0.01f, 0.02f, 4, 0.5f), torusMask("rim", 0.15f, 0.02f, 16, 8)}, {}, &outline);
    ASSERT_TRUE(b.drawn);
    EXPECT_EQ(2u, b.report.drawn);
    EXPECT_EQ(4u, b.report.shells) << "no soft rings";
    ASSERT_EQ(2u * (8 + 16 * 8), b.mesh.positions.size());
    EXPECT_EQ(36u + 6 * 16 * 8, b.report.coreIndices);
    EXPECT_EQ(36u + 6 * 16 * 8, b.report.lineIndices);
    ASSERT_EQ(b.report.coreIndices + b.report.lineIndices, b.mesh.indices.size());
    EXPECT_TRUE(det::isClosed(b.mesh));
    // Cores use only alpha 0 vertices, lines only alpha 1 ones.
    for (size_t i = 0; i < b.mesh.indices.size(); ++i) {
        ASSERT_EQ(i < b.report.coreIndices ? 0.0f : 1.0f, b.alphas[b.mesh.indices[i]]) << i;
    }
    // The line lies width_m outside the mask, margin included.
    EXPECT_NEAR(0.11f, blockBounds(b.mesh, 0, 8).max.x, 1e-6f);
    EXPECT_NEAR(0.114f, blockBounds(b.mesh, 8, 8).max.x, 1e-6f);
    EXPECT_NEAR(0.174f, blockBounds(b.mesh, 16 + 128, 128).max.x, 1e-5f);
}

// --- Masks that turn with the wheel (M7) ------------------------------------------------------

TEST(LayerMaskTurning, UT35_TurningMasksAreTheLastVertices)
{
    const det::WheelHub hub{{0.0f, -0.3f, -0.45f}, {0.0f, 0.0f, -1.0f}};
    srxr::LayerMask spoke = boxMask("spoke", {0, 0, -1}, {0.1f, 0.2f, 0.3f}, 0.0f, 0.02f, 2);
    spoke.turnsAbout = hub;
    const srxr::LayerMask rim = torusMask("rim", 0.15f, 0.02f, 16, 8);
    const srxr::LayerMask box = boxMask("box", {5, 0, -1}, {0.1f, 0.1f, 0.1f});
    const srxr::MaskOutline outline{0.004f, {1, 1, 1}};
    for (const bool outlined : {false, true}) {
        SCOPED_TRACE(outlined);
        const Built b = build({spoke, rim, box}, {}, outlined ? &outline : nullptr);
        const Built still = build({boxMask("spoke", {0, 0, -1}, {0.1f, 0.2f, 0.3f}, 0.0f, 0.02f, 2), rim, box}, {}, outlined ? &outline : nullptr);
        ASSERT_EQ(3u, b.report.drawn);
        EXPECT_EQ(outlined ? 16u : 24u, b.report.turningVertices) << "core and rings, or core and line";
        EXPECT_EQ(hub.center.z, b.report.hub.center.z);
        ASSERT_EQ(still.mesh.positions.size(), b.mesh.positions.size());
        EXPECT_EQ(0u, still.report.turningVertices);
        EXPECT_EQ(still.report.coreIndices, b.report.coreIndices);
        EXPECT_EQ(still.report.lineIndices, b.report.lineIndices);
        const size_t first = b.mesh.positions.size() - b.report.turningVertices;
        EXPECT_NEAR(-1.0f, blockBounds(b.mesh, first, 8).max.z + blockBounds(b.mesh, first, 8).min.z + 1.0f, 1e-5f) << "the spoke, centred on z = -1";
        EXPECT_NEAR(5.0f, 0.5f * (blockBounds(b.mesh, first - (outlined ? 16 : 8), 8).max.x + blockBounds(b.mesh, first - (outlined ? 16 : 8), 8).min.x), 1e-5f);
        // No triangle joins turning and still vertices.
        for (size_t t = 0; t < b.mesh.indices.size(); t += 3) {
            const bool turning = b.mesh.indices[t] >= first;
            ASSERT_EQ(turning, b.mesh.indices[t + 1] >= first);
            ASSERT_EQ(turning, b.mesh.indices[t + 2] >= first);
        }
        EXPECT_NE(std::string::npos, b.report.lines[0].find("'spoke'")) << "the log stays in rig.json's order";
        EXPECT_EQ(1u, linesWith(b.report.lines, "turns with the wheel"));
    }
}

TEST(LayerMaskOutline, UT35_ALineThatDoesntFitCostsOnlyTheLine)
{
    const srxr::MaskOutline outline{0.004f, {1, 1, 1}};
    srxr::MaskMeshLimits limits;
    limits.maxVertices = 24;  // both boxes and one line
    const std::vector<srxr::LayerMask> two = {boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f}), boxMask("b", {1, 0, -1}, {0.1f, 0.1f, 0.1f})};
    const Built b = build(two, limits, &outline);
    EXPECT_EQ(2u, b.report.drawn) << "a mask is never given up for a line";
    EXPECT_EQ(0u, b.report.refused);
    EXPECT_EQ(36u, b.report.lineIndices);
    EXPECT_EQ(1u, linesWith(b.report.lines, "no outline")) << joinedLines(b.report.lines);

    // A ring whose hole the line would close.
    const srxr::MaskOutline wide{0.05f, {1, 1, 1}};
    const Built ring = build({torusMask("rim", 0.06f, 0.02f, 16, 8)}, {}, &wide);
    EXPECT_TRUE(ring.drawn);
    EXPECT_EQ(0u, ring.report.lineIndices);
    EXPECT_EQ(1u, linesWith(ring.report.lines, "no outline")) << joinedLines(ring.report.lines);
}

TEST(LayerMaskOutline, UT35_TheLineAndItsColourReachTheRenderersMesh)
{
    const srxr::MaskOutline outline{0.004f, {0.1f, 1.0f, 0.4f}};
    EXPECT_EQ(nullptr, srxr::wantedOutline(outline, 0u));
    EXPECT_EQ(&outline, srxr::wantedOutline(outline, srxr::kMaskOutlineOn));
    det::Mesh mesh;
    std::vector<float> alphas;
    std::vector<std::string> lines;
    const srxr::MaskMeshCounts counts = srxr::buildLayerMesh({boxMask("a", {0, 0, -1}, {0.1f, 0.1f, 0.1f})}, {}, mesh, alphas, lines, "UT", &outline);
    srxr::MaskMeshStore store;
    ASSERT_TRUE(store.publish(mesh, alphas, counts));
    store.read([&](const srxr::MaskMeshView& view) {
        const srxr::MaskMeshData data = srxr::meshDataOf(view);
        EXPECT_EQ(72u, data.indexCount);
        EXPECT_EQ(36u, data.coreIndexCount);
        EXPECT_EQ(36u, data.lineIndexCount);
        EXPECT_EQ(1.0f, data.lineColor[1]);
        EXPECT_EQ(0.4f, data.lineColor[2]);
        srxr::MaskRendererError error;
        EXPECT_TRUE(srxr::checkMaskMesh(data, error)) << error.text;
        srxr::MaskMeshData bad = data;
        bad.lineIndexCount = 39;  // overlaps the cores
        EXPECT_FALSE(srxr::checkMaskMesh(bad, error));
        bad = data;
        bad.lineIndexCount = 75;  // more than there are
        EXPECT_FALSE(srxr::checkMaskMesh(bad, error));
        bad = data;
        bad.lineColor[0] = 1.5f;
        EXPECT_FALSE(srxr::checkMaskMesh(bad, error));
        bad = data;
        bad.coreIndexCount = 0;
        EXPECT_EQ(36u, srxr::coreIndicesOf(bad)) << "0: everything but the lines";
    });
}

// --- MaskGroup and switchedOnMasks (M4 hook-up of the mask switches) -----------------------
// From LayerMasks.h: a mask is kept when its group's switch is on in the packed word
// (packMaskSwitches); group None (the M3 test box) is always kept; the order stays; hidden
// counts what was left out.

TEST(LayerMaskSwitches, UT35_EachSwitchHidesOnlyItsOwnGroupAndNoneIsAlwaysKept)
{
    using srxr::MaskGroup;
    std::vector<srxr::LayerMask> masks(5);
    const MaskGroup groups[5] = {MaskGroup::Cabin, MaskGroup::Wheel, MaskGroup::ButtonBox, MaskGroup::None, MaskGroup::Cabin};
    for (int i = 0; i < 5; ++i) {
        masks[i].name = "m" + std::to_string(i);
        masks[i].group = groups[i];
    }
    struct Case {
        srxr::MaskSwitches switches;
        std::vector<std::string> kept;
    };
    const Case cases[] = {
        {{true, true, true}, {"m0", "m1", "m2", "m3", "m4"}},
        {{false, true, true}, {"m1", "m2", "m3"}},
        {{true, false, true}, {"m0", "m2", "m3", "m4"}},
        {{true, true, false}, {"m0", "m1", "m3", "m4"}},
        {{false, false, false}, {"m3"}},
    };
    for (const Case& c : cases) {
        const uint32_t bits = srxr::packMaskSwitches(c.switches);
        SCOPED_TRACE(testing::Message() << "bits " << bits);
        uint32_t hidden = 99;
        const std::vector<srxr::LayerMask> on = srxr::switchedOnMasks(masks, bits, &hidden);
        std::vector<std::string> names;
        for (const srxr::LayerMask& m : on) names.push_back(m.name);
        EXPECT_EQ(c.kept, names);
        EXPECT_EQ(masks.size() - c.kept.size(), hidden);
        for (const srxr::LayerMask& m : masks) {
            const bool kept = std::find(c.kept.begin(), c.kept.end(), m.name) != c.kept.end();
            EXPECT_EQ(kept, srxr::maskSwitchedOn(m.group, bits)) << m.name;
        }
    }
    EXPECT_TRUE(srxr::maskSwitchedOn(MaskGroup::None, 0xffffffffu)) << "no switch hides the test box";
    EXPECT_TRUE(srxr::switchedOnMasks({}, 0x7u).empty());
    EXPECT_STREQ("cabin", srxr::toString(MaskGroup::Cabin));
    EXPECT_STREQ("button box", srxr::toString(MaskGroup::ButtonBox));
}

TEST(LayerMaskSwitches, UT35_TheM3TestBoxBelongsToNoGroup)
{
    const std::vector<srxr::LayerMask> masks = srxr::layerMasksFromSettings(srxr::defaultMaskSettings());
    ASSERT_EQ(1u, masks.size());
    EXPECT_EQ(srxr::MaskGroup::None, masks[0].group);
}
