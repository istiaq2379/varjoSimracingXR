// UT-38 HeadsetPanel: "Open, update and close the menu, then stop the launcher, keep the
// texture busy, and have the runtime refuse the frame" -> "Quad added only while open; the
// game's frame always goes down; masks unaffected" (SR-19, SR-11, SR-07, IF-12).
//
// Written from HeadsetPanel.h and part B of docs/plan/m5-locked-to-the-rig-and-menu.md. The
// launcher is a real PanelShareWriter on a block in the test's memory; Windows, D3D11 and
// the runtime are fakes. The real picture is in PanelPictureWarpTest.cpp.

#include <gtest/gtest.h>

#include "HeadsetPanel.h"
#include "HeadsetPanelTestSupport.hpp"

#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace
{
using namespace srxr::panel;
using namespace panel_test;
using srxr::detection::fromAxisAngle;
using srxr::detection::rotate;
using srxr::detection::Vec3;

constexpr PanelProcess kLauncher{100, 1000};
constexpr PanelProcess kSecondLauncher{200, 2000};
constexpr PanelProcess kGame{300, 3000};
constexpr int64_t kFrameNs = 11111111;
constexpr int64_t kSecond = 1000000000;
constexpr float kPi = 3.14159265f;

template <typename Handle>
Handle handle(uintptr_t value)
{
    return (Handle)value;  // a pointer on 64-bit, an integer on 32-bit
}
const XrSpace kSpace = handle<XrSpace>(0x51);
const XrSpace kOtherSpace = handle<XrSpace>(0x52);
const XrSwapchain kSwapchain = handle<XrSwapchain>(0x53);
const XrSession kSession = handle<XrSession>(0x54);

const XrCompositionLayerBaseHeader* asLayer(const void* layer) { return static_cast<const XrCompositionLayerBaseHeader*>(layer); }

Pose head(Vec3 position, float yawRad, float pitchRad = 0.0f, float rollRad = 0.0f)
{
    return Pose{fromAxisAngle({0, 1, 0}, yawRad) * fromAxisAngle({1, 0, 0}, pitchRad) * fromAxisAngle({0, 0, 1}, rollRad), position};
}
constexpr float kHeadYaw = 0.7f, kMovedYaw = -1.1f;
const Pose kHead = head({0.5f, 1.2f, -0.3f}, kHeadYaw, -0.4f, 0.2f);
const Pose kMovedHead = head({-0.4f, 1.0f, 0.6f}, kMovedYaw, 0.3f, 0.0f);

void expectNear(Vec3 want, Vec3 got, const char* what)
{
    EXPECT_NEAR(want.x, got.x, 1e-4f) << what;
    EXPECT_NEAR(want.y, got.y, 1e-4f) << what;
    EXPECT_NEAR(want.z, got.z, 1e-4f) << what;
}

// Worked out here from the head's yaw alone: distanceM ahead along the ground, belowEyeM
// lower, upright, and its front (+Z) facing back at the driver.
void expectPlaced(Vec3 headAt, float yawRad, const PanelContent& c, const Pose& got)
{
    const Vec3 ahead{-std::sin(yawRad), 0.0f, -std::cos(yawRad)};
    expectNear({headAt.x + ahead.x * c.distanceM, headAt.y - c.belowEyeM, headAt.z + ahead.z * c.distanceM}, got.position, "position");
    expectNear({0, 1, 0}, rotate(got.orientation, {0, 1, 0}), "up");
    expectNear({-ahead.x, 0, -ahead.z}, rotate(got.orientation, {0, 0, 1}), "front");
    EXPECT_NEAR(1.0f, srxr::detection::norm(got.orientation), 1e-4f);
}

Pose poseOf(const XrCompositionLayerQuad& quad)
{
    const XrPosef& p = quad.pose;
    return Pose{{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w}, {p.position.x, p.position.y, p.position.z}};
}

// The game's frame: a projection layer first, then quads, and structures the layer doesn't
// know in the next chains.
struct GameFrame {
    explicit GameFrame(uint32_t layerCount = 2, XrSpace space = kSpace) : quads(layerCount, XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD})
    {
        projection.space = space;
        projection.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        projection.next = &unknown;
        for (uint32_t i = 0; i < layerCount; ++i) layers.push_back(i == 0 ? asLayer(&projection) : asLayer(&quads[i]));
        info.next = &unknown;
        info.displayTime = 123456789;
        info.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
        info.layerCount = layerCount;
        info.layers = layers.empty() ? nullptr : layers.data();
    }
    GameFrame(const GameFrame&) = delete;
    GameFrame& operator=(const GameFrame&) = delete;

    XrBaseInStructure unknown{static_cast<XrStructureType>(1000999001), nullptr};
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    std::vector<XrCompositionLayerQuad> quads;
    std::vector<const XrCompositionLayerBaseHeader*> layers;
    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
};

// The next layer's xrEndFrame.
struct Runtime {
    XrResult withPanel = XR_SUCCESS;  // frames with more layers than the game's
    XrResult withoutPanel = XR_SUCCESS;
    uint32_t gameLayers = 2;
    XrSession session = XR_NULL_HANDLE;
    std::vector<const XrFrameEndInfo*> frames;
    std::vector<uint32_t> layerCounts;
} g_runtime;

XrResult XRAPI_CALL runtimeEndFrame(XrSession session, const XrFrameEndInfo* frame)
{
    g_runtime.session = session;
    g_runtime.frames.push_back(frame);
    g_runtime.layerCounts.push_back(frame->layerCount);
    return frame->layerCount > g_runtime.gameLayers ? g_runtime.withPanel : g_runtime.withoutPanel;
}

class HeadsetPanelFrames : public ::testing::Test
{
protected:
    void SetUp() override
    {
        g_runtime = Runtime{};
        script.swapchain = kSwapchain;
        content = goodContent();
        make(0);
        PanelError error;
        ASSERT_TRUE(writer.start(error)) << error.text;
    }

    void make(int64_t lookupIntervalNs)
    {
        panel.reset();
        PanelOptions options;
        options.lookupIntervalNs = lookupIntervalNs;
        auto os = std::make_unique<FakeShareOs>(world, kGame);
        gameOs = os.get();
        panel = std::make_unique<HeadsetPanel>(options, std::move(os), std::make_unique<FakePicture>(script),
            [this](const char* line) {
                ++lineCount;
                if (storeLines) log.emplace_back(line);
            });
    }

