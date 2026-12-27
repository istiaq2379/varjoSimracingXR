// UT-15, a mask mesh uploaded in steps while newer ones keep coming (M5; SR-07, SR-19): a
// key held in the headset menu must not freeze the masks. Written from LayerMasks.h
// (MaskMeshStore::tryUse), MaskRenderer.h (the upload in steps) and src/varjo/README.md
// ("Live"), not from the .cpp files.
//
// Not covered: the real GPU copies (MaskRendererWarpTest.cpp) and how it looks (IT-18).

#include <gtest/gtest.h>

#include "FrameHookTestGame.hpp"
#include "LayerMasks.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr uint32_t kVertices = 600;

// A mesh in which every position and alpha says which one it is.
struct NumberedMesh {
    explicit NumberedMesh(uint32_t n, uint32_t vertices = kVertices) : alphas(vertices, alphaOf(n))
    {
        const float x = static_cast<float>(n);
        mesh.positions.assign(vertices, srxr::detection::Vec3{x, x, x});
        for (uint32_t i = 0; i < vertices; ++i) mesh.indices.push_back(i);
        counts.masks = n;
        counts.shells = 1;
        counts.coreIndices = vertices;
    }
    static float alphaOf(uint32_t n) { return static_cast<float>(n % 128) / 128.0f; }
    srxr::detection::Mesh mesh;
    std::vector<float> alphas;
    srxr::MaskMeshCounts counts;
};

bool isWhole(const srxr::MaskMeshView& v, uint32_t n, uint32_t vertices = kVertices)
{
    if (v.vertexCount != vertices || v.indexCount != vertices || v.counts.masks != n) return false;
    for (uint32_t i = 0; i < 3 * vertices; ++i) {
        if (v.positions[i] != static_cast<float>(n)) return false;
    }
    for (uint32_t i = 0; i < vertices; ++i) {
        if (v.alphas[i] != NumberedMesh::alphaOf(n) || v.indices[i] != i) return false;
    }
    return true;
}
bool publish(srxr::MaskMeshStore& store, const NumberedMesh& m) { return store.publish(m.mesh, m.alphas, m.counts); }
}  // namespace

// ---- The store ---------------------------------------------------------------------------------

TEST(MeshUploadStore, UT15_AMeshBeingUploadedStaysTheSameAndOnlyTheNewestWaits)
{
    srxr::MaskMeshStore store;
    int calls = 0;
    EXPECT_FALSE(store.tryUse(0, [&](const srxr::MaskMeshView&, uint64_t) { return ++calls > 0; }));
    EXPECT_EQ(0, calls) << "nothing published yet";

    ASSERT_TRUE(publish(store, NumberedMesh(1)));
    const float* positions = nullptr;
    ASSERT_TRUE(store.tryUse(0, [&](const srxr::MaskMeshView& v, uint64_t generation) {
        EXPECT_EQ(1u, generation);
        EXPECT_TRUE(isWhole(v, 1));
        positions = v.positions;
        return true;
    }));
    // Four newer ones, of other sizes too, between the steps.
    for (uint32_t n = 2; n <= 5; ++n) {
        SCOPED_TRACE(n);
        ASSERT_TRUE(publish(store, NumberedMesh(n, n * 300)));
        EXPECT_EQ(n, store.generation());
        EXPECT_EQ(n, store.latestGeneration());
        ASSERT_TRUE(store.tryUse(1, [&](const srxr::MaskMeshView& v, uint64_t generation) {
            EXPECT_EQ(1u, generation);
            EXPECT_TRUE(isWhole(v, 1));
            EXPECT_EQ(positions, v.positions) << "the renderer remembered these arrays";
            return n < 5;  // the last step
        }));
        store.read([&](const srxr::MaskMeshView& v) { EXPECT_TRUE(isWhole(v, n, n * 300)) << "a new session starts with the newest"; });
    }
    ASSERT_TRUE(store.tryUse(0, [&](const srxr::MaskMeshView& v, uint64_t generation) {
        EXPECT_EQ(5u, generation) << "2, 3 and 4 are skipped";
        EXPECT_TRUE(isWhole(v, 5, 1500));
        return false;
    }));
}

