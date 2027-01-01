// UT-13 in the layer (M9, SR-05, SR-11): XR_EXT_hand_tracking asked for only when wanted and
// never at the cost of the game's own instance; the joints located in the game's space; the
// hand mesh handed to the renderer once a frame; trackers gone with the session.

#include "FrameHookTestGame.hpp"

#include "HandMask.h"
#include "WheelShare.h"

#include <filesystem>
#include <random>
#include <stdexcept>

namespace
{
using srxr::detection::HandMask;
}

class FrameHookHands : public FrameHookMaskRigSwitches
{
protected:
    srxr::FrameHookSettings handSettings(bool want = true)
    {
        srxr::FrameHookSettings s = switchSettings();
        s.logQueueLines = 512;
        s.wantHandTracking = [want] { return want; };
        return s;
    }
    static size_t askedFor()
    {
        const auto& e = fakeNext().createExtensions;
        return static_cast<size_t>(std::count(e.begin(), e.end(), XR_EXT_HAND_TRACKING_EXTENSION_NAME));
    }
    static srxr_test::FakeRenderer& renderer() { return srxr_test::fakeRenderer(); }
};

TEST_F(FrameHookHands, UT13_TheHandsAreDrawnInTheGamesSpaceAndTheTrackersGo)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings());
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(1, fakeNext().createCalls);
    EXPECT_EQ(1u, askedFor());
    EXPECT_EQ(3u, fakeNext().createExtensions.size()) << "the game's own two stay";
    EXPECT_EQ(1, renderer().startHandsCalls);
    EXPECT_EQ(2, fakeNext().handTrackersCreated);
    EXPECT_EQ(g.space, fakeNext().handLocateSpace);
    EXPECT_EQ(3 * HandMask::kShellVertices, renderer().handVertices) << "core and the built-in two soft rings";
    EXPECT_EQ(3 * HandMask::kShellIndices, renderer().handIndices);

    const int locates = fakeNext().handLocates, updates = renderer().updateHandsCalls;
    ASSERT_EQ(0, g.frames(5));
    EXPECT_EQ(locates + 10, fakeNext().handLocates) << "both hands, once a frame for both eyes";
    EXPECT_EQ(updates + 5, renderer().updateHandsCalls);
    // The first capsule starts at the wrist (joint 1) with its radius and the built-in margin.
    EXPECT_NEAR(fakeNext().handAt.x, renderer().handFirst[0], 1e-4f);
    EXPECT_NEAR(fakeNext().handAt.y + 0.01f - 0.02f, renderer().handFirst[1], 1e-4f);
    // Its matrix is the game's eye, with no rig in between.
    const srxr_test::FakeRendererDraw& d = renderer().draws[renderer().drawCalls - 1];
    const srxr::mask::Mat4 eye = srxr::mask::clipFromMesh(toFov(g.views[1].fov), toPose(g.views[1].pose), srxr::detection::identityPose(),
        maskLoad(srxr::LayerMode::Mask).settings.nearM, maskLoad(srxr::LayerMode::Mask).settings.farM);
    for (int k = 0; k < 16; ++k) EXPECT_NEAR(eye.m[k], d.eyes[0].clipFromHands[k], 1e-5f);

    const auto destroy = reinterpret_cast<PFN_xrDestroySession>(lookup(g.request, g.instance, "xrDestroySession"));
    EXPECT_EQ(XR_SUCCESS, destroy(g.session));
    EXPECT_EQ(2, fakeNext().handTrackersDestroyed);
}

TEST_F(FrameHookHands, UT13_NothingIsAllocatedPerFrame)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    srxr::FrameHookSettings settings = handSettings();
    settings.timingWindowNs = 100'000 * kMs;  // no summary line meanwhile
    auto layer = rigGame(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    const int locates = fakeNext().handLocates;
    srxr_test::startCountingAllocations();
    int failures = g.frames(10);
    fakeNext().handActive[0] = false;  // one hand lost: held, then the wheel's wider mask
    failures += g.frames(40);
    const uint64_t allocations = srxr_test::stopCountingAllocations();
    EXPECT_EQ(0, failures);
    EXPECT_EQ(0u, allocations);
    EXPECT_EQ(locates + 100, fakeNext().handLocates);
}

TEST_F(FrameHookHands, UT13_ARuntimeWithoutHandTrackingStillGetsTheGamesOwnInstance)
{
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings());  // masked frames, as ever
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(2, fakeNext().createCalls);
    EXPECT_EQ(0u, askedFor());
    EXPECT_EQ(2u, fakeNext().createExtensions.size());
    EXPECT_EQ(0, fakeNext().handLocates);
    EXPECT_GT(renderer().handVertices, 0u) << "the wheel's wider mask stands in";
}

TEST_F(FrameHookHands, UT13_NotWantedMeansNothingAsked)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings(false));
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(0u, askedFor());
    EXPECT_EQ(0, fakeNext().handTrackersCreated);
}