    bool startSession(uint32_t maxLayerCount = 16)
    {
        PanelSessionDesc desc;
        desc.picture.session = kSession;
        desc.maxLayerCount = maxLayerCount;
        return panel->startSession(desc);
    }

    void publish()
    {
        PanelError error;
        ASSERT_TRUE(writer.publish(content, error)) << error.text;
    }
    void newPicture()
    {
        ++content.pictureNumber;
        publish();
    }
    void openMenu()
    {
        content.open = true;
        newPicture();
    }
    void closeMenu()
    {
        content.open = false;
        publish();
    }

    // One xrEndFrame as FrameHook runs it. Returns the frame to submit.
    const XrFrameEndInfo* frame(const GameFrame& from, const std::optional<Pose>& headPose)
    {
        now += kFrameNs;
        askedForHead = panel->beginFrame(now, panelSpaceOf(from.info));
        return panel->addToFrame(from.info, askedForHead ? headPose : std::nullopt);
    }
    // Whether the frame went down with the panel; quad is then the panel.
    bool shows(const GameFrame& from, const std::optional<Pose>& headPose = kHead)
    {
        const XrFrameEndInfo* submit = frame(from, headPose);
        const bool shown = submit != &from.info;
        EXPECT_EQ(shown, panel->stats().shown);
        if (shown) {
            EXPECT_EQ(from.info.layerCount + 1, submit->layerCount);
            quad = *reinterpret_cast<const XrCompositionLayerQuad*>(submit->layers[submit->layerCount - 1]);
            EXPECT_EQ(XR_TYPE_COMPOSITION_LAYER_QUAD, quad.type);
        }
        return shown;
    }
    bool shows() { return shows(game); }

    int linesWith(const char* text) const
    {
        int count = 0;
        for (const std::string& line : log) count += line.find(text) != std::string::npos ? 1 : 0;
        return count;
    }

    ShareWorld world;
    FakeShareOs launcherOs{world, kLauncher};
    PanelShareWriter writer{launcherOs};
    PanelContent content;
    PictureScript script;
    std::vector<std::string> log;
    int lineCount = 0;
    bool storeLines = true;  // false: only count, so that the sink itself doesn't allocate
    std::unique_ptr<HeadsetPanel> panel;  // after what its fakes and its log use
    FakeShareOs* gameOs = nullptr;
    GameFrame game;
    XrCompositionLayerQuad quad{};
    int64_t now = 0;
    bool askedForHead = false;
};
}  // namespace

// ---- Open, update, close ---------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_QuadIsAddedOnlyWhileTheMenuIsOpen)
{
    ASSERT_TRUE(startSession());
    EXPECT_FALSE(shows()) << "nothing published";
    publish();
    EXPECT_FALSE(shows()) << "closed";
    openMenu();
    EXPECT_TRUE(shows());
    newPicture();
    EXPECT_TRUE(shows());
    closeMenu();
    EXPECT_FALSE(shows());
    EXPECT_FALSE(shows());
    openMenu();
    EXPECT_TRUE(shows());
    EXPECT_EQ(3u, panel->stats().framesShown);
    EXPECT_EQ(0, script.copiesWithoutPrepare);
}

TEST_F(HeadsetPanelFrames, UT38_QuadHasTheLaunchersPictureAndSize)
{
    ASSERT_TRUE(startSession());
    content.widthPixels = 1000;
    content.heightPixels = 500;
    content.widthM = 0.9f;
    openMenu();
    ASSERT_TRUE(shows());
    EXPECT_EQ(nullptr, quad.next);
    EXPECT_EQ(kSpace, quad.space);
    EXPECT_EQ(XR_EYE_VISIBILITY_BOTH, quad.eyeVisibility);
    EXPECT_EQ(0u, quad.layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) << "the texture's alpha is not used";
    EXPECT_EQ(kSwapchain, quad.subImage.swapchain);
    EXPECT_EQ(0u, quad.subImage.imageArrayIndex);
    EXPECT_EQ(0, quad.subImage.imageRect.offset.x);
    EXPECT_EQ(0, quad.subImage.imageRect.offset.y);
    EXPECT_EQ(1000, quad.subImage.imageRect.extent.width);
    EXPECT_EQ(500, quad.subImage.imageRect.extent.height);
    EXPECT_FLOAT_EQ(0.9f, quad.size.width);
    EXPECT_FLOAT_EQ(0.45f, quad.size.height);
}

TEST_F(HeadsetPanelFrames, UT38_PictureComesFromTheAnnouncedTexture)
{
    ASSERT_TRUE(startSession());
    EXPECT_EQ(kSession, script.session.session);
    content.textureId = 9;
    content.format = kFormatBgra8;
    openMenu();
    ASSERT_TRUE(shows());
    EXPECT_EQ(kLauncher.pid, script.source.launcherPid);
    EXPECT_EQ(9u, script.source.textureId);
    EXPECT_EQ(content.widthPixels, script.source.widthPixels);
    EXPECT_EQ(content.heightPixels, script.source.heightPixels);
    EXPECT_EQ(kFormatBgra8, script.source.format);
    EXPECT_EQ(content.adapterLuid, script.source.adapterLuid);
}

TEST_F(HeadsetPanelFrames, UT38_GamesFrameAndLayersAreUnchanged)
{
    ASSERT_TRUE(startSession());
    openMenu();
    GameFrame three(3);
    const XrFrameEndInfo before = three.info;
    const std::vector<const XrCompositionLayerBaseHeader*> layers = three.layers;
    const XrCompositionLayerProjection projection = three.projection;
    const XrFrameEndInfo* submit = frame(three, kHead);
    ASSERT_NE(&three.info, submit);
    EXPECT_EQ(before.type, submit->type);
    EXPECT_EQ(before.next, submit->next) << "the frame's next chain goes on";
    EXPECT_EQ(before.displayTime, submit->displayTime);
    EXPECT_EQ(before.environmentBlendMode, submit->environmentBlendMode);
    ASSERT_EQ(4u, submit->layerCount);
    for (size_t i = 0; i < 3; ++i) EXPECT_EQ(layers[i], submit->layers[i]) << "layer " << i << " is the game's own, in its place";
    EXPECT_EQ(XR_TYPE_COMPOSITION_LAYER_QUAD, submit->layers[3]->type);
    EXPECT_EQ(before.next, three.info.next);
    EXPECT_EQ(before.displayTime, three.info.displayTime);
    EXPECT_EQ(before.environmentBlendMode, three.info.environmentBlendMode);
    EXPECT_EQ(before.layerCount, three.info.layerCount);
    EXPECT_EQ(before.layers, three.info.layers);
    EXPECT_EQ(layers, three.layers);
    EXPECT_EQ(projection.next, three.projection.next);
    EXPECT_EQ(projection.layerFlags, three.projection.layerFlags);
    EXPECT_EQ(projection.space, three.projection.space);
}

