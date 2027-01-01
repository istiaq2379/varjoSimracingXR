// UT-15, the M5 half: the rig's centre held in the room, and the headset menu, through the
// layer's real hooks (SR-01, SR-04, SR-11, SR-19; IF-08, IF-12). Written from
// docs/plan/m5-locked-to-the-rig-and-menu.md, src/varjo/README.md ("The rig's centre (M5)"),
// HeadsetPanel/README.md, FrameHookLayer.h, RigAnchorStore.h and SpaceWatch.h.
//
// The tests keep a small room: where the game's space, STAGE, the head and the rig are in
// it, in doubles, turned only about +Y. The fake runtime reports what follows from that,
// and a mask must be drawn at the place in the game's space that follows from it too.
//
// Not covered: what a real Varjo recentre does to LOCAL and STAGE (IT-05), and the menu's
// real texture and copy (PanelPictureWarpTest.cpp, IT-18).

#include <gtest/gtest.h>

#include "FrameHookTestGame.hpp"
#include "HeadsetPanelTestSupport.hpp"
#include "LocalAppData.hpp"
#include "RigAnchor.h"
#include "RigConfig.h"

#include <array>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using srxr_test::fakeSpacesAlive;
using srxr_test::fakeSpacesMade;
using Layer = srxr::FrameHookLayer;
using Reason = srxr::FrameHookLayer::UnmaskedReason;

namespace
{
// ---- The room --------------------------------------------------------------------------

// A level place: yaw about +Y in degrees, and a position in metres.
struct Place {
    double yaw = 0, x = 0, y = 0, z = 0;
};
Place turn(double yawDeg, const Place& p)
{
    const double a = yawDeg * 3.14159265358979323846 / 180.0;
    return {p.yaw + yawDeg, std::cos(a) * p.x + std::sin(a) * p.z, p.y, -std::sin(a) * p.x + std::cos(a) * p.z};
}
// what, given in the space `space`, in the space that `space` is given in.
Place outOf(const Place& space, const Place& what)
{
    const Place t = turn(space.yaw, what);
    return {t.yaw, t.x + space.x, t.y + space.y, t.z + space.z};
}
// what, seen from space; both given in the same space.
Place seenFrom(const Place& space, const Place& what) { return turn(-space.yaw, {what.yaw, what.x - space.x, what.y - space.y, what.z - space.z}); }

XrPosef xrPose(const Place& p)
{
    const double half = p.yaw * 3.14159265358979323846 / 360.0;
    return {{0.0f, static_cast<float>(std::sin(half)), 0.0f, static_cast<float>(std::cos(half))},
        {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)}};
}

struct Person {
    Place place;  // of the head in the room
    float pitch = 0, roll = 0;
};
const Person kSeated = {{35.0, 0.40, 1.15, -0.60}, -20.0f, 10.0f};
const Person kLeaning = {{-60.0, 0.10, 1.30, -0.20}, 25.0f, -15.0f};
const Person kStanding = {{150.0, -0.90, 1.70, 0.70}, 5.0f, 30.0f};
const Place kStage = {-125.0, 1.50, 0.0, 2.00};
const Place kGameSpace = {20.0, 0.30, 1.10, -0.50};   // LOCAL, at the last recentre
const Place kGameMoved = {-80.0, -0.55, 1.25, 0.90};  // after another one

uint32_t processId()
{
#if defined(_WIN32)
    return static_cast<uint32_t>(_getpid());
#else
    return static_cast<uint32_t>(getpid());
#endif
}

// The value of "name" in one line of JSON, without its quotes.
std::string field(const std::string& text, const std::string& name)
{
    const size_t at = text.find("\"" + name + "\": ");
    if (at == std::string::npos) return "(no " + name + ")";
    size_t from = at + name.size() + 4;
    const bool quoted = text[from] == '"';
    if (quoted) ++from;
    const size_t to = quoted ? text.find('"', from) : text.find_first_of(",}", from);
    return text.substr(from, to - from);
}

// rig-anchor.json and layer-state.json, in memory.
struct CentreFiles {
    std::mutex mutex;
    std::optional<std::string> anchor;
    int anchorWrites = 0;
    std::vector<std::string> states;  // each write that worked
    int failedStateWrites = 0;
    bool failStateWrites = false;
};

constexpr int64_t kWait = 100 * kMs;  // stageWaitNs here: 9 frames of 11.1 ms
constexpr int kShorterThanTheWait = 5;
constexpr int kLongerThanTheWait = 14;
}  // namespace

class FrameHookCentre : public FrameHookMaskRigRecenter
{
protected:
    void SetUp() override
    {
        FrameHookMaskRigRecenter::SetUp();
        m_rig->write(hardRig(), ++m_stamp);
        m_request->write("request", ++m_requestStamp);  // of an earlier run: no request
    }

    srxr::FrameHookSettings centreSettings()
    {
        srxr::FrameHookSettings s = recenterRigSettings();
        s.logQueueLines = 512;
        std::shared_ptr<CentreFiles> files = m_files;
        s.rigAnchorFile = [files] {
            srxr::RigAnchorFile f;
            f.pathForLog = "fake/rig-anchor.json";
            f.read = [files] {
                std::lock_guard<std::mutex> lock(files->mutex);
                srxr::RigAnchorRead r;
                r.status = files->anchor ? srxr::RigAnchorRead::Status::Ok : srxr::RigAnchorRead::Status::Missing;
                r.text = files->anchor.value_or("");
                return r;
            };
            f.write = [files](const std::string& text, std::string&) {
                std::lock_guard<std::mutex> lock(files->mutex);
                files->anchor = text;
                ++files->anchorWrites;
                return true;
            };
            return f;
        };
        s.layerStateFile = [files] {
            srxr::LayerStateFile f;
            f.pathForLog = "fake/layer-state.json";
            f.write = [files](const std::string& text, std::string& error) {
                std::lock_guard<std::mutex> lock(files->mutex);
                if (files->failStateWrites) {
                    ++files->failedStateWrites;
                    error = "UT-15 the disk is full";
                    return false;
                }
                files->states.push_back(text);
                return true;
            };
            return f;
        };
        s.stageWaitNs = kWait;
        s.rigAnchorThread = false;
        return s;
    }

    void saveCentreAt(const Place& inRoom)
    {
        m_files->anchor = srxr::detection::anchorToText(toPose(xrPose(seenFrom(kStage, inRoom))));
        ASSERT_TRUE(m_files->anchor.has_value());
    }

    // The game starts: instance, session, and its own LOCAL space, with this offset in it.
    std::unique_ptr<Layer> start(MaskGame& g, const srxr::FrameHookSettings& settings, const Place& offset = {})
    {
        auto layer = makeActiveLayer(settings);
        applyRoom();
        startInstance(g);
        if (HasFatalFailure()) return layer;
        m_poll = reinterpret_cast<PFN_xrPollEvent>(lookup(g.request, g.instance, "xrPollEvent"));
        startSession(g);
        if (HasFatalFailure()) return layer;
        const auto create = reinterpret_cast<PFN_xrCreateReferenceSpace>(lookup(g.request, g.instance, "xrCreateReferenceSpace"));
        XrReferenceSpaceCreateInfo info = xrStruct<XrReferenceSpaceCreateInfo>(XR_TYPE_REFERENCE_SPACE_CREATE_INFO);
        info.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        info.poseInReferenceSpace = xrPose(offset);
        EXPECT_EQ(XR_SUCCESS, create(g.session, &info, &g.space));
        return layer;
    }
    std::unique_ptr<Layer> start(MaskGame& g) { return start(g, centreSettings()); }

    // What the runtime reports about the room now.
    void applyRoom()
    {
        const Place head = seenFrom(m_game, m_person.place);
        setHead({{static_cast<float>(head.yaw), m_person.pitch, m_person.roll},
            {static_cast<float>(head.x), static_cast<float>(head.y), static_cast<float>(head.z)}});
        fakeNext().headPose = fakeNext().viewPose[0];
        fakeNext().headPose.position = {static_cast<float>(head.x), static_cast<float>(head.y), static_cast<float>(head.z)};
        fakeNext().stagePose = xrPose(seenFrom(m_game, m_stage));
    }

    void frame(MaskGame& g)
    {
        srxr_test::fakeRenderer().drawCalls = 0;  // the fake records only the first draws
        applyRoom();
        ASSERT_EQ(0, g.frame());
    }

    void expectUnmasked(const MaskGame& g)
    {
        EXPECT_EQ(0, srxr_test::fakeRenderer().drawCalls);
        expectGamesFrameWentDown(g);
    }
    // Both eyes drawn with the rig there, and the frame submitted with the mask.
    void expectMaskedAtGamePlace(const MaskGame& g, const Place& inGame)
    {
        ASSERT_EQ(2, srxr_test::fakeRenderer().drawCalls);
        EXPECT_EQ(XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND, fakeNext().endInfoCopy.environmentBlendMode);
        const Head at = {{static_cast<float>(inGame.yaw), 0, 0}, {static_cast<float>(inGame.x), static_cast<float>(inGame.y), static_cast<float>(inGame.z)}};
        expectRigAt(&at, g);
    }
    void expectMaskedAt(const MaskGame& g, const Place& inRoom) { expectMaskedAtGamePlace(g, seenFrom(m_game, inRoom)); }

    // Frames with the masks at this place in the room each time.
    void framesAt(MaskGame& g, int count, const Place& inRoom)
    {
        for (int i = 0; i < count; ++i) {
            SCOPED_TRACE(testing::Message() << "frame " << i);
            ASSERT_NO_FATAL_FAILURE(frame(g));
            ASSERT_NO_FATAL_FAILURE(expectMaskedAt(g, inRoom));
        }
    }
    void unmaskedFrames(MaskGame& g, int count)
    {
        for (int i = 0; i < count; ++i) {
            SCOPED_TRACE(testing::Message() << "frame " << i);
            ASSERT_NO_FATAL_FAILURE(frame(g));
            expectUnmasked(g);
        }
    }

    // The runtime announces that a reference space moves, and the game reads it.
    void announce(const MaskGame& g, const std::optional<XrPosef>& newOriginInOld, XrTime changeTime,
        XrReferenceSpaceType type = XR_REFERENCE_SPACE_TYPE_LOCAL)
    {
        XrEventDataReferenceSpaceChangePending e = xrStruct<XrEventDataReferenceSpaceChangePending>(XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING);
        e.session = g.session;
        e.referenceSpaceType = type;
        e.changeTime = changeTime;
        e.poseValid = newOriginInOld ? XR_TRUE : XR_FALSE;
        e.poseInPreviousSpace = newOriginInOld.value_or(XrPosef{{0, 0, 0, 1}, {77.0f, 77.0f, 77.0f}});
        srxr_test::queueFakeEvent(e);
        XrEventDataBuffer got = xrStruct<XrEventDataBuffer>(XR_TYPE_EVENT_DATA_BUFFER);
        ASSERT_EQ(XR_SUCCESS, m_poll(g.instance, &got));
        EXPECT_EQ(0, std::memcmp(&e, &got, sizeof(e))) << "the game gets the event as the runtime sent it";
        got.type = XR_TYPE_EVENT_DATA_BUFFER;
        EXPECT_EQ(XR_EVENT_UNAVAILABLE, m_poll(g.instance, &got));
    }