TEST(MeshUploadStore, UT15_AnUploadThatNeverFinishedBlocksNothing)
{
    srxr::MaskMeshStore store;
    ASSERT_TRUE(publish(store, NumberedMesh(1)));
    ASSERT_TRUE(store.tryUse(0, [](const srxr::MaskMeshView&, uint64_t) { return true; }));
    ASSERT_TRUE(publish(store, NumberedMesh(2)));
    // The session ended there. The next one has no upload under way.
    for (uint32_t n = 3; n <= 8; ++n) {
        SCOPED_TRACE(n);
        ASSERT_TRUE(publish(store, NumberedMesh(n)));
        const bool finish = n % 2 == 0;
        ASSERT_TRUE(store.tryUse(0, [&](const srxr::MaskMeshView& v, uint64_t generation) {
            EXPECT_EQ(n, generation);
            EXPECT_TRUE(isWhole(v, n));
            return !finish;
        }));
    }
}

TEST(MeshUploadStore, UT15_PublishingDuringAnUploadDoesNotAllocateWithinTheReserve)
{
    srxr::MaskMeshStore store;
    store.reserve(3000, 3000);
    const NumberedMesh meshes[] = {NumberedMesh(1, 300), NumberedMesh(2, 3000), NumberedMesh(3, 900), NumberedMesh(4, 3000)};
    bool ok = true;
    srxr_test::startCountingAllocations();
    ok = publish(store, meshes[0]) && ok;
    ok = store.tryUse(0, [](const srxr::MaskMeshView&, uint64_t) { return true; }) && ok;
    ok = publish(store, meshes[1]) && ok;
    ok = publish(store, meshes[2]) && ok;
    ok = store.tryUse(1, [](const srxr::MaskMeshView&, uint64_t) { return false; }) && ok;
    ok = store.tryUse(0, [](const srxr::MaskMeshView&, uint64_t) { return true; }) && ok;
    ok = publish(store, meshes[3]) && ok;
    const uint64_t allocations = srxr_test::stopCountingAllocations();
    EXPECT_TRUE(ok);
    EXPECT_EQ(0u, allocations);
}

TEST(MeshUploadStore, UT15_StepsAndPublishesOnTwoThreadsNeverMixMeshes)
{
    srxr::MaskMeshStore store;
    store.reserve(kVertices, kVertices);
    ASSERT_TRUE(publish(store, NumberedMesh(1)));
    std::atomic<bool> stop{false};
    std::atomic<bool> refused{false};
    std::thread watcher([&] {
        for (uint32_t n = 2; !stop; ++n) {
            if (!publish(store, NumberedMesh(n))) refused = true;
            std::this_thread::yield();
        }
    });
    int uploads = 0, mixed = 0, overtaken = 0;  // overtaken: a newer mesh came during the upload
    uint64_t uploading = 0, last = 0;
    int step = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while ((uploads < 300 || overtaken < 100) && std::chrono::steady_clock::now() < deadline) {
        store.tryUse(uploading, [&](const srxr::MaskMeshView& v, uint64_t generation) {
            if (uploading == 0) {
                step = 0;
                if (generation < last) ++mixed;
            } else if (generation != uploading) {
                ++mixed;
            }
            if (!isWhole(v, static_cast<uint32_t>(generation))) ++mixed;
            uploading = generation;
            if (++step < 10) return true;
            if (store.latestGeneration() > generation) ++overtaken;
            last = generation;
            uploading = 0;
            ++uploads;
            return false;
        });
        std::this_thread::yield();
    }
    stop = true;
    watcher.join();
    EXPECT_FALSE(refused);
    EXPECT_GE(uploads, 300) << "uploads go on finishing";
    EXPECT_GE(overtaken, 100);
    EXPECT_EQ(0, mixed);
}

// ---- Through the hooks, with a renderer that uploads in steps ------------------------------------