// ---- When a picture is copied ------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_PictureIsCopiedOnlyWhenItsNumberChanges)
{
    ASSERT_TRUE(startSession());
    openMenu();
    for (int i = 0; i < 20; ++i) ASSERT_TRUE(shows());
    EXPECT_EQ(1, script.copies);
    newPicture();
    for (int i = 0; i < 20; ++i) ASSERT_TRUE(shows());
    EXPECT_EQ(2, script.copies);
    content.pictureNumber = 1;  // another number, though a lower one
    publish();
    for (int i = 0; i < 20; ++i) ASSERT_TRUE(shows());
    EXPECT_EQ(3, script.copies);
    EXPECT_EQ(3u, panel->stats().picturesCopied);
}

TEST_F(HeadsetPanelFrames, UT38_PictureIsCopiedWhileTheMenuIsClosedToo)
{
    ASSERT_TRUE(startSession());
    publish();
    EXPECT_FALSE(shows());
    EXPECT_FALSE(shows());
    EXPECT_EQ(1, script.copies);
    content.open = true;  // the same picture
    publish();
    EXPECT_TRUE(shows()) << "ready when it opens";
    EXPECT_EQ(1, script.copies);
}

TEST_F(HeadsetPanelFrames, UT38_BusyTextureKeepsTheLastPicture)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    script.copyGives = PictureStep::NotYet;
    newPicture();
    const uint64_t waiting = panel->stats().waitingFrames;
    for (int i = 1; i <= 5; ++i) {
        EXPECT_TRUE(shows()) << "the last picture stays";
        EXPECT_EQ(1 + i, script.copies) << "one try per frame";
    }
    EXPECT_EQ(waiting + 5, panel->stats().waitingFrames);
    EXPECT_EQ(1u, panel->stats().picturesCopied);
    script.copyGives = PictureStep::Done;
    EXPECT_TRUE(shows());
    EXPECT_EQ(2u, panel->stats().picturesCopied);
    EXPECT_TRUE(shows());
    EXPECT_EQ(7, script.copies);
}

TEST_F(HeadsetPanelFrames, UT38_OldPictureIsNotShownWhenTheMenuOpens)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    closeMenu();
    ASSERT_FALSE(shows());
    script.copyGives = PictureStep::NotYet;
    openMenu();
    EXPECT_FALSE(shows()) << "the swapchain still has the last opening's picture";
    EXPECT_FALSE(shows());
    script.copyGives = PictureStep::Done;
    EXPECT_TRUE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_OldPictureIsNotShownWhenTheMenuReopensBetweenTwoFrames)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    script.copyGives = PictureStep::NotYet;
    closeMenu();
    openMenu();
    EXPECT_FALSE(shows());
    script.copyGives = PictureStep::Done;
    EXPECT_TRUE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_PreparingOverSeveralFramesShowsNothingUntilItIsDone)
{
    ASSERT_TRUE(startSession());
    script.prepareGives = PictureStep::NotYet;
    openMenu();
    for (int i = 0; i < 3; ++i) EXPECT_FALSE(shows());
    EXPECT_EQ(0, script.copies);
    script.prepareGives = PictureStep::Done;
    EXPECT_TRUE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_NewSizeComesWithANewTexture)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    ++content.textureId;
    content.widthPixels = 512;
    content.heightPixels = 512;
    newPicture();
    EXPECT_TRUE(shows());
    EXPECT_EQ(content.textureId, script.source.textureId);
    EXPECT_EQ(512u, script.source.widthPixels);
    EXPECT_EQ(512, quad.subImage.imageRect.extent.width);
    EXPECT_EQ(512, quad.subImage.imageRect.extent.height);
    EXPECT_FLOAT_EQ(quad.size.width, quad.size.height);
    EXPECT_EQ(2, script.copies);
}

TEST_F(HeadsetPanelFrames, UT38_NewTextureWithTheSamePictureNumberIsCopied)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    ++content.textureId;
    publish();
    EXPECT_TRUE(shows());
    EXPECT_EQ(2, script.copies);
}

TEST_F(HeadsetPanelFrames, UT38_NewSizeIsNotShownBeforeItsPictureIsThere)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    script.prepareGives = PictureStep::NotYet;
    ++content.textureId;
    content.widthPixels = 2048;
    newPicture();
    for (int i = 0; i < 3; ++i) {
        if (shows()) {
            EXPECT_EQ(1024, quad.subImage.imageRect.extent.width) << "the new size on a swapchain of the old one";
        }
    }
    script.prepareGives = PictureStep::Done;
    EXPECT_TRUE(shows());
    EXPECT_EQ(2048, quad.subImage.imageRect.extent.width);
}

// ---- Where the panel sits -------------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_PlacedLevelInFrontOfTheHeadAndBelowTheEyes)
{
    ASSERT_TRUE(startSession());
    struct Case {
        Vec3 at;
        float yaw, pitch, roll, distance, below;
    };
    for (const Case& c : {Case{{0, 0, 0}, 0, 0, 0, 1.0f, 0.2f}, Case{{1, 1.2f, 2}, kPi / 2, 0, 0, 0.7f, 0.3f},
             Case{{1, 1.2f, 2}, -2.5f, -0.6f, 0, 2.0f, -0.1f}, Case{{-3, 0.9f, 0.1f}, 0.4f, 0.5f, 0.5f, 1.3f, 0.0f}}) {
        SCOPED_TRACE(testing::Message() << "yaw " << c.yaw << " pitch " << c.pitch << " roll " << c.roll);
        content.distanceM = c.distance;
        content.belowEyeM = c.below;
        openMenu();
        ASSERT_TRUE(shows(game, head(c.at, c.yaw, c.pitch, c.roll)));
        expectPlaced(c.at, c.yaw, content, poseOf(quad));
        closeMenu();
        ASSERT_FALSE(shows());
    }
}