    std::string lastState(Layer& layer)
    {
        layer.pollRigAnchor();
        std::lock_guard<std::mutex> lock(m_files->mutex);
        return m_files->states.empty() ? "(none)" : m_files->states.back();
    }
    void expectCentre(Layer& layer, const std::string& centre)
    {
        const std::string text = lastState(layer);
        EXPECT_EQ(centre, field(text, "centre")) << text;
        const std::string reason = field(text, "reason");
        EXPECT_EQ(centre == "needed" || centre == "off", !reason.empty()) << text;
        expectText(text, "running", centre, reason);
    }
    // Exactly the one line of the README, ended like any text file.
    static void expectText(const std::string& text, const std::string& session, const std::string& centre, const std::string& reason)
    {
        const std::string menu = field(text, "menu");
        const std::string menuReason = field(text, "menu_reason");
        EXPECT_TRUE(menu == "on" || menu == "off") << text;
        EXPECT_EQ(menu == "off", !menuReason.empty()) << text;
        EXPECT_EQ("{\"version\": 1, \"session\": \"" + session + "\", \"centre\": \"" + centre + "\", \"reason\": \"" + reason +
                      "\", \"menu\": \"" + menu + "\", \"menu_reason\": \"" + menuReason + "\", \"process_id\": " + std::to_string(processId()) + "}\n",
            text);
    }

    bool seen(Layer& layer, uint32_t reason) { return (layer.maskStatus().unmaskedReasons & reason) != 0; }

    // The room now.
    Place m_game = kGameSpace;
    Place m_stage = kStage;
    Person m_person = kSeated;

    std::shared_ptr<CentreFiles> m_files = std::make_shared<CentreFiles>();
    PFN_xrPollEvent m_poll = nullptr;
};

// ---- Restart -------------------------------------------------------------------------------

#if defined(_WIN32)
// The whole of SR-04's restart, on real files in a folder of the test's own.
TEST_F(FrameHookCentre, UT15_RestartPutsTheMasksBackInTheRoomWithoutAnyKey)
{
    srxr_test::TempDir data;
    const srxr_test::LocalAppData redirect(data.path().c_str());
    const fs::path config = data.path() / "SimRacingXR" / "config";
    fs::create_directories(config);
    srxr_test::writeTextFile(config / "rig.json", hardRig());
    srxr_test::writeTextFile(config / "recenter.request", "1");

    srxr::FrameHookSettings settings = centreSettings();
    settings.rigMaskSource = &srxr::systemRigMaskSource;
    settings.maskSwitchesFile = &srxr::systemMaskSwitchesFile;
    settings.recenterFile = &srxr::systemRecenterFile;
    settings.rigAnchorFile = &srxr::systemRigAnchorFile;
    settings.layerStateFile = &srxr::systemLayerStateFile;
    ASSERT_EQ(config / "rig-anchor.json", fs::u8path(srxr::systemRigAnchorFile().pathForLog));

    std::string moved = hardRig();
    const std::string was = "[0.0, -0.35, -0.5]";
    moved.replace(moved.find(was), was.size(), "[0.2, -0.25, -0.4]");
    const auto state = [&] {
        const std::vector<std::string> lines = srxr_test::readLines(data.path() / "SimRacingXR" / "layer-state.json");
        return lines.empty() ? std::string() : lines.front();
    };
    {
        MaskGame g;
        auto layer = start(g, settings);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(frame(g));
        ASSERT_NO_FATAL_FAILURE(frame(g));
        srxr_test::writeTextFile(config / "recenter.request", "another press");
        layer->pollRecenter();
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
        m_person = kStanding;
        srxr_test::writeTextFile(config / "rig.json", moved);
        srxr_test::writeTextFile(config / "mask-switches.cfg", "cabin = on\nwheel = off\nbutton_box = on\n");
        layer->pollMaskSwitches();
        layer->pollRigMasks();
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
        EXPECT_EQ(kBoxVertices, srxr_test::fakeRenderer().lastUpdate.vertexCount);
        layer->pollRigAnchor();
        EXPECT_EQ("running", field(state(), "session"));
        EXPECT_EQ("set", field(state(), "centre"));
        endGame(g);
        EXPECT_EQ("ended", field(state(), "session"));
        srxr::setActiveLayerForTesting(nullptr);
    }

    // The next day: LOCAL starts somewhere else, and the driver sits differently.
    srxr_test::resetFakeNext();
    srxr_test::resetFakeRenderer();
    m_game = kGameMoved;
    m_person = kLeaning;
    {
        MaskGame g;
        auto layer = start(g, settings);
        ASSERT_FALSE(HasFatalFailure());
        const srxr_test::FakeRenderer& r = srxr_test::fakeRenderer();
        ASSERT_EQ(kBoxVertices, r.meshVertexCount) << "the wheel is still switched off";
        srxr::detection::Vec3 middle{};
        for (uint32_t v = 0; v < kBoxVertices; ++v) {
            middle = middle + srxr::detection::Vec3{r.meshPositions[3 * v], r.meshPositions[3 * v + 1], r.meshPositions[3 * v + 2]} * (1.0f / kBoxVertices);
        }
        EXPECT_NEAR(0.2f, middle.x, 1e-5f);
        EXPECT_NEAR(-0.25f, middle.y, 1e-5f);
        EXPECT_NEAR(-0.4f, middle.z, 1e-5f);

        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectUnmasked(g);  // a session's first frame never is masked
        for (int i = 0; i < 10; ++i) {
            layer->pollRecenter();
            ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
        }
        const Layer::MaskStatus st = layer->maskStatus();
        EXPECT_EQ(0u, st.recenters);
        EXPECT_TRUE(st.centreLoaded);
        EXPECT_TRUE(st.stageSpace);
        layer->pollRigAnchor();
        EXPECT_EQ("restored", field(state(), "centre"));
        endGame(g);
    }
}

// Two masks moved by themselves in the headset menu, by different amounts: seen in the
// running game, and at the next start without any key; the third mask stays. rig.json gets
// the text the launcher writes (srxr::config::rigToJson); that the menu's keys lead to it is
// MenuMaskMovesTest.cpp in tests/unit/frontend.
TEST_F(FrameHookCentre, UT15_RestartDrawsEachMaskWhereItWasMovedTo)
{
    namespace cfg = srxr::config;
    srxr_test::TempDir data;
    const srxr_test::LocalAppData redirect(data.path().c_str());
    const fs::path config = data.path() / "SimRacingXR" / "config";
    fs::create_directories(config);

    const cfg::json::ParseResult parsed = cfg::json::parse(hardRig());
    ASSERT_TRUE(parsed.ok) << parsed.error;
    cfg::RigConfig rig;
    std::string error;
    ASSERT_TRUE(cfg::rigFromJson(parsed.value, rig, error)) << error;
    cfg::DeviceConfig buttons;
    buttons.id = "box_1";
    buttons.masks = {rig.rigs[0].masks[0]};
    buttons.masks[0].id = "buttons";
    buttons.masks[0].positionM = {0.3, -0.4, -0.45};
    buttons.masks[0].sizeM = {0.2, 0.1, 0.08};
    rig.rigs[0].buttonBoxes = {buttons};
    rig.rigs[0].activeButtonBox = "box_1";
    srxr_test::writeTextFile(config / "rig.json", cfg::rigToJson(rig));
    srxr_test::writeTextFile(config / "recenter.request", "1");

    cfg::RigConfig after = rig;
    after.rigs[0].masks[0].positionM = {-0.12, -0.32, -0.5};
    after.rigs[0].wheels[0].masks[0].positionM = {0.0, -0.3, -0.52};

    srxr::FrameHookSettings settings = centreSettings();
    settings.rigMaskSource = &srxr::systemRigMaskSource;
    settings.maskSwitchesFile = &srxr::systemMaskSwitchesFile;
    settings.recenterFile = &srxr::systemRecenterFile;
    settings.rigAnchorFile = &srxr::systemRigAnchorFile;
    settings.layerStateFile = &srxr::systemLayerStateFile;

    // The middle of each mask's vertices: box, rim, buttons, in that order in the mesh.
    const auto expectMasksAt = [](const cfg::RigConfig& c, const float* positions, uint32_t count) {
        ASSERT_EQ(kBoxVertices + kRimVertices + kBoxVertices, count);
        const cfg::RigProfile& p = c.rigs[0];
        const std::array<double, 3> at[] = {p.masks[0].positionM, p.wheels[0].masks[0].positionM, p.buttonBoxes[0].masks[0].positionM};
        const uint32_t vertices[] = {kBoxVertices, kRimVertices, kBoxVertices};
        uint32_t v = 0;
        for (size_t m = 0; m < 3; ++m) {
            double middle[3] = {};
            for (uint32_t i = 0; i < vertices[m]; ++i, ++v) {
                for (uint32_t k = 0; k < 3; ++k) middle[k] += positions[3 * v + k] / static_cast<double>(vertices[m]);
            }
            for (size_t k = 0; k < 3; ++k) EXPECT_NEAR(at[m][k], middle[k], 1e-5) << "mask " << m << " axis " << k;
        }
    };
    const srxr_test::FakeRenderer& r = srxr_test::fakeRenderer();
    {
        MaskGame g;
        auto layer = start(g, settings);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(expectMasksAt(rig, r.meshPositions, r.meshVertexCount));
        ASSERT_NO_FATAL_FAILURE(frame(g));
        ASSERT_NO_FATAL_FAILURE(frame(g));
        srxr_test::writeTextFile(config / "recenter.request", "another press");
        layer->pollRecenter();
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
        srxr_test::writeTextFile(config / "rig.json", cfg::rigToJson(after));
        layer->pollRigMasks();
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
        ASSERT_NO_FATAL_FAILURE(expectMasksAt(after, r.lastUpdatePositions, r.lastUpdate.vertexCount));
        layer->pollRigAnchor();
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }

    // The next start: LOCAL is somewhere else, and nobody presses a key.
    srxr_test::resetFakeNext();
    srxr_test::resetFakeRenderer();
    m_game = kGameMoved;
    m_person = kLeaning;
    {
        MaskGame g;
        auto layer = start(g, settings);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(expectMasksAt(after, r.meshPositions, r.meshVertexCount));
        ASSERT_NO_FATAL_FAILURE(frame(g));
        for (int i = 0; i < 3; ++i) {
            layer->pollRecenter();
            layer->pollRigMasks();
            ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
        }
        ASSERT_NO_FATAL_FAILURE(expectMasksAt(after, r.meshPositions, r.meshVertexCount));
        EXPECT_EQ(0u, layer->maskStatus().recenters) << "no key";
        endGame(g);
    }
}
#endif

TEST_F(FrameHookCentre, UT15_NewSessionInTheSameGameKeepsTheCentre)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
    for (XrSwapchain s : g.swapchains) ASSERT_EQ(XR_SUCCESS, g.destroySwapchain(s));
    ASSERT_EQ(XR_SUCCESS, g.destroySession(g.session));
    EXPECT_EQ(0u, fakeSpacesAlive(XR_REFERENCE_SPACE_TYPE_STAGE)) << "the layer's own space goes with its session";
    EXPECT_EQ(0, fakeNext().spacesDestroyedLate);
    fakeNext().createSwapchainCalls = 0;  // the runtime reuses the handles startSession expects
    ASSERT_NO_FATAL_FAILURE(startSession(g));
    m_person = kStanding;
    ASSERT_NO_FATAL_FAILURE(frame(g));
    expectUnmasked(g);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    expectCentre(*layer, "restored");
    endGame(g);
    EXPECT_EQ(0, fakeNext().badSpaceDestroys);
    EXPECT_EQ(0, fakeNext().badSpaceLocates);
}

// ---- Held in STAGE --------------------------------------------------------------------------------

TEST_F(FrameHookCentre, UT15_StageIsLocatedOncePerFrameInTheGamesSpace)
{
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_EQ(1u, fakeSpacesMade(XR_REFERENCE_SPACE_TYPE_STAGE));
    const srxr_test::FakeSpace& stage = fakeNext().createdSpaces[0];
    EXPECT_EQ(XR_REFERENCE_SPACE_TYPE_STAGE, stage.type);
    EXPECT_EQ(1.0f, stage.poseInReferenceSpace.orientation.w) << "STAGE itself, no offset";
    ASSERT_NO_FATAL_FAILURE(frame(g));
    for (int i = 0; i < 10; ++i) {
        const int before = fakeNext().locateStageCalls;
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
        EXPECT_EQ(before + 1, fakeNext().locateStageCalls);
        EXPECT_EQ(g.space, fakeNext().locateStageBase);
        EXPECT_EQ(g.endInfo.displayTime, fakeNext().locateStageTime);
    }
    endGame(g);
    EXPECT_EQ(0u, fakeSpacesAlive(XR_REFERENCE_SPACE_TYPE_STAGE));
}