namespace
{
struct StepRecord {
    std::vector<float> base;  // positions the first session started with
    int startVersion = -1;    // version of the latest session's start mesh
    int begins = 0, steps = 0, mixed = 0, tooMany = 0;
    std::vector<int> finished;  // the versions switched to
};

// Copies the position bytes a piece at a time from the arrays beginMeshUpload got, as the
// D3D11 renderer does.
class StepRenderer final : public srxr::MaskRenderer
{
public:
    explicit StepRenderer(StepRecord& record) : m_record(record) {}
    bool startSession(const srxr::MaskSessionDesc& desc, srxr::MaskRendererError&) override
    {
        const std::vector<float> positions(desc.positions, desc.positions + 3 * static_cast<size_t>(desc.vertexCount));
        if (m_record.base.empty()) m_record.base = positions;
        m_copy.resize(3 * srxr::kMaxMaskVertices);
        m_record.startVersion = versionOf(positions.data(), desc.vertexCount);
        return true;
    }
    bool addSwapchain(uint64_t, const srxr::MaskSwapchainDesc&, void* const*, uint32_t, srxr::MaskRendererError&) override { return true; }
    bool updateMesh(const srxr::MaskMeshData&, srxr::MaskRendererError&) override { return false; }
    bool beginMeshUpload(const srxr::MaskMeshData& mesh, srxr::MaskRendererError&) override
    {
        ++m_record.begins;
        m_mesh = mesh;
        m_done = 0;
        return true;
    }
    srxr::MaskUploadStep stepMeshUpload(uint32_t budget, srxr::MaskRendererError&) override
    {
        ++m_record.steps;
        const size_t positions = 3 * static_cast<size_t>(m_mesh.vertexCount) * sizeof(float);
        const size_t total = positions + m_mesh.vertexCount * sizeof(float) + m_mesh.indexCount * sizeof(uint32_t);
        const size_t to = budget == 0 ? total : std::min(total, m_done + budget);
        for (size_t i = m_done / sizeof(float); i < std::min(to, positions) / sizeof(float); ++i) m_copy[i] = m_mesh.positions[i];
        m_done = to;
        return m_done == total ? srxr::MaskUploadStep::Ready : srxr::MaskUploadStep::InProgress;
    }
    bool finishMeshUpload(srxr::MaskRendererError&) override
    {
        m_record.finished.push_back(versionOf(m_copy.data(), m_mesh.vertexCount));
        return true;
    }
    void removeSwapchain(uint64_t) override {}
    bool draw(uint64_t, uint32_t, const srxr::MaskEyeDraw*, uint32_t, srxr::MaskRendererError&) override { return true; }
    void takeTiming(srxr::MaskTiming& timing) override { timing = srxr::MaskTiming{}; }
    void endSession() override {}

private:
    // The rim is version x 1 cm to the right of the start; a mix of two gives -1.
    int versionOf(const float* positions, uint32_t vertexCount)
    {
        if (3 * static_cast<size_t>(vertexCount) != m_record.base.size() || vertexCount == 0) return -1;
        const float shift = positions[0] - m_record.base[0];
        for (uint32_t v = 0; v < vertexCount; ++v) {
            if (std::fabs(positions[3 * v] - m_record.base[3 * v] - shift) > 1e-4f) {
                ++m_record.mixed;
                return -1;
            }
        }
        return static_cast<int>(std::lround(shift * 100.0f));
    }
    StepRecord& m_record;
    srxr::MaskMeshData m_mesh;
    size_t m_done = 0;
    std::vector<float> m_copy;
};

constexpr uint32_t kBudget = 256 * 1024;
constexpr int kStepsNearTheCap = 10;  // 65536 vertices of 16 bytes and 393216 indices of 4
}  // namespace

class FrameHookMeshUpload : public FrameHookMaskRig
{
protected:
    void SetUp() override
    {
        FrameHookMaskRig::SetUp();
        m_rig->write(rimAt(0), ++m_stamp);
    }
    srxr::FrameHookSettings stepSettings()
    {
        srxr::FrameHookSettings s = rigSettings();
        s.maskUploadBytesPerFrame = kBudget;
        s.makeMaskRenderer = [this] { return std::make_unique<StepRenderer>(m_record); };
        return s;
    }
    // One mask as fine as the cap allows, version x 1 cm to the right.
    static std::string rimAt(int version)
    {
        std::string text = hardRig(false, true);
        const auto put = [&text](const std::string& from, const std::string& to) {
            const size_t at = text.find(from);
            ASSERT_NE(std::string::npos, at) << from;
            text.replace(at, from.size(), to);
        };
        char position[64];
        std::snprintf(position, sizeof(position), "[%.2f, -0.3, -0.45]", version * 0.01);
        put("[0.0, -0.3, -0.45]", position);
        put("\"major_segments\": 8", "\"major_segments\": 256");
        put("\"minor_segments\": 4", "\"minor_segments\": 256");
        return text;
    }
    StepRecord m_record;
};