TEST_F(FrameHookHands, UT13_TheSwitchAndTheHandsAlone)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, false, false), ++m_stamp);  // no mask but the hands
    MaskGame g;
    auto layer = rigGame(g, handSettings());  // expects a masked frame
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_GT(renderer().handVertices, 0u);

    flip(*layer, "hands = off\n");
    const int locates = fakeNext().handLocates;
    ASSERT_EQ(0, g.frames(3));
    EXPECT_EQ(0u, renderer().handVertices);
    EXPECT_LE(fakeNext().handLocates, locates + 2) << "only the frame that took the switch may have looked";
    expectGamesFrameWentDown(g);

    flip(*layer, "hands = on\n");
    ASSERT_EQ(0, g.frames(3));
    EXPECT_GT(renderer().handVertices, 0u);
}

TEST_F(FrameHookHands, UT13_LostHandsAndFailuresNeverTakeTheMasksAway)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings());
    ASSERT_FALSE(HasFatalFailure());
    fakeNext().handLocateResult = XR_ERROR_RUNTIME_FAILURE;
    ASSERT_EQ(0, g.frames(40));
    EXPECT_EQ(srxr::FrameHookLayer::MaskState::On, layer->maskStatus().state);
    EXPECT_GT(renderer().handVertices, 0u) << "the wheel's wider mask";
    flip(*layer, "wheel = off\n");  // no wheel masks: no wider one either
    ASSERT_EQ(0, g.frames(3));
    EXPECT_EQ(0u, renderer().handVertices);

    flip(*layer, "wheel = on\n");
    renderer().handsResult = false;
    ASSERT_EQ(0, g.frames(3));
    const int updates = renderer().updateHandsCalls;
    ASSERT_EQ(0, g.frames(3));
    EXPECT_EQ(updates, renderer().updateHandsCalls) << "given up for the session";
    EXPECT_EQ(srxr::FrameHookLayer::MaskState::On, layer->maskStatus().state);
}

// pipeline.json (UT-19 in the layer): a mask source it leaves out is never built, whatever
// the switches and rig.json say, also after rig.json changes.
TEST_F(FrameHookHands, UT19_OnlyTheListedMaskSourcesAreBuilt)
{
    fakeNext().handTracking = true;
    m_rig->pipeline = R"({"version": 1, "angle_source": "none", "anchor_source": "stage_space", "mask_sources": ["cabin"],
        "filters": {"hands": "none"}, "render_route": "alpha_in_game_frame"})";
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings());
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(kDefaultRigVertices, renderer().meshVertexCount) << "the box without the rim";
    EXPECT_EQ(0u, renderer().handVertices);
    EXPECT_EQ(0, fakeNext().handLocates);
    change(*layer, rigJson(0.7, true, true));
    ASSERT_EQ(0, g.frames(5));
    EXPECT_GE(renderer().updateMeshCalls, 1);
    EXPECT_EQ(0u, renderer().handVertices);
}

TEST_F(FrameHookHands, UT19_ABadPipelineIsNamedInTheLogAndTheBuiltInOneRuns)
{
    fakeNext().handTracking = true;
    m_rig->pipeline = R"({"version": 1, "angle_source": "directinput", "anchor_source": "stage_space", "mask_sources": ["wheel", "feet"],
        "filters": {"hands": "one_euro"}, "render_route": "alpha_in_game_frame"})";
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings());
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_GT(renderer().meshVertexCount, kDefaultRigVertices);
    EXPECT_GT(renderer().handVertices, 0u);
    srxr::RigMaskReader reader(srxr_test::fakeRigMaskSource(m_rig));
    std::string lines;
    for (const std::string& line : reader.loadFromSource().logLines) lines += line + "\n";
    EXPECT_NE(std::string::npos, lines.find("/mask_sources/1")) << lines;
}

// M12: the launcher says the car is in the pits, and the hands get more room.
TEST_F(FrameHookHands, UT13_TheHandsWidenInThePits)
{
    static srxr::wheel::WheelShareBlock block;
    class Os final : public srxr::wheel::WheelShareOs
    {
    public:
        srxr::wheel::WheelShareBlock* createBlock(srxr::panel::PanelError&) noexcept override { return &block; }
        const srxr::wheel::WheelShareBlock* openBlock() noexcept override { return &block; }
        void closeBlock() noexcept override {}
    };
    block.magic = block.version = 0;
    Os os;
    srxr::wheel::WheelShareWriter launcher(os);
    srxr::panel::PanelError error;
    ASSERT_TRUE(launcher.start(error));

    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    srxr::FrameHookSettings s = handSettings();
    s.makeWheelShareOs = [](srxr::panel::PanelError&) { return std::make_unique<Os>(); };
    MaskGame g;
    auto layer = rigGame(g, s);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(0, g.frames(40));
    const float driving = renderer().handFirst[1];
    ASSERT_TRUE(launcher.publishCar({20.0f, true}, srxr_test::fakeClockNs()));
    ASSERT_EQ(0, g.frames(60));
    EXPECT_NEAR(driving - 0.04f, renderer().handFirst[1], 1e-3f) << "the built-in still margin, all around";
    ASSERT_TRUE(launcher.publishCar({20.0f, false}, srxr_test::fakeClockNs()));
    ASSERT_EQ(0, g.frames(60));
    EXPECT_NEAR(driving, renderer().handFirst[1], 1e-3f);
    ASSERT_TRUE(launcher.publishCar({0.1f, false}, srxr_test::fakeClockNs()));
    ASSERT_EQ(0, g.frames(60));
    EXPECT_NEAR(driving - 0.04f, renderer().handFirst[1], 1e-3f) << "standing on the grid";
}