TEST_F(FrameHookCentre, UT15_MasksStayInTheRoomThroughARecentreFromItsChangeTimeOn)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    m_person = kLeaning;
    // Announced three frames ahead.
    const XrTime change = fakeNext().nextDisplayTime + 3 * fakeNext().displayPeriod;
    ASSERT_NO_FATAL_FAILURE(announce(g, xrPose(seenFrom(m_game, kGameMoved)), change));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    EXPECT_EQ(0u, layer->maskStatus().spaceChanges);
    m_game = kGameMoved;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 5, kSeated.place));
    EXPECT_EQ(1u, layer->maskStatus().spaceChanges);

    // And one the runtime doesn't announce.
    m_game = kGameSpace;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    EXPECT_EQ(1u, layer->maskStatus().recenters);
    endGame(g);
    const std::vector<std::string> lines = srxr_test::readLines(goodLog());
    expectFramePathLineOnce(srxr_test::linesContaining(lines, "Reference space change: LOCAL").size(), layer->log().droppedLines(), "the recentre");
}

TEST_F(FrameHookCentre, UT15_LostStageHoldsTheMasksWhereTheyWere)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    for (int way = 0; way < 2; ++way) {
        SCOPED_TRACE(way == 0 ? "not located" : "xrLocateSpace fails");
        if (way == 0) {
            fakeNext().stageFlags = 0;
        } else {
            fakeNext().locateSpaceResult = XR_ERROR_RUNTIME_FAILURE;
        }
        m_person = kLeaning;
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kSeated.place));
        fakeNext().stageFlags = srxr_test::kFakeLocated;
        fakeNext().locateSpaceResult = XR_SUCCESS;
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    }
    // Half located is not located.
    fakeNext().stageFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    endGame(g);
}

TEST_F(FrameHookCentre, UT15_RecentreWhileStageIsLostLeavesTheMasksOutUntilItIsLocated)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    fakeNext().stageFlags = 0;
    const XrTime change = fakeNext().nextDisplayTime + 2 * fakeNext().displayPeriod;
    ASSERT_NO_FATAL_FAILURE(announce(g, xrPose(seenFrom(m_game, kGameMoved)), change));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    EXPECT_FALSE(seen(*layer, Reason::RigNotLocated));
    m_game = kGameMoved;
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 3));
    EXPECT_TRUE(seen(*layer, Reason::RigNotLocated));
    EXPECT_EQ(Layer::MaskState::On, layer->maskStatus().state);
    fakeNext().stageFlags = srxr_test::kFakeLocated;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    endGame(g);
}

TEST_F(FrameHookCentre, UT15_PressWhileStageIsLostWaitsForItAndCountsOnce)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    layer->pollRigAnchor();
    EXPECT_EQ(1, m_files->anchorWrites);

    fakeNext().stageFlags = 0;
    m_person = kLeaning;
    request(*layer);
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, kShorterThanTheWait - 1, kSeated.place));
    EXPECT_EQ(1u, layer->maskStatus().recenters);
    fakeNext().stageFlags = srxr_test::kFakeLocated;
    m_person = kStanding;  // where the head is in the first frame that has both
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kStanding.place));
    m_person = kLeaning;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kStanding.place));
    EXPECT_EQ(2u, layer->maskStatus().recenters);
    layer->pollRigAnchor();
    EXPECT_EQ(2, m_files->anchorWrites);
    endGame(g);
}

// ---- How a game start goes ------------------------------------------------------------------------

TEST_F(FrameHookCentre, UT15_GoodFileIsRestoredAndNeverDrawnElsewhere)
{
    saveCentreAt(kStanding.place);
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    expectUnmasked(g);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kStanding.place));
    expectCentre(*layer, "restored");
    EXPECT_EQ(0, m_files->anchorWrites);
    const Layer::MaskStatus st = layer->maskStatus();
    EXPECT_TRUE(st.stageSpace && st.centreSet && st.centreLoaded);

    m_person = kLeaning;
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kLeaning.place));
    expectCentre(*layer, "set");
    EXPECT_EQ(1, m_files->anchorWrites);
    endGame(g);
    const std::vector<std::string> lines = srxr_test::readLines(goodLog());
    expectFramePathLineOnce(srxr_test::linesContaining(lines, "Reference spaces the runtime offers: VIEW, LOCAL, STAGE").size(),
        layer->log().droppedLines(), "the reference spaces");
}

TEST_F(FrameHookCentre, UT15_DamagedOrOversizedFileMeansNoMasksUntilAPress)
{
    for (const std::string& text : {std::string("{\"version\": 1, \"position_m\": [0, 0"), std::string(srxr::detection::kMaxAnchorTextLength + 1, ' ')}) {
        SCOPED_TRACE(text.substr(0, 10));
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        m_files->states.clear();
        m_files->anchorWrites = 0;
        m_files->anchor = text;
        MaskGame g;
        auto layer = start(g);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 20));
        expectCentre(*layer, "needed");
        EXPECT_EQ("The saved rig centre can't be read.", field(lastState(*layer), "reason"));
        EXPECT_TRUE(seen(*layer, Reason::CentreNeeded));
        EXPECT_EQ(text, m_files->anchor) << "left as it is";
        request(*layer);
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
        expectCentre(*layer, "set");
        EXPECT_EQ(1, m_files->anchorWrites);
        EXPECT_TRUE(srxr::detection::anchorFromText(*m_files->anchor).anchor.has_value());
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

TEST_F(FrameHookCentre, UT15_NoStageMeansNoMasksUntilAPressAndNothingIsSaved)
{
    for (const bool listed : {false, true}) {
        for (const bool withFile : {false, true}) {
            SCOPED_TRACE(testing::Message() << (listed ? "creating it fails" : "not listed") << (withFile ? ", with a file" : ", without a file"));
            srxr_test::resetFakeNext();
            srxr_test::resetFakeRenderer();
            fakeNext().offerStage = listed;
            fakeNext().createStageResult = XR_ERROR_RUNTIME_FAILURE;
            m_files->states.clear();
            m_files->anchor.reset();
            if (withFile) saveCentreAt(kStanding.place);
            const std::optional<std::string> before = m_files->anchor;
            m_person = kSeated;
            MaskGame g;
            auto layer = start(g);
            ASSERT_FALSE(HasFatalFailure());
            ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 20));
            expectCentre(*layer, "needed");
            EXPECT_TRUE(seen(*layer, Reason::CentreNeeded));
            EXPECT_FALSE(layer->maskStatus().stageSpace);

            request(*layer);
            ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
            m_person = kLeaning;
            ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
            expectCentre(*layer, "set");
            endGame(g);
            EXPECT_EQ(0, m_files->anchorWrites);
            EXPECT_EQ(before, m_files->anchor);
            EXPECT_EQ(0, fakeNext().locateStageCalls);
            EXPECT_EQ(0, fakeNext().badSpaceDestroys);
            srxr::setActiveLayerForTesting(nullptr);
        }
    }
}

TEST_F(FrameHookCentre, UT15_LateStageRestoresTheCentreBeforeAndAfterTheWait)
{
    for (const int late : {kShorterThanTheWait, kLongerThanTheWait}) {
        SCOPED_TRACE(late);
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        m_files->states.clear();
        saveCentreAt(kSeated.place);
        fakeNext().stageFlags = 0;
        MaskGame g;
        auto layer = start(g);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, late));
        EXPECT_TRUE(seen(*layer, Reason::RigNotLocated));
        if (late == kLongerThanTheWait) {
            expectCentre(*layer, "needed");
        } else {
            EXPECT_NE("needed", field(lastState(*layer), "centre")) << "not before the wait is over";
        }
        fakeNext().stageFlags = srxr_test::kFakeLocated;
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
        expectCentre(*layer, "restored");
        EXPECT_EQ(0u, layer->maskStatus().recenters);
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

TEST_F(FrameHookCentre, UT15_PressBeforeTheWaitIsOverIsTakenWithStageWhenItComes)
{
    saveCentreAt(kStanding.place);
    fakeNext().stageFlags = 0;
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 2));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 2));
    EXPECT_EQ(0u, layer->maskStatus().recenters);
    fakeNext().stageFlags = srxr_test::kFakeLocated;
    m_person = kLeaning;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kLeaning.place));
    expectCentre(*layer, "set");
    EXPECT_EQ(1, m_files->anchorWrites);
    EXPECT_EQ(1u, layer->maskStatus().recenters);
    m_game = kGameMoved;  // held in STAGE: a recentre doesn't matter
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kLeaning.place));
    endGame(g);
}

TEST_F(FrameHookCentre, UT15_PressWithoutStageIsTakenInTheGamesSpaceOnceTheWaitIsOver)
{
    for (const bool pressFirst : {true, false}) {
        SCOPED_TRACE(pressFirst ? "pressed before the wait was over" : "pressed after it");
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        m_files->states.clear();
        m_files->anchorWrites = 0;
        saveCentreAt(kStanding.place);
        const std::optional<std::string> saved = m_files->anchor;
        fakeNext().stageFlags = 0;
        m_game = kGameSpace;
        m_person = kSeated;
        MaskGame g;
        auto layer = start(g);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 2));
        if (pressFirst) {
            request(*layer);
            int frames = 0;
            do {
                ASSERT_NO_FATAL_FAILURE(frame(g));
                ASSERT_LT(++frames, 20) << "the press is never taken";
            } while (layer->maskStatus().recenters == 0);
            EXPECT_GE(frames, kShorterThanTheWait);
        } else {
            ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, kLongerThanTheWait));
            expectCentre(*layer, "needed");
            request(*layer);
            ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
        }
        m_person = kLeaning;
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
        expectCentre(*layer, "set");
        EXPECT_EQ(0, m_files->anchorWrites) << "this centre isn't saved";
        EXPECT_EQ(saved, m_files->anchor);

        // STAGE comes back: the masks stay where they are, still in the game's space.
        fakeNext().stageFlags = srxr_test::kFakeLocated;
        const Place inGame = seenFrom(m_game, kSeated.place);
        for (int i = 0; i < 4; ++i) {
            if (i == 2) m_game = kGameMoved;  // so an unannounced jump takes them along
            ASSERT_NO_FATAL_FAILURE(frame(g));
            ASSERT_NO_FATAL_FAILURE(expectMaskedAtGamePlace(g, inGame));
        }
        EXPECT_EQ(0, m_files->anchorWrites);
        expectCentre(*layer, "set");

        // The next press is held in STAGE and saved again.
        request(*layer);
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kLeaning.place));
        m_game = kGameSpace;
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kLeaning.place));
        layer->pollRigAnchor();
        EXPECT_EQ(1, m_files->anchorWrites);
        EXPECT_NE(saved, m_files->anchor);
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

TEST_F(FrameHookCentre, UT15_WithoutAFileTheMasksAreWhereBoxAnchorSays)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    expectUnmasked(g);
    for (int i = 0; i < 20; ++i) {
        if (i == 5) fakeNext().stageFlags = 0;  // no centre to hold, so STAGE doesn't matter
        ASSERT_NO_FATAL_FAILURE(frame(g));
        ASSERT_NO_FATAL_FAILURE(expectMaskedAtGamePlace(g, Place{}));
        m_person = kLeaning;
    }
    expectCentre(*layer, "default");
    EXPECT_FALSE(layer->maskStatus().centreSet);
    fakeNext().stageFlags = srxr_test::kFakeLocated;
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kLeaning.place));
    expectCentre(*layer, "set");
    EXPECT_EQ(1, m_files->anchorWrites);
    endGame(g);
}