TEST_F(HeadsetPanelFrames, UT38_PlacePanelRefusesABrokenHeadPose)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_TRUE(placePanel(kHead, 1.0f, 0.2f).has_value());
    EXPECT_FALSE(placePanel(Pose{{0, 0, 0, 0}, {0, 0, 0}}, 1.0f, 0.2f).has_value());
    EXPECT_FALSE(placePanel(Pose{{nan, 0, 0, 1}, {0, 0, 0}}, 1.0f, 0.2f).has_value());
    EXPECT_FALSE(placePanel(Pose{{0, 0, 0, 1}, {0, nan, 0}}, 1.0f, 0.2f).has_value());
    EXPECT_FALSE(placePanel(Pose{{0, 0, 0, 1}, {0, std::numeric_limits<float>::infinity(), 0}}, 1.0f, 0.2f).has_value());
}

TEST_F(HeadsetPanelFrames, UT38_StaysWhereItOpenedUntilItCloses)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    EXPECT_TRUE(askedForHead);
    for (int i = 0; i < 10; ++i) {
        if (i == 5) newPicture();
        now += kFrameNs;
        EXPECT_FALSE(panel->beginFrame(now, kSpace));
        const XrFrameEndInfo* submit = panel->addToFrame(game.info, kMovedHead);  // wasn't asked for, so not used
        ASSERT_NE(&game.info, submit);
        quad = *reinterpret_cast<const XrCompositionLayerQuad*>(submit->layers[2]);
        expectPlaced(kHead.position, kHeadYaw, content, poseOf(quad));
    }
    closeMenu();
    ASSERT_FALSE(shows());
    openMenu();
    ASSERT_TRUE(shows(game, kMovedHead));
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_ReopenedBetweenTwoFramesIsPlacedAgain)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    closeMenu();
    openMenu();
    ASSERT_TRUE(shows(game, kMovedHead));
    EXPECT_TRUE(askedForHead);
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_WithoutAHeadPoseItWaits)
{
    ASSERT_TRUE(startSession());
    openMenu();
    for (int i = 0; i < 3; ++i) {
        EXPECT_FALSE(shows(game, std::nullopt));
        EXPECT_TRUE(askedForHead);
    }
    EXPECT_FALSE(shows(game, Pose{{0, 0, 0, 0}, {0, 0, 0}})) << "a broken pose";
    EXPECT_TRUE(shows(game, kHead));
    expectPlaced(kHead.position, kHeadYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_HeadPoseIsAskedForOnlyToPlaceThePanel)
{
    ASSERT_TRUE(startSession());
    shows();
    EXPECT_FALSE(askedForHead) << "no launcher";
    publish();
    shows();
    EXPECT_FALSE(askedForHead) << "closed";
    panel->spaceJumped();
    shows();
    EXPECT_FALSE(askedForHead) << "closed, after a jump";
}

TEST_F(HeadsetPanelFrames, UT38_SpaceJumpPlacesTheOpenPanelAgain)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    panel->spaceJumped();
    EXPECT_FALSE(shows(game, std::nullopt)) << "the old place is wrong now";
    ASSERT_TRUE(shows(game, kMovedHead));
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
    ASSERT_TRUE(shows(game, kHead));
    EXPECT_FALSE(askedForHead) << "once per jump";
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_AnotherGameSpacePlacesItAgain)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    GameFrame other(2, kOtherSpace);
    ASSERT_TRUE(shows(other, kMovedHead));
    EXPECT_TRUE(askedForHead);
    EXPECT_EQ(kOtherSpace, quad.space);
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_FrameWithoutAGamePictureGoesDownAsItIs)
{
    ASSERT_TRUE(startSession());
    openMenu();
    GameFrame none(0);
    EXPECT_EQ(XR_NULL_HANDLE, panelSpaceOf(none.info));
    EXPECT_FALSE(shows(none)) << "no space to place it in";
    EXPECT_TRUE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_KeepsItsPlaceOverAFrameWithoutAGamePicture)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    GameFrame none(0);
    shows(none, kMovedHead);  // a loading screen
    ASSERT_TRUE(shows(game, kMovedHead));
    expectPlaced(kHead.position, kHeadYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_PanelSpaceIsTheFirstProjectionLayers)
{
    XrCompositionLayerQuad gameQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    gameQuad.space = kOtherSpace;
    XrCompositionLayerProjection first{XR_TYPE_COMPOSITION_LAYER_PROJECTION}, second{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    first.space = kSpace;
    second.space = kOtherSpace;
    const XrCompositionLayerBaseHeader* layers[] = {asLayer(&gameQuad), nullptr, asLayer(&first), asLayer(&second)};
    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
    info.layerCount = 4;
    info.layers = layers;
    EXPECT_EQ(kSpace, panelSpaceOf(info));
    info.layerCount = 1;
    EXPECT_EQ(XR_NULL_HANDLE, panelSpaceOf(info));
    info.layers = nullptr;  // the game's mistake, for the runtime to report
    EXPECT_EQ(XR_NULL_HANDLE, panelSpaceOf(info));
}

// ---- The runtime's layer limit -----------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_NoRoomForThePanelLeavesTheGamesFrame)
{
    ASSERT_TRUE(startSession(4));
    openMenu();
    GameFrame three(3), four(4);
    EXPECT_TRUE(shows(three)) << "the panel is the fourth";
    for (int i = 0; i < 100; ++i) EXPECT_FALSE(shows(four));
    EXPECT_EQ(1, linesWith("Headset menu left out: "));
    EXPECT_TRUE(shows(three)) << "back when there is room";
    EXPECT_TRUE(panel->stats().on);
}

TEST_F(HeadsetPanelFrames, UT38_NeverMoreLayersThanItHasSpaceFor)
{
    ASSERT_TRUE(startSession(1000));
    openMenu();
    GameFrame fits(HeadsetPanel::kMaxLayers - 1), full(HeadsetPanel::kMaxLayers), over(HeadsetPanel::kMaxLayers + 40);
    EXPECT_TRUE(shows(fits));
    EXPECT_FALSE(shows(full));
    EXPECT_FALSE(shows(over));
}

// ---- The launcher goes away -----------------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_NoLauncherShowsNothingAndLogsNothing)
{
    writer.stop();
    world.exists = false;
    ASSERT_TRUE(startSession());
    log.clear();
    for (int i = 0; i < 200; ++i) EXPECT_FALSE(shows());
    EXPECT_TRUE(log.empty()) << log.front();
    EXPECT_EQ(0, script.prepares);
}

TEST_F(HeadsetPanelFrames, UT38_LauncherIsLookedForAtTheIntervalOnly)
{
    writer.stop();
    world.exists = false;
    make(kSecond);
    ASSERT_TRUE(startSession());
    for (int i = 0; i < 180; ++i) shows();  // two seconds at 90 Hz
    EXPECT_GE(gameOs->lookups, 2);
    EXPECT_LE(gameOs->lookups, 3);
}

TEST_F(HeadsetPanelFrames, UT38_CrashedLauncherTakesThePanelWithIt)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    const int copies = script.copies;
    world.kill(kLauncher);
    for (int i = 0; i < 100; ++i) EXPECT_FALSE(shows());
    EXPECT_EQ(copies, script.copies);
    EXPECT_GE(linesWith("Headset menu hidden: "), 1);
    EXPECT_LE(linesWith("Headset menu hidden: "), 2) << "stopped, then no longer running";
    EXPECT_TRUE(panel->stats().on) << "a new launcher brings it back";
}