TEST_F(FrameHookMeshUpload, UT15_ChangesFasterThanAnUploadStillShowAndTheLastOneWins)
{
    MaskGame g;
    auto layer = rigGame(g, stepSettings());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(srxr::kMaxMaskVertices, layer->maskStatus().meshVertices) << "a mesh at the cap";
    constexpr int kChanges = 14;
    for (int v = 1; v <= kChanges; ++v) {
        change(*layer, rimAt(v));  // a key held down: every 0.1 s
        for (int f = 0; f < 9; ++f) {
            const int before = m_record.steps;
            ASSERT_EQ(0, g.frame());
            EXPECT_LE(m_record.steps - before, 1) << "one step a frame";
        }
        // Never more than the upload under way and the one after it behind.
        const int shown = m_record.finished.empty() ? 0 : m_record.finished.back();
        EXPECT_GE(shown, v - 2);
    }
    EXPECT_GE(m_record.finished.size(), 10u) << "126 frames, 10 for an upload";
    EXPECT_EQ(m_record.begins - 1, static_cast<int>(m_record.finished.size())) << "no upload started again; one is under way";
    ASSERT_EQ(0, g.frames(2 * kStepsNearTheCap + 2));
    EXPECT_EQ(kChanges, m_record.finished.back());
    EXPECT_TRUE(std::is_sorted(m_record.finished.begin(), m_record.finished.end()));
    EXPECT_EQ(std::adjacent_find(m_record.finished.begin(), m_record.finished.end()), m_record.finished.end()) << "none uploaded twice";
    EXPECT_EQ(0, m_record.mixed);
    EXPECT_EQ(m_record.finished.size(), layer->maskStatus().meshUploads);
    EXPECT_EQ(static_cast<int>(m_record.finished.size()) * kStepsNearTheCap, m_record.steps);
    const int steps = m_record.steps;
    ASSERT_EQ(0, g.frames(5));
    EXPECT_EQ(steps, m_record.steps) << "nothing to upload any more";
    expectMaskedFrameWentDown(g);
    endGame(g);
}

TEST_F(FrameHookMeshUpload, UT15_AnUploadCutOffBySessionEndDoesNotBlockTheNextSession)
{
    MaskGame g;
    auto layer = rigGame(g, stepSettings());
    ASSERT_FALSE(HasFatalFailure());
    change(*layer, rimAt(1));
    ASSERT_EQ(0, g.frames(3));
    ASSERT_EQ(3, m_record.steps);
    change(*layer, rimAt(2));
    for (XrSwapchain& s : g.swapchains) {
        ASSERT_EQ(XR_SUCCESS, g.destroySwapchain(s));
        s = XR_NULL_HANDLE;
    }
    ASSERT_EQ(XR_SUCCESS, g.destroySession(g.session));
    ASSERT_TRUE(m_record.finished.empty());

    fakeNext().createSwapchainCalls = 0;  // the runtime reuses the handles startSession expects
    ASSERT_NO_FATAL_FAILURE(startSession(g));
    EXPECT_EQ(2, m_record.startVersion) << "the newest mesh, whole";
    ASSERT_EQ(0, g.frames(3));
    expectMaskedFrameWentDown(g);
    EXPECT_TRUE(m_record.finished.empty()) << "the start mesh is the newest already";
    change(*layer, rimAt(3));
    ASSERT_EQ(0, g.frames(4));
    change(*layer, rimAt(4));
    ASSERT_EQ(0, g.frames(2 * kStepsNearTheCap));
    EXPECT_EQ((std::vector<int>{3, 4}), m_record.finished);
    EXPECT_EQ(0, m_record.mixed);
    endGame(g);
}