TEST_F(FrameHookCentre, UT15_TheWaitCountsOnlyFramesWithHeadTracking)
{
    saveCentreAt(kSeated.place);
    fakeNext().stageFlags = 0;
    const XrViewStateFlags tracked = fakeNext().viewStateFlags;
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 3));
    // A long total loss: many times the wait.
    fakeNext().viewStateFlags = 0;
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 200));
    EXPECT_NE("needed", field(lastState(*layer), "centre"));
    const size_t writes = m_files->states.size();
    fakeNext().viewStateFlags = tracked;
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 2));
    EXPECT_NE("needed", field(lastState(*layer), "centre")) << "the loss itself doesn't count";
    EXPECT_EQ(writes, m_files->states.size());
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, kLongerThanTheWait));
    expectCentre(*layer, "needed");
    endGame(g);
}

TEST_F(FrameHookCentre, UT15_FlickeringHeadTrackingStillReachesTheWait)
{
    saveCentreAt(kSeated.place);
    fakeNext().stageFlags = 0;
    const XrViewStateFlags tracked = fakeNext().viewStateFlags;
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 1));
    // One tracked frame, then four lost ones, again and again.
    const auto flicker = [&](int rounds) {
        for (int i = 0; i < rounds; ++i) {
            fakeNext().viewStateFlags = tracked;
            ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 1));
            fakeNext().viewStateFlags = 0;
            ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 4));
        }
    };
    ASSERT_NO_FATAL_FAILURE(flicker(4));  // 20 frames, longer than the wait, but only 4 tracked
    EXPECT_NE("needed", field(lastState(*layer), "centre"));
    ASSERT_NO_FATAL_FAILURE(flicker(3 * kLongerThanTheWait));
    expectCentre(*layer, "needed");
    // The key works then, in a frame with tracking.
    request(*layer);
    fakeNext().viewStateFlags = tracked;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectCentre(*layer, "set");
    endGame(g);
}

// ---- Without STAGE: the centre moves back by what the runtime says -----------------------------------

// OpenXR 1.1, 7.1: poseInPreviousSpace is the new space's origin in the previous one. All
// by hand. The rig's centre is at (1, 1.2, -2) in LOCAL, yaw 0. LOCAL moves to (1, 0, 0)
// and turns 90 degrees left (+90 about +Y): its forward, -Z, is then the old -X, and its
// right, +X, the old -Z. From the new origin the centre is 2 m along the old -Z, so it is
// at (2, 1.2, 0), and it now looks 90 degrees to the right: yaw -90.
TEST_F(FrameHookCentre, UT15_WithoutStageTheCentreMovesBackByTheAnnouncedPose)
{
    const XrPosef newOrigin = xrPose({90.0, 1.0, 0.0, 0.0});
    struct Case {
        const char* name;
        Place offset;         // of the game's space in LOCAL
        Place before, after;  // the centre in the game's space
    };
    const Case cases[] = {
        {"the game draws in LOCAL", {}, {0.0, 1.0, 1.2, -2.0}, {-90.0, 2.0, 1.2, 0.0}},
        // The game's space sits at (0, 0.5, -1) in LOCAL and is turned 180 degrees. Before:
        // the centre is (1, 0.7, -1) from there, turned round: (-1, 0.7, 1), yaw 180. After:
        // (2, 1.2, 0) - (0, 0.5, -1) = (2, 0.7, 1), turned round: (-2, 0.7, -1), and yaw
        // -90 - 180 = 90.
        {"the game's space has an offset in LOCAL", {180.0, 0.0, 0.5, -1.0}, {180.0, -1.0, 0.7, 1.0}, {90.0, -2.0, 0.7, -1.0}},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        fakeNext().offerStage = false;
        m_game = Place{};
        m_person = {c.before, 10.0f, 5.0f};
        MaskGame g;
        auto layer = start(g, centreSettings(), c.offset);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(frame(g));
        request(*layer);
        ASSERT_NO_FATAL_FAILURE(frame(g));
        ASSERT_NO_FATAL_FAILURE(expectMaskedAtGamePlace(g, c.before));
        ASSERT_NO_FATAL_FAILURE(announce(g, newOrigin, fakeNext().nextDisplayTime + 2 * fakeNext().displayPeriod));
        for (int i = 0; i < 6; ++i) {
            SCOPED_TRACE(testing::Message() << "frame " << i);
            ASSERT_NO_FATAL_FAILURE(frame(g));
            ASSERT_NO_FATAL_FAILURE(expectMaskedAtGamePlace(g, i < 2 ? c.before : c.after));
        }
        EXPECT_EQ(1u, layer->maskStatus().spaceChanges);
        expectCentre(*layer, "set");
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

TEST_F(FrameHookCentre, UT15_WithoutStageAChangeOfAnotherSpaceMovesNothing)
{
    fakeNext().offerStage = false;
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    ASSERT_NO_FATAL_FAILURE(announce(g, xrPose({90.0, 1.0, 0.0, 0.0}), fakeNext().nextDisplayTime, XR_REFERENCE_SPACE_TYPE_STAGE));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kSeated.place));
    endGame(g);
}

// ---- The game goes on in another space, without STAGE ------------------------------------------------

namespace
{
const Place kOffsetA = {-40.0, 0.20, 0.10, -0.30};  // the game's spaces in LOCAL
const Place kOffsetB = {110.0, -0.70, 0.40, 0.25};
}  // namespace

class FrameHookGameSpace : public FrameHookCentre
{
protected:
    void SetUp() override
    {
        FrameHookCentre::SetUp();
        fakeNext().offerStage = false;
        m_game = outOf(kGameSpace, kOffsetA);
    }
    // Masks at kSeated, held in the game's space, which has kOffsetA in LOCAL.
    std::unique_ptr<Layer> centredGame(MaskGame& g)
    {
        auto layer = start(g, centreSettings(), kOffsetA);
        if (HasFatalFailure()) return layer;
        frame(g);
        request(*layer);
        framesAt(g, 2, kSeated.place);
        m_person = kLeaning;
        return layer;
    }
    XrSpace newSpace(MaskGame& g, XrReferenceSpaceType type, const Place& offset)
    {
        const auto create = reinterpret_cast<PFN_xrCreateReferenceSpace>(lookup(g.request, g.instance, "xrCreateReferenceSpace"));
        XrReferenceSpaceCreateInfo info = xrStruct<XrReferenceSpaceCreateInfo>(XR_TYPE_REFERENCE_SPACE_CREATE_INFO);
        info.referenceSpaceType = type;
        info.poseInReferenceSpace = xrPose(offset);
        XrSpace space = XR_NULL_HANDLE;
        EXPECT_EQ(XR_SUCCESS, create(g.session, &info, &space));
        return space;
    }
    // The first frame in another space may go down unmasked (its views are located in a space
    // the layer hasn't seen submitted yet), but never with the masks elsewhere.
    void firstFrameThere(MaskGame& g)
    {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        if (fakeNext().endInfoCopy.environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND) {
            expectMaskedAt(g, kSeated.place);
        } else {
            expectGamesFrameWentDown(g);
        }
    }
    void expectLost(Layer& layer, MaskGame& g)
    {
        ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 5));
        expectCentre(layer, "needed");
        EXPECT_TRUE(seen(layer, Reason::CentreNeeded));
        request(layer);
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, m_person.place));
        expectCentre(layer, "set");
        EXPECT_EQ(0, m_files->anchorWrites) << "a centre in the game's space isn't saved";
    }
};

TEST_F(FrameHookGameSpace, UT15_AnotherSpaceOfTheSameTypeCarriesTheCentreOver)
{
    MaskGame g;
    auto layer = centredGame(g);
    ASSERT_FALSE(HasFatalFailure());
    const XrSpace first = g.space;
    g.space = newSpace(g, XR_REFERENCE_SPACE_TYPE_LOCAL, kOffsetB);
    ASSERT_NE(first, g.space);
    m_game = outOf(kGameSpace, kOffsetB);
    ASSERT_NO_FATAL_FAILURE(firstFrameThere(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kSeated.place));
    expectCentre(*layer, "set");
    // And back.
    g.space = first;
    m_game = outOf(kGameSpace, kOffsetA);
    ASSERT_NO_FATAL_FAILURE(firstFrameThere(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kSeated.place));
    EXPECT_EQ(1u, layer->maskStatus().recenters);
    endGame(g);
}

TEST_F(FrameHookGameSpace, UT15_AReusedHandleWithAnotherOffsetIsAnotherSpace)
{
    MaskGame g;
    auto layer = centredGame(g);
    ASSERT_FALSE(HasFatalFailure());
    const auto destroy = reinterpret_cast<PFN_xrDestroySpace>(lookup(g.request, g.instance, "xrDestroySpace"));
    ASSERT_EQ(XR_SUCCESS, destroy(g.space));
    fakeNext().forcedSpace = g.space;
    ASSERT_EQ(g.space, newSpace(g, XR_REFERENCE_SPACE_TYPE_LOCAL, kOffsetB));
    m_game = outOf(kGameSpace, kOffsetB);
    ASSERT_NO_FATAL_FAILURE(firstFrameThere(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kSeated.place));

    // The same again with the same offset: nothing has moved.
    ASSERT_EQ(XR_SUCCESS, destroy(g.space));
    fakeNext().forcedSpace = g.space;
    ASSERT_EQ(g.space, newSpace(g, XR_REFERENCE_SPACE_TYPE_LOCAL, kOffsetB));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    endGame(g);
}