TEST_F(HeadsetPanelFrames, UT38_ClosedLauncherTakesThePanelWithIt)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    writer.stop();
    for (int i = 0; i < 10; ++i) EXPECT_FALSE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_NewLauncherBringsThePanelBackInANewPlace)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    world.kill(kLauncher);
    ASSERT_FALSE(shows());

    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    // The same texture and picture numbers as the last launcher's: it starts at 1 as well.
    ASSERT_TRUE(second.publish(content, error)) << error.text;
    ASSERT_TRUE(shows(game, kMovedHead));
    EXPECT_EQ(kSecondLauncher.pid, script.source.launcherPid);
    EXPECT_EQ(2, script.copies) << "not the dead launcher's picture";
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_LauncherReplacedBetweenTwoFramesShowsItsOwnPicture)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    world.kill(kLauncher);
    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(content, error)) << error.text;
    script.copyGives = PictureStep::NotYet;
    EXPECT_FALSE(shows(game, kMovedHead)) << "the dead launcher's picture";
    script.copyGives = PictureStep::Done;
    EXPECT_TRUE(shows(game, kMovedHead));
    EXPECT_EQ(kSecondLauncher.pid, script.source.launcherPid);
}

TEST_F(HeadsetPanelFrames, UT38_LauncherReplacedBetweenTwoFramesPlacesItsOwnOpening)
{
    // No frame saw the menu closed: a game that hangs while it loads, for example.
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    world.kill(kLauncher);
    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(content, error)) << error.text;
    ASSERT_TRUE(shows(game, kMovedHead));
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_WriterRestartedBetweenTwoFramesPlacesItsOwnOpening)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    writer.stop();
    PanelError error;
    ASSERT_TRUE(writer.start(error)) << error.text;
    ++content.textureId;
    openMenu();
    ASSERT_TRUE(shows(game, kMovedHead));
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_RefusedBlockHidesThePanelUntilGoodValues)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    world.block.version = kPanelVersion + 1;
    world.block.sequence += 2;
    for (int i = 0; i < 100; ++i) EXPECT_FALSE(shows());
    EXPECT_EQ(1, linesWith("Headset menu hidden: "));
    world.block.version = kPanelVersion;
    world.block.sequence += 2;
    EXPECT_TRUE(shows());
}

// ---- The picture fails ---------------------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_UnusableTextureHidesThePanelUntilTheNextOne)
{
    ASSERT_TRUE(startSession());
    script.prepareGives = PictureStep::TextureFailed;
    openMenu();
    for (int i = 0; i < 50; ++i) EXPECT_FALSE(shows());
    EXPECT_EQ(1, script.prepares) << "not tried again every frame";
    EXPECT_EQ(1, linesWith("Headset menu hidden until the launcher makes a new picture: the fake texture is gone"));
    newPicture();
    EXPECT_FALSE(shows()) << "the same texture";
    script.prepareGives = PictureStep::Done;
    ++content.textureId;
    newPicture();
    EXPECT_TRUE(shows());
    EXPECT_TRUE(panel->stats().on);
}

TEST_F(HeadsetPanelFrames, UT38_TextureAbandonedWhileDrawingHidesThePanel)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    script.copyGives = PictureStep::TextureFailed;
    newPicture();
    EXPECT_FALSE(shows());
    script.copyGives = PictureStep::Done;
    EXPECT_FALSE(shows());
    ++content.textureId;
    newPicture();
    EXPECT_TRUE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_FailedTextureIsNotHeldAgainstTheNextLauncher)
{
    ASSERT_TRUE(startSession());
    script.prepareGives = PictureStep::TextureFailed;
    openMenu();
    ASSERT_FALSE(shows());
    world.kill(kLauncher);
    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(content, error)) << error.text;  // the same textureId
    script.prepareGives = PictureStep::Done;
    shows();
    EXPECT_TRUE(shows());
}

TEST_F(HeadsetPanelFrames, UT38_SessionFailureTurnsThePanelOffForTheSessionOnly)
{
    for (const bool inCopy : {false, true}) {
        SCOPED_TRACE(inCopy ? "copy" : "prepare");
        log.clear();
        ASSERT_TRUE(startSession());
        openMenu();
        (inCopy ? script.copyGives : script.prepareGives) = PictureStep::SessionFailed;
        EXPECT_FALSE(shows());
        EXPECT_FALSE(panel->stats().on);
        EXPECT_EQ(1, linesWith("Headset menu off for this session: "));
        script.copyGives = script.prepareGives = PictureStep::Done;
        const int calls = script.prepares + script.copies;
        ++content.textureId;
        newPicture();
        for (int i = 0; i < 20; ++i) {
            EXPECT_FALSE(shows());
            EXPECT_FALSE(askedForHead);
        }
        EXPECT_EQ(calls, script.prepares + script.copies);
        panel->endSession(true);
        ASSERT_TRUE(startSession());
        EXPECT_TRUE(shows()) << "back with the next session";
        panel->endSession(true);
    }
}