// ST-07's part without a headset (SR-11): tracking, spaces, hands and images fail at random for
// five minutes of frames. Every frame goes down, as the game's own or masked and never as
// something in between, and the masks are back right after each failure.
TEST_F(FrameHookHands, UT15_ARaceWithFailuresNeverLosesAFrame)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, handSettings());
    ASSERT_FALSE(HasFatalFailure());
    const XrViewStateFlags good = fakeNext().viewStateFlags;
    std::mt19937 random(12);
    int faults = 0, unmasked = 0, allGoodUnmasked = 0;
    for (int f = 0; f < 27000 && !HasFailure();) {
        const uint32_t kind = random() % 32;  // several at a time
        const int length = 1 + static_cast<int>(random() % 30);
        fakeNext().viewStateFlags = (kind & 1) != 0 ? 0 : good;
        fakeNext().locateSpaceResult = (kind & 2) != 0 ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS;
        fakeNext().handLocateResult = (kind & 4) != 0 ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS;
        g.noProjection = (kind & 8) != 0;
        g.skipWait[0] = g.skipWait[1] = (kind & 16) != 0;
        faults += kind != 0 ? 1 : 0;
        for (int i = 0; i < length; ++i, ++f) {
            const int ends = fakeNext().endCalls;
            ASSERT_EQ(0, g.frame()) << f;
            ASSERT_EQ(ends + 1, fakeNext().endCalls) << f;
            ASSERT_TRUE(g.gameStructsUnchanged()) << f;
            if (fakeNext().endInfoPtr == &g.endInfo) {
                ++unmasked;
            } else {
                expectMaskedFrameWentDown(g);
            }
        }
        fakeNext().viewStateFlags = good;
        fakeNext().locateSpaceResult = fakeNext().handLocateResult = XR_SUCCESS;
        g.noProjection = g.skipWait[0] = g.skipWait[1] = false;
        ASSERT_EQ(0, g.frames(3));
        allGoodUnmasked += fakeNext().endInfoPtr == &g.endInfo ? 1 : 0;
        f += 3;
    }
    EXPECT_GT(faults, 1000);
    EXPECT_GT(unmasked, 1000);
    EXPECT_EQ(0, allGoodUnmasked);
    EXPECT_EQ(srxr::FrameHookLayer::MaskState::On, layer->maskStatus().state);
}

// games.json (M13; UT-17 in the layer): in a program that isn't listed, or is switched off, the
// runtime gets exactly the program's own request, nothing is hooked and no log is touched.
TEST_F(FrameHookHands, UT17_TheLayerStepsAsideInOtherPrograms)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    for (const bool throws : {false, true}) {
        srxr::FrameHookSettings settings = handSettings();
        settings.askGame = [throws]() -> srxr::openxr::GameAnswer {
            if (throws) throw std::runtime_error("UT-17");
            return {false, "", {}, "UT-17 not listed"};
        };
        settings.logFile = std::filesystem::temp_directory_path() / "srxr-ut17-no-such-folder" / "never.log";
        MaskGame g;
        auto layer = makeActiveLayer(settings);
        startInstance(g);
        ASSERT_FALSE(HasFatalFailure());
        EXPECT_EQ(2u, fakeNext().createExtensions.size()) << "the program's own two";
        EXPECT_EQ(srxr::LayerMode::Off, layer->maskStatus().mode);
        EXPECT_FALSE(std::filesystem::exists(settings.logFile));
        layer.reset();
    }
}

TEST_F(FrameHookHands, UT17_AListedGameGetsItsMasks)
{
    fakeNext().handTracking = true;
    m_rig->write(rigJson(0.5, true, true), ++m_stamp);
    srxr::FrameHookSettings settings = handSettings();
    settings.askGame = [] { return srxr::openxr::GameAnswer{true, "UT-17 game", {"d3d11"}, ""}; };
    MaskGame g;
    auto layer = rigGame(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(1u, askedFor());
}