TEST_F(FrameHookGameSpace, UT15_ASpaceThatCantBeRelatedLosesTheCentre)
{
    for (const bool otherType : {true, false}) {
        SCOPED_TRACE(otherType ? "another type" : "not a reference space the layer saw");
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        fakeNext().offerStage = false;
        m_files->states.clear();
        m_game = outOf(kGameSpace, kOffsetA);
        m_person = kSeated;
        MaskGame g;
        auto layer = centredGame(g);
        ASSERT_FALSE(HasFatalFailure());
        g.space = otherType ? newSpace(g, XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR, {}) : fakeHandle<XrSpace>(0x7F01);
        m_game = kGameMoved;
        ASSERT_NO_FATAL_FAILURE(expectLost(*layer, g));
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

// The layer remembers the last 16 spaces a game made.
TEST_F(FrameHookGameSpace, UT15_ManySpacesNeverPutTheMasksElsewhere)
{
    MaskGame g;
    auto layer = centredGame(g);
    ASSERT_FALSE(HasFatalFailure());
    const XrSpace first = g.space;
    for (int i = 0; i < 19; ++i) newSpace(g, XR_REFERENCE_SPACE_TYPE_LOCAL, {i * 10.0, 0.1 * i, 0, 0});
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    g.space = newSpace(g, XR_REFERENCE_SPACE_TYPE_LOCAL, kOffsetB);
    m_game = outOf(kGameSpace, kOffsetB);
    ASSERT_NO_FATAL_FAILURE(firstFrameThere(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    // The very first one again: its offset is forgotten by now.
    g.space = first;
    m_game = outOf(kGameSpace, kOffsetA);
    ASSERT_NO_FATAL_FAILURE(expectLost(*layer, g));
    endGame(g);
}

TEST_F(FrameHookGameSpace, UT15_ARecentreWithoutAPoseLosesTheCentreAtItsChangeTime)
{
    MaskGame g;
    auto layer = centredGame(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(announce(g, std::nullopt, fakeNext().nextDisplayTime + 2 * fakeNext().displayPeriod));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    m_game = kGameMoved;
    ASSERT_NO_FATAL_FAILURE(expectLost(*layer, g));
    endGame(g);
}

TEST_F(FrameHookCentre, UT15_WithStageAnotherGameSpaceChangesNothing)
{
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    g.space = fakeHandle<XrSpace>(0x7F01);
    m_game = kGameMoved;
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    EXPECT_EQ(g.space, fakeNext().locateStageBase);
    expectCentre(*layer, "restored");
    endGame(g);
}

// ---- STAGE itself moves (a new room setup) ----------------------------------------------------------

TEST_F(FrameHookCentre, UT15_StageMovedByAKnownPoseKeepsTheMasksOnTheRigAndSavesTheCentreAgain)
{
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    m_person = kLeaning;
    const Place moved = outOf(kStage, {65.0, 0.4, 0.2, -1.0});
    ASSERT_NO_FATAL_FAILURE(announce(g, xrPose(seenFrom(kStage, moved)), fakeNext().nextDisplayTime + 2 * fakeNext().displayPeriod, XR_REFERENCE_SPACE_TYPE_STAGE));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    layer->pollRigAnchor();
    EXPECT_EQ(0, m_files->anchorWrites);
    m_stage = moved;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 5, kSeated.place));
    expectCentre(*layer, "restored");
    EXPECT_EQ(1, m_files->anchorWrites);
    // What is saved is the rig in the new STAGE.
    const std::optional<srxr::detection::Pose> saved = srxr::detection::anchorFromText(*m_files->anchor).anchor;
    ASSERT_TRUE(saved.has_value());
    const Place want = seenFrom(moved, kSeated.place);
    EXPECT_NEAR(want.x, saved->position.x, 1e-4);
    EXPECT_NEAR(want.y, saved->position.y, 1e-4);
    EXPECT_NEAR(want.z, saved->position.z, 1e-4);
    endGame(g);
    EXPECT_EQ(1, m_files->anchorWrites);
}

TEST_F(FrameHookCentre, UT15_StageMovedByAnUnknownPoseKeepsTheSavedCentreAndSaysSo)
{
    saveCentreAt(kSeated.place);
    const std::optional<std::string> saved = m_files->anchor;
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    ASSERT_NO_FATAL_FAILURE(announce(g, std::nullopt, fakeNext().nextDisplayTime, XR_REFERENCE_SPACE_TYPE_STAGE));
    m_stage = outOf(kStage, {65.0, 0.4, 0.2, -1.0});
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 5, outOf(m_stage, seenFrom(kStage, kSeated.place))));
    endGame(g);
    EXPECT_EQ(0, m_files->anchorWrites);
    EXPECT_EQ(saved, m_files->anchor);
    expectFramePathLineOnce(
        srxr_test::linesContaining(srxr_test::readLines(goodLog()), "STAGE moved, and how far isn't known; the centre may be off, press the recenter key").size(),
        layer->log().droppedLines(), "STAGE moved");
}

// ---- "off": no masks in this game, whatever the driver presses --------------------------------------

class FrameHookMaskOff : public FrameHookCentre
{
protected:
    srxr::FrameHookSettings offSettings()
    {
        srxr::FrameHookSettings s = centreSettings();
        s.maskOffWaitNs = kWait;
        return s;
    }
    void quadViews(MaskGame& g, bool on)
    {
        g.submittedViewCount = on ? 4 : 2;
        fakeNext().locateViewCount = on ? 4 : 2;
    }
    void gamesOwnFrames(MaskGame& g, int count)
    {
        for (int i = 0; i < count; ++i) {
            ASSERT_NO_FATAL_FAILURE(frame(g));
            expectGamesFrameWentDown(g);
        }
    }
};

TEST_F(FrameHookMaskOff, UT15_NoD3D11DeviceIsOffFromTheStart)
{
    m_files->anchor = "damaged";  // a needed centre, too: the key wouldn't help, so it isn't asked for
    auto layer = makeActiveLayer(offSettings());
    applyRoom();
    MaskGame g;
    ASSERT_NO_FATAL_FAILURE(startInstance(g));
    ASSERT_NO_FATAL_FAILURE(startSession(g, XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR));
    ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, 20));
    expectCentre(*layer, "off");
    EXPECT_EQ(0u, field(lastState(*layer), "reason").find("Masking is off in this game: "));
    EXPECT_EQ(1u, m_files->states.size());
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, 3));
    expectCentre(*layer, "off");
    endGame(g);
    EXPECT_EQ(2u, m_files->states.size());
    EXPECT_EQ("ended", field(m_files->states.back(), "session"));
}

TEST_F(FrameHookMaskOff, UT15_ARefusedMaskIsOffForTheSession)
{
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g, offSettings());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectCentre(*layer, "restored");
    fakeNext().refuseAlphaBlendResult = XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED;
    ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, 20));
    expectCentre(*layer, "off");
    EXPECT_EQ(2u, m_files->states.size());
    endGame(g);
}

TEST_F(FrameHookMaskOff, UT15_FourViewsAreOffOnlyAfterTheWaitAndTwoBringTheMasksBack)
{
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g, offSettings());
    ASSERT_FALSE(HasFatalFailure());
    quadViews(g, true);
    ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, kShorterThanTheWait));
    EXPECT_NE("off", field(lastState(*layer), "centre"));
    ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, 2 * kLongerThanTheWait));
    expectCentre(*layer, "off");
    EXPECT_NE(std::string::npos, field(lastState(*layer), "reason").find("quad views")) << lastState(*layer);
    const size_t writes = m_files->states.size();
    for (int i = 0; i < 100; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        layer->pollRigAnchor();
    }
    EXPECT_EQ(writes, m_files->states.size()) << "said once";

    quadViews(g, false);
    ASSERT_NO_FATAL_FAILURE(frame(g));  // the layout is learned again
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    expectCentre(*layer, "restored");
    EXPECT_EQ(writes + 1, m_files->states.size());

    // A short spell of four views is nothing to report.
    quadViews(g, true);
    ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, kShorterThanTheWait));
    quadViews(g, false);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectCentre(*layer, "restored");
    EXPECT_EQ(writes + 1, m_files->states.size());
    endGame(g);
}

TEST_F(FrameHookMaskOff, UT15_FramesWithoutA3dViewLeaveTheCentreAsItWas)
{
    const auto loadingFrames = [&](Layer& layer, MaskGame& g, int count) {
        g.noProjection = true;
        for (int i = 0; i < count; ++i) {
            ASSERT_NO_FATAL_FAILURE(frame(g));
            EXPECT_EQ(&g.endInfo, fakeNext().endInfoPtr);
            layer.pollRigAnchor();
        }
        g.noProjection = false;
    };
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g, offSettings());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(loadingFrames(*layer, g, 20 * kLongerThanTheWait));  // from the first frame on
    EXPECT_TRUE(seen(*layer, Reason::NoProjectionLayer));
    expectCentre(*layer, "restored");
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectCentre(*layer, "restored");
    ASSERT_NO_FATAL_FAILURE(loadingFrames(*layer, g, 20 * kLongerThanTheWait));  // and in between
    expectCentre(*layer, "restored");
    EXPECT_EQ(1u, m_files->states.size());

    // Four views still are off, also with such frames in between, and stay so through them.
    quadViews(g, true);
    for (int i = 0; i < 2 * kLongerThanTheWait; ++i) {
        ASSERT_NO_FATAL_FAILURE(gamesOwnFrames(g, 1));
        ASSERT_NO_FATAL_FAILURE(loadingFrames(*layer, g, 1));
    }
    expectCentre(*layer, "off");
    EXPECT_NE(std::string::npos, field(lastState(*layer), "reason").find("quad views")) << lastState(*layer);
    ASSERT_NO_FATAL_FAILURE(loadingFrames(*layer, g, 20 * kLongerThanTheWait));
    expectCentre(*layer, "off");
    EXPECT_EQ(2u, m_files->states.size());
    endGame(g);
}

TEST_F(FrameHookMaskOff, UT15_EveryMaskSwitchedOffIsNotOff)
{
    saveCentreAt(kSeated.place);
    m_rig->write(hardRig(false, false), ++m_stamp);
    MaskGame g;
    auto layer = start(g, offSettings());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 3 * kLongerThanTheWait));
    EXPECT_TRUE(seen(*layer, Reason::NoMasks));
    expectCentre(*layer, "restored");  // the driver's own switches
    endGame(g);
}

TEST_F(FrameHookMaskOff, UT15_ANeededCentreAndTrackingLossAreNotOff)
{
    m_files->anchor = "damaged";
    MaskGame g;
    auto layer = start(g, offSettings());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(unmaskedFrames(g, 3 * kLongerThanTheWait));
    expectCentre(*layer, "needed");  // the key helps
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectCentre(*layer, "set");
    const size_t writes = m_files->states.size();
    const XrViewStateFlags tracked = fakeNext().viewStateFlags;
    fakeNext().viewStateFlags = 0;
    for (int i = 0; i < 400; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        layer->pollRigAnchor();
    }
    EXPECT_EQ(writes, m_files->states.size()) << "tracking lost says nothing about the game";
    fakeNext().viewStateFlags = tracked;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    EXPECT_EQ(writes, m_files->states.size());
    endGame(g);
}

TEST_F(FrameHookMaskOff, UT15_GoingOffAndBackDoesNotAllocate)
{
    saveCentreAt(kSeated.place);
    MaskGame g;
    auto layer = start(g, offSettings());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    uint64_t allocations = 0;
    for (int i = 0; i < 80; ++i) {
        quadViews(g, i % 40 < 25);
        srxr_test::fakeRenderer().drawCalls = 0;
        applyRoom();
        srxr_test::startCountingAllocations();
        g.frame();
        allocations += srxr_test::stopCountingAllocations();
    }
    EXPECT_EQ(0u, allocations);
    EXPECT_GT(layer->maskStatus().maskedFrames, 15u);
    endGame(g);
}

// ---- layer-state.json ------------------------------------------------------------------------------

TEST_F(FrameHookCentre, UT15_StateIsWrittenOnlyWhenItChangesAndAtSessionEnd)
{
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    for (int i = 0; i < 20; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        layer->pollRigAnchor();
    }
    EXPECT_EQ(1u, m_files->states.size());
    request(*layer);
    for (int i = 0; i < 20; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        layer->pollRigAnchor();
    }
    ASSERT_EQ(2u, m_files->states.size());
    endGame(g);
    ASSERT_EQ(3u, m_files->states.size());
    expectText(m_files->states.back(), "ended", "set", "");
}