TEST_F(HeadsetPanelFrames, UT38_SessionLogsALimitedNumberOfLines)
{
    ASSERT_TRUE(startSession());
    openMenu();
    log.clear();
    // Two causes taking turns every frame, for five minutes.
    GameFrame full(16);
    for (int i = 0; i < 27000; ++i) {
        const bool good = i % 2 != 0;
        world.block.widthPixels = good ? content.widthPixels : 0;
        world.block.sequence += 2;
        EXPECT_FALSE(shows(good ? full : game));
    }
    EXPECT_GE(log.size(), 2u);
    EXPECT_LE(log.size(), 200u);
}

// ---- Sending the frame ------------------------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_AcceptedFrameIsSentOnce)
{
    ASSERT_TRUE(startSession());
    openMenu();
    const XrFrameEndInfo* submit = frame(game, kHead);
    ASSERT_NE(&game.info, submit);
    for (const XrResult result : {XR_SUCCESS, XR_SESSION_LOSS_PENDING}) {
        g_runtime.frames.clear();
        g_runtime.withPanel = result;
        EXPECT_EQ(result, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
        ASSERT_EQ(1u, g_runtime.frames.size());
        EXPECT_EQ(submit, g_runtime.frames[0]);
        EXPECT_EQ(kSession, g_runtime.session);
        EXPECT_TRUE(panel->stats().on);
    }
}

TEST_F(HeadsetPanelFrames, UT38_RefusedPanelIsSentAgainWithoutAndStaysOff)
{
    for (const XrResult refusal : {XR_ERROR_LAYER_INVALID, XR_ERROR_VALIDATION_FAILURE, XR_ERROR_LAYER_LIMIT_EXCEEDED, XR_ERROR_RUNTIME_FAILURE,
             XR_ERROR_HANDLE_INVALID, XR_ERROR_SWAPCHAIN_RECT_INVALID, XR_ERROR_POSE_INVALID}) {
        SCOPED_TRACE(static_cast<int>(refusal));
        g_runtime = Runtime{};
        g_runtime.withPanel = refusal;
        log.clear();
        ASSERT_TRUE(startSession());
        openMenu();
        const XrFrameEndInfo* submit = frame(game, kHead);
        ASSERT_NE(&game.info, submit);
        EXPECT_EQ(XR_SUCCESS, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
        ASSERT_EQ((std::vector<uint32_t>{3, 2}), g_runtime.layerCounts);
        EXPECT_EQ(&game.info, g_runtime.frames[1]) << "the game's own frame";
        EXPECT_FALSE(panel->stats().on);
        EXPECT_EQ(1, linesWith("Headset menu off for this session: "));

        for (int i = 0; i < 20; ++i) {
            submit = frame(game, kHead);
            EXPECT_EQ(&game.info, submit);
            EXPECT_EQ(XR_SUCCESS, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
        }
        EXPECT_EQ(22u, g_runtime.frames.size()) << "one per frame from then on";
        panel->endSession(true);
    }
}

TEST_F(HeadsetPanelFrames, UT38_ErrorThatIsNotThePanelsComesBackAsItIs)
{
    ASSERT_TRUE(startSession());
    openMenu();
    const XrFrameEndInfo* submit = frame(game, kHead);
    ASSERT_NE(&game.info, submit);
    for (const XrResult error : {XR_ERROR_SESSION_LOST, XR_ERROR_INSTANCE_LOST, XR_ERROR_SESSION_NOT_RUNNING, XR_ERROR_CALL_ORDER_INVALID,
             XR_ERROR_TIME_INVALID}) {
        SCOPED_TRACE(static_cast<int>(error));
        g_runtime = Runtime{};
        g_runtime.withPanel = error;
        EXPECT_EQ(error, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
        EXPECT_EQ(1u, g_runtime.frames.size()) << "no second try";
        EXPECT_TRUE(panel->stats().on);
    }
}

TEST_F(HeadsetPanelFrames, UT38_FrameRefusedWithoutThePanelTooIsNotThePanelsFault)
{
    ASSERT_TRUE(startSession());
    openMenu();
    const XrFrameEndInfo* submit = frame(game, kHead);
    ASSERT_NE(&game.info, submit);
    g_runtime.withPanel = XR_ERROR_LAYER_INVALID;
    g_runtime.withoutPanel = XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED;
    EXPECT_EQ(XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel))
        << "the last frame's result, which the masks act on";
    EXPECT_EQ(2u, g_runtime.frames.size());
    EXPECT_TRUE(panel->stats().on);
}

TEST_F(HeadsetPanelFrames, UT38_ARefusalThatEndedTheFrameGivesTheFirstErrorAndNoPanelAnyMore)
{
    ASSERT_TRUE(startSession());
    openMenu();
    const XrFrameEndInfo* submit = frame(game, kHead);
    ASSERT_NE(&game.info, submit);
    g_runtime.withPanel = XR_ERROR_LAYER_INVALID;
    g_runtime.withoutPanel = XR_ERROR_CALL_ORDER_INVALID;
    EXPECT_EQ(XR_ERROR_LAYER_INVALID, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
    EXPECT_EQ((std::vector<uint32_t>{3, 2}), g_runtime.layerCounts);
    EXPECT_FALSE(panel->stats().on);
    EXPECT_EQ(1, linesWith("Headset menu off for this session: "));
    g_runtime.withoutPanel = XR_SUCCESS;
    for (int i = 0; i < 5; ++i) {
        submit = frame(game, kHead);
        EXPECT_EQ(&game.info, submit);
        EXPECT_EQ(XR_SUCCESS, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
    }
    EXPECT_EQ(7u, g_runtime.frames.size()) << "one per frame from then on";
}

TEST_F(HeadsetPanelFrames, UT38_RefusedFrameWithoutAPanelIsSentOnce)
{
    ASSERT_TRUE(startSession());
    const XrFrameEndInfo* submit = frame(game, kHead);
    ASSERT_EQ(&game.info, submit);
    g_runtime.withoutPanel = XR_ERROR_LAYER_INVALID;
    EXPECT_EQ(XR_ERROR_LAYER_INVALID, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
    EXPECT_EQ(1u, g_runtime.frames.size());
    EXPECT_TRUE(panel->stats().on);
}

// ---- Sessions ------------------------------------------------------------------------------------------

TEST_F(HeadsetPanelFrames, UT38_SessionThatCantHaveAPanelSaysWhy)
{
    script.startSucceeds = false;
    EXPECT_FALSE(startSession());
    EXPECT_EQ(1, linesWith("the fake picture can't start"));
    EXPECT_FALSE(panel->stats().on);
    openMenu();
    EXPECT_FALSE(shows());
    EXPECT_EQ(0, script.prepares);
}

TEST_F(HeadsetPanelFrames, UT38_MissingPartsMeanNoPanelAndNoCrash)
{
    openMenu();
    for (const bool noOs : {true, false}) {
        SCOPED_TRACE(noOs ? "no shared memory" : "no picture");
        log.clear();
        std::unique_ptr<PanelShareOs> os;
        std::unique_ptr<PanelPicture> picture;
        if (noOs) {
            picture = std::make_unique<FakePicture>(script);
        } else {
            os = std::make_unique<FakeShareOs>(world, kGame);
        }
        HeadsetPanel lame(PanelOptions{}, std::move(os), std::move(picture), [this](const char* line) { log.emplace_back(line); });
        PanelSessionDesc desc;
        desc.maxLayerCount = 16;
        EXPECT_FALSE(lame.startSession(desc));
        EXPECT_FALSE(log.empty());
        EXPECT_FALSE(lame.beginFrame(1, kSpace));
        EXPECT_EQ(&game.info, lame.addToFrame(game.info, kHead));
        lame.spaceJumped();
        lame.endSession(true);
    }
}

TEST_F(HeadsetPanelFrames, UT38_NothingIsShownOutsideASession)
{
    openMenu();
    EXPECT_FALSE(shows()) << "before the first session";
    ASSERT_TRUE(startSession());
    ASSERT_TRUE(shows());
    panel->endSession(true);
    EXPECT_FALSE(shows());
    EXPECT_FALSE(panel->stats().on);
}

TEST_F(HeadsetPanelFrames, UT38_EndSessionTellsThePictureWhetherTheSessionIsStillThere)
{
    // startSession may clear up what was left before, as endSession(false).
    ASSERT_TRUE(startSession());
    EXPECT_EQ(0, script.endsWithSession);
    int withoutSession = script.endsWithoutSession;
    panel->endSession(true);
    EXPECT_EQ(1, script.endsWithSession);
    EXPECT_EQ(withoutSession, script.endsWithoutSession);
    ASSERT_TRUE(startSession());
    withoutSession = script.endsWithoutSession;
    panel->endSession(false);
    EXPECT_EQ(1, script.endsWithSession);
    EXPECT_GT(script.endsWithoutSession, withoutSession);
    ASSERT_TRUE(startSession());
    withoutSession = script.endsWithoutSession;
    panel.reset();
    EXPECT_EQ(1, script.endsWithSession) << "the destructor must not touch the session";
    EXPECT_GT(script.endsWithoutSession, withoutSession);
}

TEST_F(HeadsetPanelFrames, UT38_NextSessionStartsFresh)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    panel->endSession(false);
    ASSERT_TRUE(startSession());
    EXPECT_EQ(0u, panel->stats().framesShown);
    ASSERT_TRUE(shows(game, kMovedHead)) << "the menu is still open";
    EXPECT_EQ(2, script.copies) << "the new swapchain needs the picture again";
    expectPlaced(kMovedHead.position, kMovedYaw, content, poseOf(quad));
}

TEST_F(HeadsetPanelFrames, UT38_FramesDontAllocate)
{
    ASSERT_TRUE(startSession());
    publish();
    ASSERT_FALSE(shows());
    PanelError error;
    uint32_t shown = 0;
    storeLines = false;
    lineCount = 0;
    startCountingAllocations();
    for (uint32_t i = 0; i < 400; ++i) {
        content.open = i % 40 >= 10;  // opens, updates and closes
        if (i % 5 == 0) ++content.pictureNumber;
        writer.publish(content, error);
        script.copyGives = i % 7 == 0 ? PictureStep::NotYet : PictureStep::Done;
        if (i % 90 == 0) panel->spaceJumped();
        now += kFrameNs;
        const bool ask = panel->beginFrame(now, panelSpaceOf(game.info));
        if (panel->addToFrame(game.info, ask ? std::optional<Pose>(kHead) : std::nullopt) != &game.info) ++shown;
    }
    const uint64_t allocations = stopCountingAllocations();
    EXPECT_GT(shown, 200u);
    EXPECT_EQ(0u, allocations);
    EXPECT_EQ(19, lineCount) << "ten openings, the last still open: each line was logged while counting";
}

// ---- One line when the menu is shown, one when it closes (IT-18) -------------------------------------

namespace
{
std::string shownLine(int n) { return "Headset menu shown (opening " + std::to_string(n) + " of this session)"; }
std::string closedLine(int n) { return "Headset menu closed (opening " + std::to_string(n) + " of this session)"; }
}  // namespace

TEST_F(HeadsetPanelFrames, UT38_EachOpeningLogsOneShownAndOneClosedLine)
{
    ASSERT_TRUE(startSession());
    std::vector<std::string> want;
    for (int n = 1; n <= 3; ++n) {
        openMenu();
        for (int i = 0; i < 5; ++i) {
            ASSERT_TRUE(shows());
            newPicture();
        }
        want.push_back(shownLine(n));
        EXPECT_EQ(want, log);
        closeMenu();
        for (int i = 0; i < 5; ++i) ASSERT_FALSE(shows());
        want.push_back(closedLine(n));
        EXPECT_EQ(want, log);
    }
}

TEST_F(HeadsetPanelFrames, UT38_ShownIsLoggedWithTheFirstFrameThatHasThePanel)
{
    ASSERT_TRUE(startSession());
    openMenu();
    for (int i = 0; i < 3; ++i) EXPECT_FALSE(shows(game, std::nullopt));
    EXPECT_EQ(0, linesWith("Headset menu shown"));
    ASSERT_TRUE(shows());
    EXPECT_EQ(1, linesWith("Headset menu shown"));
    closeMenu();
    EXPECT_FALSE(shows());

    // Opened and closed again before a frame could show it: not an opening anyone saw.
    openMenu();
    EXPECT_FALSE(shows(game, std::nullopt));
    closeMenu();
    EXPECT_FALSE(shows());
    openMenu();
    ASSERT_TRUE(shows());
    EXPECT_EQ((std::vector<std::string>{shownLine(1), closedLine(1), shownLine(2)}), log);
}

TEST_F(HeadsetPanelFrames, UT38_AFrameWithoutRoomIsNotAClosedMenu)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    GameFrame full(16);
    EXPECT_FALSE(shows(full));
    ASSERT_TRUE(shows());
    EXPECT_EQ(1, linesWith("Headset menu shown"));
    EXPECT_EQ(0, linesWith("Headset menu closed"));
    closeMenu();
    EXPECT_FALSE(shows());
    EXPECT_EQ(1, linesWith(closedLine(1).c_str()));
}

TEST_F(HeadsetPanelFrames, UT38_ClosedIsLoggedWhateverClosedTheMenu)
{
    struct Case {
        const char* name;
        std::function<void()> end;
    };
    const Case cases[] = {
        {"the launcher crashed", [this] { world.kill(kLauncher); EXPECT_FALSE(shows()); }},
        {"the launcher stopped", [this] { writer.stop(); EXPECT_FALSE(shows()); }},
        {"the runtime refused the panel",
            [this] {
                g_runtime.withPanel = XR_ERROR_LAYER_INVALID;
                const XrFrameEndInfo* submit = frame(game, kHead);
                ASSERT_NE(&game.info, submit);
                EXPECT_EQ(XR_SUCCESS, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
            }},
        {"the session ended", [this] { panel->endSession(true); }},
        {"the instance is gone", [this] { panel->endSession(false); }},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        g_runtime = Runtime{};
        panel->endSession(true);
        world.running = {kLauncher, kGame};
        PanelError error;
        ASSERT_TRUE(writer.start(error)) << error.text;
        ASSERT_TRUE(startSession());
        openMenu();
        ASSERT_TRUE(shows());
        log.clear();
        c.end();
        for (int i = 0; i < 5; ++i) EXPECT_FALSE(shows());
        panel->endSession(true);
        EXPECT_EQ(1, linesWith(closedLine(1).c_str())) << "once, and the number starts again with each session";
        EXPECT_EQ(1, linesWith("Headset menu closed"));
    }
}

TEST_F(HeadsetPanelFrames, UT38_ASessionLogsItsFirst100Openings)
{
    for (int session = 0; session < 2; ++session) {
        SCOPED_TRACE(session);
        log.clear();
        ASSERT_TRUE(startSession());
        for (int i = 0; i < 130; ++i) {
            openMenu();
            ASSERT_TRUE(shows());
            closeMenu();
            ASSERT_FALSE(shows());
        }
        panel->endSession(true);
        EXPECT_EQ(100, linesWith("Headset menu shown"));
        EXPECT_EQ(100, linesWith("Headset menu closed"));
        EXPECT_EQ(1, linesWith(shownLine(100).c_str()));
        EXPECT_EQ(1, linesWith(closedLine(100).c_str()));
    }
}

// ---- PanelStats::open, which FrameHook checks rig.json more often by ---------------------------------

TEST_F(HeadsetPanelFrames, UT38_OpenFromTheFirstFrameWithTheMenuUntilItCloses)
{
    EXPECT_FALSE(panel->stats().open);
    ASSERT_TRUE(startSession());
    publish();
    EXPECT_FALSE(shows());
    EXPECT_FALSE(panel->stats().open);
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        openMenu();
        EXPECT_FALSE(shows(game, std::nullopt));
        EXPECT_FALSE(panel->stats().open) << "no frame has shown it yet";
        ASSERT_TRUE(shows());
        EXPECT_TRUE(panel->stats().open);

        // Frames without the panel while the menu stays open.
        GameFrame full(16), none(0);
        EXPECT_FALSE(shows(full));
        EXPECT_TRUE(panel->stats().open) << "no room";
        EXPECT_FALSE(shows(none));
        EXPECT_TRUE(panel->stats().open) << "no game picture";
        panel->spaceJumped();
        EXPECT_FALSE(shows(game, std::nullopt));
        EXPECT_TRUE(panel->stats().open) << "waits to be placed again";
        ASSERT_TRUE(shows());
        EXPECT_TRUE(panel->stats().open);

        closeMenu();
        EXPECT_FALSE(shows());
        EXPECT_FALSE(panel->stats().open);
    }
}

TEST_F(HeadsetPanelFrames, UT38_ReopenedBetweenTwoFramesIsOpenOnlyOnceItIsShownAgain)
{
    ASSERT_TRUE(startSession());
    openMenu();
    ASSERT_TRUE(shows());
    closeMenu();
    openMenu();
    EXPECT_FALSE(shows(game, std::nullopt));
    EXPECT_FALSE(panel->stats().open) << "this opening hasn't been in a frame";
    ASSERT_TRUE(shows());
    EXPECT_TRUE(panel->stats().open);
}

TEST_F(HeadsetPanelFrames, UT38_NotOpenAfterThePanelIsDroppedOrOff)
{
    struct Case {
        const char* name;
        std::function<void()> end;
    };
    const Case cases[] = {
        {"the launcher crashed", [this] { world.kill(kLauncher); EXPECT_FALSE(shows()); }},
        {"the launcher stopped", [this] { writer.stop(); EXPECT_FALSE(shows()); }},
        {"the runtime refused the panel",
            [this] {
                g_runtime.withPanel = XR_ERROR_LAYER_INVALID;
                const XrFrameEndInfo* submit = frame(game, kHead);
                ASSERT_NE(&game.info, submit);
                EXPECT_EQ(XR_SUCCESS, submitWithPanel(runtimeEndFrame, kSession, game.info, submit, *panel));
            }},
        {"turned off", [this] { panel->turnOff("UT-38"); }},
        {"the session ended", [this] { panel->endSession(true); }},
        {"the instance is gone", [this] { panel->endSession(false); }},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        g_runtime = Runtime{};
        panel->endSession(true);
        world.running = {kLauncher, kGame};
        PanelError error;
        ASSERT_TRUE(writer.start(error)) << error.text;
        ASSERT_TRUE(startSession());
        EXPECT_FALSE(panel->stats().open);
        openMenu();
        ASSERT_TRUE(shows());
        ASSERT_TRUE(panel->stats().open);
        c.end();
        EXPECT_FALSE(panel->stats().open);
        EXPECT_FALSE(shows());
        EXPECT_FALSE(panel->stats().open);
    }
}