TEST_F(FrameHookCentre, UT15_FailingStateWriteCostsOnlyTheMessage)
{
    m_files->failStateWrites = true;
    MaskGame g;
    auto layer = start(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    layer->pollRigAnchor();
    EXPECT_GE(m_files->failedStateWrites, 1);
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    layer->pollRigAnchor();
    EXPECT_EQ(1, m_files->anchorWrites) << "the centre itself is saved";
    m_files->failStateWrites = false;
    endGame(g);
    ASSERT_FALSE(m_files->states.empty());
    EXPECT_EQ("ended", field(m_files->states.back(), "session"));
    if (srxr_test::linesContaining(srxr_test::readLines(goodLog()), "UT-15 the disk is full").empty()) {
        EXPECT_GT(layer->log().droppedLines(), 0u) << "no line, and no dropped line counted";
    }
}

TEST_F(FrameHookCentre, UT15_PassThroughSaysMaskingIsOffAndNeverWritesTheCentre)
{
    srxr::FrameHookSettings settings = centreSettings();
    settings.loadMaskSettings = [] { return maskLoad(srxr::LayerMode::PassThrough); };
    MaskGame g;
    auto layer = start(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    expectCentre(*layer, "off");
    EXPECT_EQ("Masking is set to off.", field(lastState(*layer), "reason"));
    request(*layer);
    for (int i = 0; i < 5; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectGamesFrameWentDown(g);
        layer->pollRigAnchor();
    }
    EXPECT_EQ(1u, m_files->states.size());
    endGame(g);
    ASSERT_EQ(2u, m_files->states.size());
    expectText(m_files->states.back(), "ended", "off", "Masking is set to off.");
    EXPECT_EQ(0, m_files->anchorWrites);
    EXPECT_EQ(0u, fakeSpacesMade(XR_REFERENCE_SPACE_TYPE_STAGE));
}

TEST_F(FrameHookCentre, UT15_PassThroughInstanceDestroyedWithItsSessionSaysEnded)
{
    srxr::FrameHookSettings settings = centreSettings();
    settings.loadMaskSettings = [] { return maskLoad(srxr::LayerMode::PassThrough); };
    MaskGame g;
    auto layer = start(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(frame(g));
    expectCentre(*layer, "off");
    ASSERT_EQ(XR_SUCCESS, g.destroyInstance(g.instance));
    ASSERT_EQ(2u, m_files->states.size());
    expectText(m_files->states.back(), "ended", "off", "Masking is set to off.");
    EXPECT_EQ(0, m_files->anchorWrites);
}

TEST_F(FrameHookCentre, UT15_ModeMaskWithoutARendererSaysWhyThereAreNoMasks)
{
    saveCentreAt(kSeated.place);
    srxr::FrameHookSettings settings = centreSettings();
    settings.makeMaskRenderer = nullptr;
    MaskGame g;
    auto layer = start(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    expectCentre(*layer, "off");
    const std::string reason = field(lastState(*layer), "reason");
    EXPECT_EQ(0u, reason.find("Masking can't start in this game: ")) << reason;
    EXPECT_EQ('.', reason.back()) << reason;
    for (int i = 0; i < 5; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectGamesFrameWentDown(g);
        layer->pollRigAnchor();
    }
    EXPECT_EQ(1u, m_files->states.size());
    endGame(g);
    ASSERT_EQ(2u, m_files->states.size());
    expectText(m_files->states.back(), "ended", "off", reason);
    EXPECT_EQ(0, m_files->anchorWrites);
}

TEST_F(FrameHookCentre, UT15_WriterThreadSavesAndWithoutOneTheCentreIsWrittenAtTheEnd)
{
    for (const bool canPin : {true, false}) {
        SCOPED_TRACE(canPin ? "with the thread" : "the DLL can't be kept loaded");
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        m_files->anchor.reset();
        m_files->anchorWrites = 0;
        srxr::FrameHookSettings settings = centreSettings();
        settings.rigAnchorThread = true;
        if (canPin) {
            settings.pinModule = []() noexcept { return true; };
        } else {
            settings.pinModule = []() noexcept { return false; };
        }
        MaskGame g;
        auto layer = start(g, settings);
        ASSERT_FALSE(HasFatalFailure());
        ASSERT_NO_FATAL_FAILURE(frame(g));
        request(*layer);
        ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
        const auto written = [&] {
            std::lock_guard<std::mutex> lock(m_files->mutex);
            return m_files->anchorWrites;
        };
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(canPin ? 10000 : 50);
        while (written() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        EXPECT_EQ(canPin ? 1 : 0, written());
        endGame(g);
        EXPECT_EQ(1, m_files->anchorWrites);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

// ---- The headset menu in the hooks -------------------------------------------------------------------

namespace
{
constexpr srxr::panel::PanelProcess kLauncher{100, 1000};
constexpr srxr::panel::PanelProcess kGameProcess{300, 3000};
}  // namespace

class FrameHookMenu : public FrameHookCentre
{
protected:
    void SetUp() override
    {
        FrameHookCentre::SetUp();
        m_script.swapchain = fakeHandle<XrSwapchain>(0x8001);
        srxr::panel::PanelError error;
        ASSERT_TRUE(m_writer.start(error)) << error.text;
    }

    srxr::FrameHookSettings menuSettings(srxr::LayerMode mode = srxr::LayerMode::Mask)
    {
        srxr::FrameHookSettings s = centreSettings();
        s.loadMaskSettings = [mode] { return maskLoad(mode); };
        s.makePanelShareOs = [this](srxr::panel::PanelError&) { return std::make_unique<panel_test::FakeShareOs>(m_world, kGameProcess); };
        s.makePanelPicture = [this] { return std::make_unique<panel_test::FakePicture>(m_script); };
        return s;
    }

    void publish(bool open)
    {
        m_content.open = open;
        ++m_content.pictureNumber;
        srxr::panel::PanelError error;
        ASSERT_TRUE(m_writer.publish(m_content, error)) << error.text;
    }

    // The last frame the runtime got: the game's layer, masked or not, with the menu on top or not.
    void expectSent(const MaskGame& g, bool masked, bool menu)
    {
        const srxr_test::FakeNext& f = fakeNext();
        EXPECT_TRUE(g.gameStructsUnchanged());
        ASSERT_TRUE(f.endHadProjection);
        EXPECT_EQ(masked ? XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND : XR_ENVIRONMENT_BLEND_MODE_OPAQUE, f.endInfoCopy.environmentBlendMode);
        EXPECT_EQ(masked ? g.gameFlags | kMaskFlags : g.gameFlags, f.endProjectionCopy.layerFlags);
        EXPECT_EQ(g.space, f.endProjectionCopy.space);
        EXPECT_EQ(g.endInfo.displayTime, f.endInfoCopy.displayTime);
        EXPECT_EQ(menu ? 1u : 0u, f.endQuadCount);
        EXPECT_EQ(menu ? 2u : 1u, f.endInfoCopy.layerCount);
        if (!menu) return;
        EXPECT_TRUE(f.endQuadLast) << "on top of the game's picture";
        EXPECT_EQ(m_script.swapchain, f.endQuadCopy.subImage.swapchain);
        EXPECT_EQ(g.space, f.endQuadCopy.space);
    }
    // The menu's middle: in front of where the head was in the room, and lower.
    void expectMenuInFrontOf(const Place& headInRoom)
    {
        const XrVector3f& p = fakeNext().endQuadCopy.pose.position;
        const Place want = seenFrom(m_game, outOf(headInRoom, {0, 0, -m_content.belowEyeM, -m_content.distanceM}));
        EXPECT_NEAR(want.x, p.x, 1e-4);
        EXPECT_NEAR(want.y, p.y, 1e-4);
        EXPECT_NEAR(want.z, p.z, 1e-4);
    }

    // A game with masks at a restored centre, a few frames in.
    std::unique_ptr<Layer> maskedGame(MaskGame& g, const srxr::FrameHookSettings& settings)
    {
        saveCentreAt(kSeated.place);
        auto layer = start(g, settings);
        if (HasFatalFailure()) return layer;
        frame(g);
        framesAt(g, 2, kSeated.place);
        return layer;
    }

    panel_test::ShareWorld m_world;
    panel_test::PictureScript m_script;
    panel_test::FakeShareOs m_launcherOs{m_world, kLauncher};
    srxr::panel::PanelShareWriter m_writer{m_launcherOs};
    srxr::panel::PanelContent m_content = panel_test::goodContent();
};

TEST_F(FrameHookMenu, UT15_MenuIsAddedToTheMaskedFrameWhileItIsOpen)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    expectSent(g, true, false);
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
    expectSent(g, true, true);
    expectMenuInFrontOf(kSeated.place);
    EXPECT_EQ(g.space, fakeNext().locateViewSpaceBase);
    EXPECT_EQ(g.endInfo.displayTime, fakeNext().locateViewSpaceTime);

    // It stays there while the head moves.
    m_person = kLeaning;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    expectSent(g, true, true);
    expectMenuInFrontOf(kSeated.place);

    publish(false);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectSent(g, true, false);
    EXPECT_EQ(4u, layer->panelStats().framesShown);
    endGame(g);
    EXPECT_EQ(1, m_script.endsWithSession);
    EXPECT_EQ(0u, fakeSpacesAlive(XR_REFERENCE_SPACE_TYPE_VIEW));
    EXPECT_EQ(0, fakeNext().badSpaceDestroys);
    EXPECT_EQ(0, fakeNext().spacesDestroyedLate);
    EXPECT_EQ(1, srxr_test::fakeRenderer().startCalls);
}

TEST_F(FrameHookMenu, UT15_MenuShowsInPassThrough)
{
    MaskGame g;
    auto layer = start(g, menuSettings(srxr::LayerMode::PassThrough));
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    for (int i = 0; i < 3; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectSent(g, false, true);
    }
    expectMenuInFrontOf(kSeated.place);
    EXPECT_EQ(0, srxr_test::fakeRenderer().made);
    publish(false);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    expectGamesFrameWentDown(g);
    endGame(g);
}

TEST_F(FrameHookMenu, UT15_MenuShowsWhileTheMasksWaitForTheKey)
{
    MaskGame g;
    m_files->anchor = "damaged";
    auto layer = start(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    for (int i = 0; i < 3; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectSent(g, false, true);
    }
    request(*layer);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectSent(g, true, true);
    endGame(g);
}

TEST_F(FrameHookMenu, UT15_ModeOffHasNoMenu)
{
    auto layer = makeActiveLayer(menuSettings(srxr::LayerMode::Off));
    MaskGame g;
    ASSERT_EQ(XR_SUCCESS, negotiate(&g.request));
    const XrInstanceCreateInfo game = gameCreateInfo();
    ASSERT_EQ(XR_SUCCESS, g.request.createApiLayerInstance(&game, &g.chain.createInfo, &g.instance));
    for (const char* name : {"xrCreateSession", "xrDestroySession", "xrEndFrame", "xrPollEvent", "xrCreateReferenceSpace"}) {
        EXPECT_TRUE(lookup(g.request, g.instance, name) == fakeFunction(name)) << name;
    }
    EXPECT_FALSE(layer->panelStats().on);
}

TEST_F(FrameHookMenu, UT15_FrameRefusedForTheMenuGoesDownMaskedWithoutIt)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    fakeNext().refuseQuadResult = XR_ERROR_VALIDATION_FAILURE;
    int before = fakeNext().endCalls;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
    EXPECT_EQ(before + 2, fakeNext().endCalls);
    expectSent(g, true, false);
    EXPECT_FALSE(layer->panelStats().on);
    before = fakeNext().endCalls;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 4, kSeated.place));
    EXPECT_EQ(before + 4, fakeNext().endCalls) << "the menu stays off for the session";
    expectSent(g, true, false);
    EXPECT_EQ(Layer::MaskState::On, layer->maskStatus().state);
    endGame(g);
    EXPECT_EQ(0u, fallbackLines(srxr_test::readLines(goodLog()), ""));
}

TEST_F(FrameHookMenu, UT15_FrameRefusedForTheMaskKeepsTheMenu)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    fakeNext().refuseAlphaBlendResult = XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED;
    const int before = fakeNext().endCalls;
    ASSERT_NO_FATAL_FAILURE(frame(g));
    EXPECT_EQ(before + 3, fakeNext().endCalls) << "with both, without the menu, then the game's own";
    expectGamesFrameWentDown(g);
    EXPECT_EQ(Layer::MaskState::FellBack, layer->maskStatus().state);
    EXPECT_TRUE(layer->panelStats().on);
    for (int i = 0; i < 3; ++i) {
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectSent(g, false, true);
    }
    endGame(g);
}

TEST_F(FrameHookMenu, UT15_NoRoomForTheMenuLeavesTheMaskedFrame)
{
    fakeNext().maxLayerCount = 1;
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    const int before = fakeNext().endCalls;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    EXPECT_EQ(before + 3, fakeNext().endCalls);
    expectSent(g, true, false);
    endGame(g);
    expectFramePathLineOnce(srxr_test::linesContaining(srxr_test::readLines(goodLog()), "Headset menu left out: ").size(), layer->log().droppedLines(),
        "Headset menu left out");
}

TEST_F(FrameHookMenu, UT15_WithoutAViewSpaceThereIsNoMenuButTheMasksGoOn)
{
    fakeNext().createViewResult = XR_ERROR_RUNTIME_FAILURE;
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    expectSent(g, true, false);
    EXPECT_FALSE(layer->panelStats().shown);
    endGame(g);
    EXPECT_EQ(0, fakeNext().badSpaceDestroys);
}

TEST_F(FrameHookMenu, UT15_WithoutAHeadPoseTheMenuWaits)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    fakeNext().headFlags = 0;
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    expectSent(g, true, false);
    fakeNext().headFlags = srxr_test::kFakeLocated;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
    expectSent(g, true, true);
    expectMenuInFrontOf(kSeated.place);
    endGame(g);
}

TEST_F(FrameHookMenu, UT15_RecentrePlacesTheOpenMenuAgain)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    m_person = kLeaning;
    ASSERT_NO_FATAL_FAILURE(announce(g, xrPose(seenFrom(m_game, kGameMoved)), fakeNext().nextDisplayTime + fakeNext().displayPeriod));
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
    expectMenuInFrontOf(kSeated.place);
    m_game = kGameMoved;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    expectSent(g, true, true);
    expectMenuInFrontOf(kLeaning.place);
    endGame(g);
}

TEST_F(FrameHookMenu, UT15_ExceptionFromTheNextLayerStaysInsideAndTheMenuGoesOn)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 1, kSeated.place));
    fakeNext().throwOnQuad = true;
    const uint64_t caught = layer->caughtExceptions();
    applyRoom();
    EXPECT_NO_THROW(g.frame());
    EXPECT_TRUE(XR_FAILED(g.endResult));
    EXPECT_EQ(caught + 1, layer->caughtExceptions());
    fakeNext().throwOnQuad = false;
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 3, kSeated.place));
    expectSent(g, true, true);
    endGame(g);
}

TEST_F(FrameHookMenu, UT15_InstanceDestroyedWithItsSessionTouchesNoDeadHandle)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    const int destroys = fakeNext().destroySpaceCalls;
    ASSERT_EQ(XR_SUCCESS, g.destroyInstance(g.instance));
    EXPECT_EQ(destroys, fakeNext().destroySpaceCalls) << "the spaces went with the instance";
    EXPECT_EQ(0, m_script.endsWithSession);
    EXPECT_GE(m_script.endsWithoutSession, 1);
    EXPECT_FALSE(layer->panelStats().shown);
    ASSERT_FALSE(m_files->states.empty());
    EXPECT_EQ("ended", field(m_files->states.back(), "session"));

    // The next instance runs as usual.
    srxr_test::resetFakeNext();
    srxr_test::resetFakeRenderer();
    MaskGame next;
    applyRoom();
    ASSERT_NO_FATAL_FAILURE(startInstance(next));
    ASSERT_NO_FATAL_FAILURE(startSession(next));
    ASSERT_NO_FATAL_FAILURE(frame(next));
    ASSERT_NO_FATAL_FAILURE(framesAt(next, 2, kSeated.place));
    expectSent(next, true, true);
    endGame(next);
}

TEST_F(FrameHookMenu, UT15_FramesWithTheCentreAndTheMenuDontAllocate)
{
    MaskGame g;
    auto layer = maskedGame(g, menuSettings());
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    publish(false);
    ASSERT_NO_FATAL_FAILURE(framesAt(g, 2, kSeated.place));
    uint64_t allocations = 0;
    int failures = 0;
    for (int i = 0; i < 40; ++i) {
        if (i % 10 == 0) publish(i % 20 == 0);
        if (i == 12) request(*layer);
        if (i == 15) {
            ASSERT_NO_FATAL_FAILURE(announce(g, xrPose(seenFrom(m_game, kGameMoved)), fakeNext().nextDisplayTime));
            m_game = kGameMoved;
        }
        fakeNext().stageFlags = i >= 25 && i < 28 ? 0 : srxr_test::kFakeLocated;
        srxr_test::fakeRenderer().drawCalls = 0;
        applyRoom();
        srxr_test::startCountingAllocations();
        failures += g.frame();
        allocations += srxr_test::stopCountingAllocations();
    }
    EXPECT_EQ(0, failures);
    EXPECT_EQ(0u, allocations);
    EXPECT_EQ(1u, layer->maskStatus().recenters);
    EXPECT_EQ(1u, layer->maskStatus().spaceChanges);
    EXPECT_GT(layer->panelStats().framesShown, 15u);
    endGame(g);
}

// ---- rig.json is looked at more often while the menu is shown ----------------------------------------

class FrameHookMenuCheck : public FrameHookMenu
{
protected:
    srxr::FrameHookSettings checkSettings(uint32_t liveReloadMs, uint32_t menuMs = 100)
    {
        srxr::FrameHookSettings s = menuSettings();
        s.loadMaskSettings = [liveReloadMs] {
            srxr::MaskSettingsLoad load = maskLoad(srxr::LayerMode::Mask);
            load.settings.liveReloadMs = liveReloadMs;
            return load;
        };
        s.menuRigCheckMs = menuMs;
        return s;
    }
};

TEST_F(FrameHookMenuCheck, UT15_RigJsonIsCheckedMoreOftenOnlyWhileTheMenuIsShown)
{
    MaskGame g;
    auto layer = maskedGame(g, checkSettings(250));
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(250u, layer->maskStatus().rigCheckMs);
    publish(false);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    EXPECT_EQ(250u, layer->maskStatus().rigCheckMs) << "announced, closed";
    for (int i = 0; i < 2; ++i) {
        publish(true);
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectSent(g, true, true);
        EXPECT_EQ(100u, layer->maskStatus().rigCheckMs);
        ASSERT_NO_FATAL_FAILURE(frame(g));
        EXPECT_EQ(100u, layer->maskStatus().rigCheckMs);
        publish(false);
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectSent(g, true, false);
        EXPECT_EQ(250u, layer->maskStatus().rigCheckMs);
    }
    publish(true);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    EXPECT_EQ(100u, layer->maskStatus().rigCheckMs);
    m_world.kill(kLauncher);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    EXPECT_EQ(250u, layer->maskStatus().rigCheckMs) << "the launcher crashed";
    endGame(g);
}

TEST_F(FrameHookMenuCheck, UT15_ASessionThatEndsWithTheMenuShownGoesBackToTheSlowCheck)
{
    MaskGame g;
    auto layer = maskedGame(g, checkSettings(250));
    ASSERT_FALSE(HasFatalFailure());
    publish(true);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    ASSERT_EQ(100u, layer->maskStatus().rigCheckMs);
    for (XrSwapchain& s : g.swapchains) {
        EXPECT_EQ(XR_SUCCESS, g.destroySwapchain(s));
        s = XR_NULL_HANDLE;
    }
    ASSERT_EQ(XR_SUCCESS, g.destroySession(g.session));
    g.session = XR_NULL_HANDLE;
    EXPECT_EQ(250u, layer->maskStatus().rigCheckMs);
    endGame(g);
}

TEST_F(FrameHookMenuCheck, UT15_TheMenuNeverMakesTheCheckSlowerOrTurnsItOn)
{
    struct Case {
        uint32_t live, menu, closed, shown;
    };
    const Case cases[] = {{50, 100, 50, 50}, {0, 100, 0, 0}, {250, 0, 250, 250}, {100, 100, 100, 100}};
    for (const Case& c : cases) {
        SCOPED_TRACE(testing::Message() << "live_reload_ms " << c.live << ", menuRigCheckMs " << c.menu);
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        MaskGame g;
        auto layer = maskedGame(g, checkSettings(c.live, c.menu));
        ASSERT_FALSE(HasFatalFailure());
        EXPECT_EQ(c.closed, layer->maskStatus().rigCheckMs);
        publish(true);
        ASSERT_NO_FATAL_FAILURE(frame(g));
        expectSent(g, true, true);
        EXPECT_EQ(c.shown, layer->maskStatus().rigCheckMs);
        publish(false);
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}

TEST_F(FrameHookMenuCheck, UT15_OpeningTheMenuShortensTheWaitUnderWay)
{
    srxr::FrameHookSettings settings = checkSettings(60000, 20);
    settings.maskWatcherThread = true;
    settings.pinModule = []() noexcept { return true; };
    MaskGame g;
    auto layer = maskedGame(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    std::string moved = hardRig();
    const std::string was = "[0.0, -0.35, -0.5]";
    moved.replace(moved.find(was), was.size(), "[0.1, -0.35, -0.5]");
    m_rig->write(moved, ++m_stamp);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(0u, layer->maskStatus().rigReloads) << "the next check is a minute away";
    publish(true);
    ASSERT_NO_FATAL_FAILURE(frame(g));
    expectSent(g, true, true);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (layer->maskStatus().rigReloads == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    EXPECT_EQ(1u, layer->maskStatus().rigReloads);
    endGame(g);
}

// ---- The thread the menu's picture may be copied on ---------------------------------------------------

namespace
{
PFN_xrEndFrame g_hookedEndFrame = nullptr;

// A game that ends its frames on another thread than it draws on.
XRAPI_ATTR XrResult XRAPI_CALL endFrameOnAnotherThread(XrSession session, const XrFrameEndInfo* info)
{
    XrResult result = XR_ERROR_RUNTIME_FAILURE;
    std::thread([&] { result = g_hookedEndFrame(session, info); }).join();
    return result;
}
constexpr const char* kSameThread = "Headset menu thread check: same thread";
constexpr const char* kOtherThread = "Headset menu thread check: other thread";
constexpr const char* kUnknownThread = "Headset menu thread check: unknown";
}  // namespace

class FrameHookMenuThread : public FrameHookMenu, public ::testing::WithParamInterface<srxr::LayerMode>
{
protected:
    bool masks() const { return GetParam() == srxr::LayerMode::Mask; }
    // The game, a frame in so that the masks are on (mode mask).
    std::unique_ptr<Layer> threadGame(MaskGame& g)
    {
        saveCentreAt(kSeated.place);
        return start(g, menuSettings(GetParam()));
    }
    void sentFrames(MaskGame& g, int count, bool masked, bool menu)
    {
        for (int i = 0; i < count; ++i) {
            SCOPED_TRACE(testing::Message() << "frame " << i);
            ASSERT_NO_FATAL_FAILURE(frame(g));
            ASSERT_NO_FATAL_FAILURE(expectSent(g, masked, menu));
        }
    }
    void expectLine(const Layer& layer, const char* text, bool there)
    {
        const size_t count = srxr_test::linesContaining(srxr_test::readLines(goodLog()), text).size();
        if (there) {
            expectFramePathLineOnce(count, layer.log().droppedLines(), text);
        } else {
            EXPECT_EQ(0u, count) << text;
        }
    }
};

INSTANTIATE_TEST_SUITE_P(Modes, FrameHookMenuThread, ::testing::Values(srxr::LayerMode::Mask, srxr::LayerMode::PassThrough),
    [](const auto& info) { return info.param == srxr::LayerMode::Mask ? "Mask" : "PassThrough"; });

TEST_P(FrameHookMenuThread, UT15_SameThreadShowsTheMenu)
{
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
    publish(true);
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 10, masks(), true));
    endGame(g);
    expectLine(*layer, kSameThread, true);
    expectLine(*layer, kOtherThread, false);
    expectLine(*layer, kUnknownThread, false);
}

TEST_P(FrameHookMenuThread, UT15_AnotherThreadFromTheStartMeansNoMenuAndNoPictureWork)
{
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    g_hookedEndFrame = g.endFrame;
    g.endFrame = &endFrameOnAnotherThread;
    publish(true);
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 10, masks(), false));
    EXPECT_EQ(0, m_script.prepares);
    EXPECT_EQ(0, m_script.copies);
    EXPECT_EQ(0u, layer->panelStats().framesShown);
    EXPECT_FALSE(layer->panelStats().on);
    endGame(g);
    expectLine(*layer, kOtherThread, true);
    expectLine(*layer, kSameThread, false);
    expectLine(*layer, "Headset menu off for this session: the game ends its frames on another thread than it draws on", true);
}

TEST_P(FrameHookMenuThread, UT15_AnotherThreadLaterTakesTheMenuAway)
{
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
    publish(true);
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 3, masks(), true));
    const int copies = m_script.copies;
    const int prepares = m_script.prepares;
    const PFN_xrEndFrame own = g.endFrame;
    g_hookedEndFrame = own;
    g.endFrame = &endFrameOnAnotherThread;
    publish(true);  // a new picture, which must not be copied there
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 3, masks(), false));
    g.endFrame = own;
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 3, masks(), false));  // off for the session
    EXPECT_EQ(copies, m_script.copies);
    EXPECT_EQ(prepares, m_script.prepares);
    endGame(g);
    expectLine(*layer, kSameThread, true);
    expectLine(*layer, kOtherThread, true);
}

TEST_P(FrameHookMenuThread, UT15_NoReleaseSeenStillShowsTheMenu)
{
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    g.release = reinterpret_cast<PFN_xrReleaseSwapchainImage>(fakeFunction("xrReleaseSwapchainImage"));  // past the layer
    publish(true);
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 5, false, true));
    endGame(g);
    expectLine(*layer, kUnknownThread, true);
    expectLine(*layer, kSameThread, false);
    expectLine(*layer, kOtherThread, false);
}

// ---- What the launcher is told about the menu ----------------------------------------------------------

class FrameHookMenuTold : public FrameHookMenuThread
{
protected:
    std::string centre() const { return masks() ? "restored" : "off"; }
    void expectMenu(const std::string& text, const std::string& session, const std::string& menu, const std::string& reasonStart = "", const std::string& reasonPart = "")
    {
        expectText(text, session, centre(), masks() ? "" : "Masking is set to off.");
        const std::string reason = field(text, "menu_reason");
        EXPECT_EQ(menu, field(text, "menu")) << text;
        EXPECT_EQ(0u, reason.find(reasonStart)) << reason;
        EXPECT_NE(std::string::npos, reason.find(reasonPart)) << reason;
        if (menu == "off") EXPECT_EQ('.', reason.empty() ? ' ' : reason.back()) << "a full sentence: " << reason;
    }
    void moreFrames(Layer& layer, MaskGame& g, int count, bool menu)
    {
        for (int i = 0; i < count; ++i) {
            ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, masks(), menu));
            layer.pollRigAnchor();
        }
    }
    void endSession(MaskGame& g)
    {
        for (XrSwapchain& s : g.swapchains) {
            EXPECT_EQ(XR_SUCCESS, g.destroySwapchain(s));
            s = XR_NULL_HANDLE;
        }
        ASSERT_EQ(XR_SUCCESS, g.destroySession(g.session));
        g.session = XR_NULL_HANDLE;
    }
    // The menu goes off while the session runs: one write, kept to the end, and the next session has it again.
    void offLaterThenOnAgain(const std::function<void(MaskGame&)>& goOff, const std::function<void(MaskGame&)>& undo, const std::string& reasonPart)
    {
        MaskGame g;
        auto layer = threadGame(g);
        ASSERT_FALSE(HasFatalFailure());
        layer->pollRigAnchor();
        ASSERT_EQ(1u, m_files->states.size());
        expectMenu(m_files->states.back(), "running", "on");
        ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
        publish(true);
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 3, true));
        EXPECT_EQ(1u, m_files->states.size());

        const char* const kStart = "The headset menu is off in this game: ";
        goOff(g);
        publish(true);
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 2, false));
        ASSERT_EQ(2u, m_files->states.size());
        expectMenu(m_files->states.back(), "running", "off", kStart, reasonPart);
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 20, false));
        EXPECT_EQ(2u, m_files->states.size()) << "said once";
        ASSERT_NO_FATAL_FAILURE(endSession(g));
        ASSERT_EQ(3u, m_files->states.size());
        expectMenu(m_files->states.back(), "ended", "off", kStart, reasonPart);

        undo(g);
        fakeNext().createSwapchainCalls = 0;  // the same handles again
        ASSERT_NO_FATAL_FAILURE(startSession(g));
        layer->pollRigAnchor();
        ASSERT_EQ(4u, m_files->states.size());
        expectMenu(m_files->states.back(), "running", "on");
        ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, true));
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 3, true));
        EXPECT_EQ(4u, m_files->states.size());
        endGame(g);
        ASSERT_EQ(5u, m_files->states.size());
        expectMenu(m_files->states.back(), "ended", "on");
    }
};

INSTANTIATE_TEST_SUITE_P(Modes, FrameHookMenuTold, ::testing::Values(srxr::LayerMode::Mask, srxr::LayerMode::PassThrough),
    [](const auto& info) { return info.param == srxr::LayerMode::Mask ? "Mask" : "PassThrough"; });

TEST_P(FrameHookMenuTold, UT15_OnFromTheFirstWriteWhateverTheMenuDoes)
{
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    layer->pollRigAnchor();
    ASSERT_EQ(1u, m_files->states.size());
    expectMenu(m_files->states.back(), "running", "on");
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
    for (int i = 0; i < 3; ++i) {
        publish(true);
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 2, true));
        fakeNext().headFlags = 0;  // an open menu stays where it is
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 2, true));
        fakeNext().headFlags = srxr_test::kFakeLocated;
        publish(false);
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 2, false));
    }
    publish(true);
    ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 1, true));
    m_world.kill(kLauncher);
    ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 5, false));
    EXPECT_EQ(1u, m_files->states.size()) << "a closed menu is not one that can't be shown";
    endGame(g);
    ASSERT_EQ(2u, m_files->states.size());
    expectMenu(m_files->states.back(), "ended", "on");
}

TEST_P(FrameHookMenuTold, UT15_NoRoomInAFrameIsNotOff)
{
    fakeNext().maxLayerCount = 1;
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
    publish(true);
    ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 10, false));
    EXPECT_EQ(1u, m_files->states.size());
    expectMenu(lastState(*layer), "running", "on");
    endGame(g);
}

TEST_P(FrameHookMenuTold, UT15_AMenuThatCantStartIsOffFromTheFirstWrite)
{
    struct Case {
        const char* name;
        std::function<void(srxr::FrameHookSettings&)> arrange;
        const char* reasonPart;
    };
    const Case cases[] = {
        {"no VIEW space", [](srxr::FrameHookSettings&) { fakeNext().createViewResult = XR_ERROR_RUNTIME_FAILURE; }, "VIEW"},
        {"no layer limit", [](srxr::FrameHookSettings&) { fakeNext().systemPropertiesResult = XR_ERROR_RUNTIME_FAILURE; }, ""},
        {"a layer limit of 0", [](srxr::FrameHookSettings&) { fakeNext().maxLayerCount = 0; }, ""},
        {"a build without a menu", [](srxr::FrameHookSettings& s) { s.makePanelShareOs = nullptr; }, ""},
        {"no shared picture on this machine",
            [](srxr::FrameHookSettings& s) {
                s.makePanelShareOs = [](srxr::panel::PanelError& error) -> std::unique_ptr<srxr::panel::PanelShareOs> {
                    error.set("UT-15 no \"sharing\" here");
                    return nullptr;
                };
            },
            "UT-15 no "},
    };
    publish(true);
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        m_files->states.clear();
        saveCentreAt(kSeated.place);
        srxr::FrameHookSettings settings = menuSettings(GetParam());
        c.arrange(settings);
        MaskGame g;
        auto layer = start(g, settings);
        ASSERT_FALSE(HasFatalFailure());
        layer->pollRigAnchor();
        const auto expectOff = [&](const std::string& text, const char* session) {
            if (text.find("\\\"") != std::string::npos) {  // field() stops at a quote; the text itself is what counts
                EXPECT_NE(std::string::npos, text.find("\"menu\": \"off\", \"menu_reason\": \"The headset menu can't start in this game: UT-15 no \\\"sharing\\\" here.\", ")) << text;
                EXPECT_EQ(session, field(text, "session"));
            } else {
                expectMenu(text, session, "off", "The headset menu can't start in this game: ", c.reasonPart);
            }
        };
        ASSERT_EQ(1u, m_files->states.size());
        expectOff(m_files->states.back(), "running");
        ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
        ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 10, false));
        EXPECT_EQ(1u, m_files->states.size());
        endGame(g);
        ASSERT_EQ(2u, m_files->states.size());
        expectOff(m_files->states.back(), "ended");
        srxr::setActiveLayerForTesting(nullptr);
    }
}

TEST_P(FrameHookMenuTold, UT15_ARefusedMenuIsSaidOnceAndTheNextSessionHasItAgain)
{
    offLaterThenOnAgain([](MaskGame&) { fakeNext().refuseQuadResult = XR_ERROR_VALIDATION_FAILURE; },
        [](MaskGame&) { fakeNext().refuseQuadResult = XR_SUCCESS; }, "");
}

TEST_P(FrameHookMenuTold, UT15_TheWrongThreadIsSaidOnceAndTheNextSessionHasItAgain)
{
    PFN_xrEndFrame own = nullptr;
    offLaterThenOnAgain(
        [&](MaskGame& g) {
            own = g.endFrame;
            g_hookedEndFrame = own;
            g.endFrame = &endFrameOnAnotherThread;
        },
        [&](MaskGame& g) { g.endFrame = own; }, "another thread than it draws on");
}

TEST_P(FrameHookMenuTold, UT15_SayingThatTheMenuIsOffDoesNotAllocate)
{
    MaskGame g;
    auto layer = threadGame(g);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_NO_FATAL_FAILURE(sentFrames(g, 1, false, false));
    publish(true);
    ASSERT_NO_FATAL_FAILURE(moreFrames(*layer, g, 3, true));
    fakeNext().refuseQuadResult = XR_ERROR_VALIDATION_FAILURE;
    uint64_t allocations = 0;
    for (int i = 0; i < 5; ++i) {
        srxr_test::fakeRenderer().drawCalls = 0;
        applyRoom();
        srxr_test::startCountingAllocations();
        g.frame();
        allocations += srxr_test::stopCountingAllocations();
    }
    EXPECT_EQ(0u, allocations);
    expectMenu(lastState(*layer), "running", "off", "The headset menu is off in this game: ");
    endGame(g);
}

// ---- A runtime that ends the frame it refuses -----------------------------------------------------------

TEST_F(FrameHookMenu, UT38_ARefusalThatEndsTheFrameCostsThatFrameOnly)
{
    struct Case {
        const char* name;
        XrResult quad, alpha;
        bool menu;
    };
    const Case cases[] = {
        {"the menu refused", XR_ERROR_LAYER_INVALID, XR_SUCCESS, true},
        {"the mask refused", XR_SUCCESS, XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED, false},
        {"both refused", XR_ERROR_LAYER_INVALID, XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED, true},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        srxr_test::resetFakeNext();
        srxr_test::resetFakeRenderer();
        publish(false);
        MaskGame g;
        auto layer = maskedGame(g, menuSettings());
        ASSERT_FALSE(HasFatalFailure());
        publish(c.menu);
        fakeNext().refusalEndsFrame = true;
        fakeNext().refuseQuadResult = c.quad;
        fakeNext().refuseAlphaBlendResult = c.alpha;
        applyRoom();
        g.frame();
        EXPECT_EQ(c.menu ? c.quad : c.alpha, g.endResult) << "the first error, not the second try's";
        if (c.menu) EXPECT_FALSE(layer->panelStats().on);
        EXPECT_EQ(c.menu || c.alpha == XR_SUCCESS ? Layer::MaskState::On : Layer::MaskState::FellBack, layer->maskStatus().state)
            << "a refused menu isn't blamed on the mask";

        // With both refused, the mask may only be found out in the frame after.
        if (c.menu && c.alpha != XR_SUCCESS) g.frame();
        for (int i = 0; i < 10; ++i) {
            const int before = fakeNext().endCalls;
            applyRoom();
            EXPECT_EQ(0, g.frame()) << "frame " << i;
            EXPECT_EQ(before + 1, fakeNext().endCalls);
            expectSent(g, c.alpha == XR_SUCCESS, false);
        }
        endGame(g);
        srxr::setActiveLayerForTesting(nullptr);
    }
}
