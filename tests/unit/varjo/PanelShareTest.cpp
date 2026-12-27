// UT-38 HeadsetPanel, the shared block (IF-12, SR-19, SR-11): what the launcher writes and
// what the layer makes of it. Written from PanelShare.h: a block is used only when every
// number in it is allowed, a half-written one never, the layer never waits, and it looks
// for a missing launcher only at the interval.

#include <gtest/gtest.h>

#include "HeadsetPanelTestSupport.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <limits>
#include <thread>

namespace
{
using namespace srxr::panel;
using namespace panel_test;

constexpr PanelProcess kLauncher{100, 0x0000000500000006ull};
constexpr PanelProcess kSecondLauncher{200, 77};
constexpr PanelProcess kGame{300, 88};
constexpr int64_t kSecond = 1000000000;
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

uint32_t bitsOf(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

struct ContentCase {
    const char* what;
    std::function<void(PanelContent&)> change;
};

const ContentCase kRefused[] = {
    {"width below", [](PanelContent& c) { c.widthPixels = kPanelMinPixels - 1; }},
    {"width above", [](PanelContent& c) { c.widthPixels = kPanelMaxPixels + 1; }},
    {"width 0", [](PanelContent& c) { c.widthPixels = 0; }},
    {"height below", [](PanelContent& c) { c.heightPixels = kPanelMinPixels - 1; }},
    {"height above", [](PanelContent& c) { c.heightPixels = 0xFFFFFFFFu; }},
    {"format 0", [](PanelContent& c) { c.format = 0; }},
    {"a float format", [](PanelContent& c) { c.format = 10; }},
    {"distance below", [](PanelContent& c) { c.distanceM = 0.29f; }},
    {"distance above", [](PanelContent& c) { c.distanceM = 5.01f; }},
    {"distance not a number", [](PanelContent& c) { c.distanceM = kNan; }},
    {"distance infinite", [](PanelContent& c) { c.distanceM = kInf; }},
    {"too far above the eyes", [](PanelContent& c) { c.belowEyeM = -1.01f; }},
    {"too far below the eyes", [](PanelContent& c) { c.belowEyeM = 1.01f; }},
    {"below eye not a number", [](PanelContent& c) { c.belowEyeM = kNan; }},
    {"size below", [](PanelContent& c) { c.widthM = 0.09f; }},
    {"size above", [](PanelContent& c) { c.widthM = 3.01f; }},
    {"size not a number", [](PanelContent& c) { c.widthM = kNan; }},
    {"size negative infinite", [](PanelContent& c) { c.widthM = -kInf; }},
    {"open without a texture", [](PanelContent& c) { c.open = true, c.textureId = 0; }},
    {"open without a picture", [](PanelContent& c) { c.open = true, c.pictureNumber = 0; }},
};

const ContentCase kAllowed[] = {
    {"good", [](PanelContent&) {}},
    {"open", [](PanelContent& c) { c.open = true; }},
    {"closed, nothing drawn yet", [](PanelContent& c) { c.textureId = 0, c.pictureNumber = 0; }},
    {"smallest", [](PanelContent& c) { c.widthPixels = c.heightPixels = 256; }},
    {"largest", [](PanelContent& c) { c.widthPixels = c.heightPixels = 2048; }},
    {"nearest", [](PanelContent& c) { c.distanceM = 0.3f; }},
    {"farthest", [](PanelContent& c) { c.distanceM = 5.0f; }},
    {"highest", [](PanelContent& c) { c.belowEyeM = -1.0f; }},
    {"lowest", [](PanelContent& c) { c.belowEyeM = 1.0f; }},
    {"narrowest", [](PanelContent& c) { c.widthM = 0.1f; }},
    {"widest", [](PanelContent& c) { c.widthM = 3.0f; }},
    {"RGBA sRGB", [](PanelContent& c) { c.format = 29; }},
    {"BGRA", [](PanelContent& c) { c.format = 87; }},
    {"BGRA sRGB", [](PanelContent& c) { c.format = 91; }},
    {"adapter not known", [](PanelContent& c) { c.adapterLuid = 0; }},
};

PanelContent openContent()
{
    PanelContent c = goodContent();
    c.open = true;
    return c;
}

class PanelShare : public ::testing::Test
{
protected:
    void publish(const PanelContent& content)
    {
        PanelError error;
        if (!writer.started()) {
            ASSERT_TRUE(writer.start(error)) << error.text;
        }
        ASSERT_TRUE(writer.publish(content, error)) << error.text;
    }

    ShareWorld world;
    FakeShareOs launcherOs{world, kLauncher};
    FakeShareOs gameOs{world, kGame};
    PanelShareWriter writer{launcherOs};
    PanelShareReader reader{gameOs, 0};  // looks at every read; some tests make a slower one
};
}  // namespace

// ---- What may be published ------------------------------------------------------------

TEST_F(PanelShare, UT38_EveryNumberHasLimitsAndTheErrorSaysWhy)
{
    for (const ContentCase& c : kRefused) {
        SCOPED_TRACE(c.what);
        PanelContent content = goodContent();
        c.change(content);
        PanelError error;
        EXPECT_FALSE(checkPanelContent(content, error));
        EXPECT_STRNE("", error.text);
    }
    for (const ContentCase& c : kAllowed) {
        SCOPED_TRACE(c.what);
        PanelContent content = goodContent();
        c.change(content);
        PanelError error;
        EXPECT_TRUE(checkPanelContent(content, error)) << error.text;
    }
}

TEST_F(PanelShare, UT38_WriterRefusesBadValuesAndLeavesTheBlockAsItWas)
{
    publish(openContent());
    const std::vector<uint32_t> before = snapshot(world.block);
    for (const ContentCase& c : kRefused) {
        SCOPED_TRACE(c.what);
        PanelContent content = goodContent();
        c.change(content);
        PanelError error;
        EXPECT_FALSE(writer.publish(content, error));
        EXPECT_STRNE("", error.text);
        EXPECT_EQ(before, snapshot(world.block));
    }
}

TEST_F(PanelShare, UT38_PublishWithoutStartIsRefused)
{
    PanelError error;
    EXPECT_FALSE(writer.started());
    EXPECT_FALSE(writer.publish(goodContent(), error));
    EXPECT_STRNE("", error.text);
    EXPECT_FALSE(world.exists);
}

TEST_F(PanelShare, UT38_StartWithoutSharedMemorySaysWhy)
{
    world.createFails = true;
    PanelError error;
    EXPECT_FALSE(writer.start(error));
    EXPECT_FALSE(writer.started());
    EXPECT_STRNE("", error.text);
}

// ---- From the launcher to the layer -----------------------------------------------------

TEST_F(PanelShare, UT38_EveryFieldArrives)
{
    PanelContent c;
    c.open = true;
    c.textureId = 0xFFFFFFFEu;
    c.pictureNumber = 0x80000001u;
    c.widthPixels = 1234;
    c.heightPixels = 567;
    c.format = kFormatBgra8Srgb;
    c.distanceM = 1.75f;
    c.belowEyeM = -0.35f;
    c.widthM = 0.625f;
    c.adapterLuid = 0x1122334455667788ull;
    publish(c);

    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0)) << reader.error();
    const PanelContent& got = reader.state().content;
    EXPECT_TRUE(got.open);
    EXPECT_EQ(c.textureId, got.textureId);
    EXPECT_EQ(c.pictureNumber, got.pictureNumber);
    EXPECT_EQ(c.widthPixels, got.widthPixels);
    EXPECT_EQ(c.heightPixels, got.heightPixels);
    EXPECT_EQ(c.format, got.format);
    EXPECT_EQ(c.distanceM, got.distanceM);
    EXPECT_EQ(c.belowEyeM, got.belowEyeM);
    EXPECT_EQ(c.widthM, got.widthM);
    EXPECT_EQ(c.adapterLuid, got.adapterLuid);
    EXPECT_TRUE(kLauncher == reader.state().launcher);
}

TEST_F(PanelShare, UT38_BlockLayoutIsVersionOne)
{
    // Another build of the launcher or the layer relies on this layout.
    publish(openContent());
    const PanelShareBlock& b = world.block;
    EXPECT_EQ(0, std::memcmp(&b.magic, "SRXP", 4));
    EXPECT_EQ(1u, b.version.load());
    EXPECT_EQ(80u, b.size.load());
    EXPECT_EQ(0u, b.sequence.load() % 2);
    EXPECT_EQ(100u, b.launcherPid.load());
    EXPECT_EQ(6u, b.launcherStartLow.load());
    EXPECT_EQ(5u, b.launcherStartHigh.load());
    EXPECT_EQ(0u, b.reserved.load());
    EXPECT_EQ(1u, b.flags.load());
    EXPECT_EQ(bitsOf(1.0f), b.distanceBits.load());
    EXPECT_EQ(bitsOf(0.2f), b.belowEyeBits.load());
    EXPECT_EQ(bitsOf(0.8f), b.widthBits.load());
    EXPECT_EQ(7u, b.adapterLow.load());
    EXPECT_EQ(3u, b.adapterHigh.load());
}

TEST_F(PanelShare, UT38_NoLauncherUntilTheFirstPublish)
{
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(0));
    PanelError error;
    ASSERT_TRUE(writer.start(error)) << error.text;
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(1));
    publish(goodContent());
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(2));
    EXPECT_FALSE(reader.state().content.open);
}

TEST_F(PanelShare, UT38_OpenCountGoesUpAtEachOpeningOnly)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    const uint32_t first = reader.state().openCount;

    PanelContent next = openContent();
    next.pictureNumber = 2;
    publish(next);
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(1));
    EXPECT_EQ(2u, reader.state().content.pictureNumber);
    EXPECT_EQ(first, reader.state().openCount);

    // Closed and opened between two frames: the count tells.
    publish(goodContent());
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(2));
    EXPECT_TRUE(reader.state().content.open);
    EXPECT_EQ(first + 1, reader.state().openCount);
}

TEST_F(PanelShare, UT38_StopSaysNoLauncher)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    writer.stop();
    EXPECT_FALSE(writer.started());
    EXPECT_FALSE(launcherOs.mapped);
    EXPECT_NE(PanelShareStatus::Ready, reader.read(1));
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(2));
    writer.stop();  // twice is safe
}

TEST_F(PanelShare, UT38_DestroyingTheWriterSaysNoLauncher)
{
    {
        PanelShareWriter scoped(launcherOs);
        PanelError error;
        ASSERT_TRUE(scoped.start(error)) << error.text;
        ASSERT_TRUE(scoped.publish(goodContent(), error)) << error.text;
        ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    }
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(1));
}

// ---- Damaged blocks ---------------------------------------------------------------------

TEST_F(PanelShare, UT38_DamagedBlocksAreRefused)
{
    struct Damage {
        const char* what;
        std::function<void(PanelShareBlock&)> make;
    };
    const Damage damages[] = {
        {"another program's magic", [](PanelShareBlock& b) { b.magic = 0x12345678u; }},
        {"a newer version", [](PanelShareBlock& b) { b.version = kPanelVersion + 1; }},
        {"version 0", [](PanelShareBlock& b) { b.version = 0; }},
        {"a larger block", [](PanelShareBlock& b) { b.size = 84; }},
        {"a smaller block", [](PanelShareBlock& b) { b.size = 76; }},
        {"an unknown flag", [](PanelShareBlock& b) { b.flags = kPanelFlagOpen | 2u; }},
        {"the highest flag", [](PanelShareBlock& b) { b.flags = 0x80000000u; }},
        {"width 0", [](PanelShareBlock& b) { b.widthPixels = 0; }},
        {"a huge width", [](PanelShareBlock& b) { b.widthPixels = 0xFFFFFFFFu; }},
        {"a huge height", [](PanelShareBlock& b) { b.heightPixels = 2049; }},
        {"an unknown format", [](PanelShareBlock& b) { b.format = 2; }},
        {"distance not a number", [](PanelShareBlock& b) { b.distanceBits = bitsOf(kNan); }},
        {"distance too small", [](PanelShareBlock& b) { b.distanceBits = bitsOf(0.0f); }},
        {"below eye infinite", [](PanelShareBlock& b) { b.belowEyeBits = bitsOf(kInf); }},
        {"below eye out of range", [](PanelShareBlock& b) { b.belowEyeBits = bitsOf(-2.0f); }},
        {"size not a number", [](PanelShareBlock& b) { b.widthBits = 0xFFFFFFFFu; }},
        {"size negative", [](PanelShareBlock& b) { b.widthBits = bitsOf(-0.8f); }},
        {"open without a texture", [](PanelShareBlock& b) { b.textureId = 0; }},
        {"open without a picture", [](PanelShareBlock& b) { b.pictureNumber = 0; }},
    };
    for (const Damage& damage : damages) {
        SCOPED_TRACE(damage.what);
        ShareWorld ownWorld;
        FakeShareOs ownLauncher(ownWorld, kLauncher), ownGame(ownWorld, kGame), lateGame(ownWorld, kGame);
        PanelShareWriter ownWriter(ownLauncher);
        PanelShareReader ownReader(ownGame, 0), lateReader(lateGame, 0);
        PanelError error;
        ASSERT_TRUE(ownWriter.start(error)) << error.text;
        ASSERT_TRUE(ownWriter.publish(openContent(), error)) << error.text;
        ASSERT_EQ(PanelShareStatus::Ready, ownReader.read(0)) << ownReader.error();

        damage.make(ownWorld.block);
        ownWorld.block.sequence += 2;  // a complete write, of nonsense
        EXPECT_EQ(PanelShareStatus::Refused, ownReader.read(1));
        EXPECT_STRNE("", ownReader.error());
        EXPECT_EQ(PanelShareStatus::Refused, ownReader.read(2)) << "still refused at the next frame";
        EXPECT_EQ(PanelShareStatus::Refused, lateReader.read(0)) << "first seen damaged";
        EXPECT_STRNE("", lateReader.error());
    }
}

TEST_F(PanelShare, UT38_GoodValuesAfterABadWriteAreTaken)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    world.block.widthPixels = 0;
    world.block.sequence += 2;
    ASSERT_EQ(PanelShareStatus::Refused, reader.read(1));
    PanelContent next = openContent();
    next.pictureNumber = 2;
    publish(next);
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(2)) << reader.error();
    EXPECT_EQ(2u, reader.state().content.pictureNumber);
}

// ---- Half-written blocks ------------------------------------------------------------------

TEST_F(PanelShare, UT38_HalfWrittenBlockKeepsTheLastState)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));

    // The launcher is in the middle of a write.
    world.block.sequence += 1;
    world.block.pictureNumber = 99;
    world.block.widthPixels = 300;
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(1));
    EXPECT_EQ(1u, reader.state().content.pictureNumber);
    EXPECT_EQ(1024u, reader.state().content.widthPixels);

    world.block.sequence += 1;  // finished
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(2));
    EXPECT_EQ(99u, reader.state().content.pictureNumber);
    EXPECT_EQ(300u, reader.state().content.widthPixels);
}

TEST_F(PanelShare, UT38_BlockFirstSeenHalfWrittenIsNotUsed)
{
    publish(openContent());
    world.block.sequence += 1;
    EXPECT_NE(PanelShareStatus::Ready, reader.read(0));
    world.block.sequence += 1;
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(1));
}

TEST_F(PanelShare, UT38_LauncherDyingHalfWayStopsTheMenuAndTheNextLauncherRecovers)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    world.block.sequence += 1;
    world.block.widthPixels = 5;
    world.kill(kLauncher);
    EXPECT_EQ(PanelShareStatus::Stopped, reader.read(1));
    EXPECT_STRNE("", reader.error());
    EXPECT_NE(PanelShareStatus::Ready, reader.read(2));

    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    EXPECT_NE(PanelShareStatus::Ready, reader.read(3));
    ASSERT_TRUE(second.publish(openContent(), error)) << error.text;
    EXPECT_EQ(0u, world.block.sequence.load() % 2);
    EXPECT_EQ(PanelShareStatus::Ready, reader.read(4)) << reader.error();
    EXPECT_TRUE(kSecondLauncher == reader.state().launcher);
}

TEST_F(PanelShare, UT38_StatesReadWhileTheLauncherWritesAreNeverMixed)
{
    // A real second thread writes states whose fields all follow from the picture number.
    const auto stateOf = [](uint32_t n) {
        PanelContent c = openContent();
        c.pictureNumber = n;
        c.textureId = n;
        c.widthPixels = kPanelMinPixels + n % 1700;
        c.heightPixels = kPanelMaxPixels - n % 1700;
        c.distanceM = 0.5f + static_cast<float>(n % 1000) * 0.001f;
        c.belowEyeM = static_cast<float>(n % 1000) * 0.0005f;
        c.widthM = 0.2f + static_cast<float>(n % 1000) * 0.002f;
        c.adapterLuid = (static_cast<uint64_t>(n) << 32) | n;
        return c;
    };
    publish(stateOf(1));
    std::atomic<bool> stop{false};
    std::atomic<int> refusedWrites{0};
    std::thread launcher([&] {
        for (uint32_t n = 2; !stop.load(); ++n) {
            PanelError error;
            if (!writer.publish(stateOf(n), error)) ++refusedWrites;
            if (n % 8 == 0) std::this_thread::yield();
        }
    });
    int states = 0, mixed = 0, notReady = 0;
    uint32_t last = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (states < 20000 && std::chrono::steady_clock::now() < deadline) {
        if (reader.read(0) != PanelShareStatus::Ready) {
            if (last != 0) ++notReady;
            continue;
        }
        const PanelContent got = reader.state().content;
        if (got.pictureNumber == last) continue;
        last = got.pictureNumber;
        ++states;
        const PanelContent want = stateOf(got.pictureNumber);
        if (got.textureId != want.textureId || got.widthPixels != want.widthPixels || got.heightPixels != want.heightPixels ||
            got.distanceM != want.distanceM || got.belowEyeM != want.belowEyeM || got.widthM != want.widthM || got.adapterLuid != want.adapterLuid)
            ++mixed;
    }
    stop = true;
    launcher.join();
    EXPECT_GT(states, 100) << "too few states seen to say anything";
    EXPECT_EQ(0, mixed) << "of " << states;
    EXPECT_EQ(0, notReady);
    EXPECT_EQ(0, refusedWrites.load());
}

// ---- The launcher's process -----------------------------------------------------------------

TEST_F(PanelShare, UT38_CrashedLauncherStopsAnOpenMenu)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    world.kill(kLauncher);
    EXPECT_EQ(PanelShareStatus::Stopped, reader.read(1));
    EXPECT_STRNE("", reader.error());
    EXPECT_FALSE(gameOs.mapped) << "the block is let go of";
    // The dead launcher's block is still there and still says open.
    for (int64_t t = 2; t < 10; ++t) EXPECT_NE(PanelShareStatus::Ready, reader.read(t));
}

TEST_F(PanelShare, UT38_ProcessIsAskedAboutOnlyWhileTheMenuIsOpen)
{
    publish(goodContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    const int closed = gameOs.runningChecks;
    for (int64_t t = 1; t < 100; ++t) ASSERT_EQ(PanelShareStatus::Ready, reader.read(t));
    EXPECT_EQ(closed, gameOs.runningChecks);
    publish(openContent());
    for (int64_t t = 100; t < 110; ++t) ASSERT_EQ(PanelShareStatus::Ready, reader.read(t));
    EXPECT_GE(gameOs.runningChecks, closed + 9);
}

TEST_F(PanelShare, UT38_ReusedProcessIdIsNotTheLauncher)
{
    publish(openContent());
    world.kill(kLauncher);
    world.running.push_back(PanelProcess{kLauncher.pid, kLauncher.startTime + 1});
    EXPECT_EQ(PanelShareStatus::Refused, reader.read(0));
    EXPECT_STRNE("", reader.error());
    EXPECT_FALSE(gameOs.mapped);
}

TEST_F(PanelShare, UT38_SecondLauncherIsRefusedWhileTheFirstRuns)
{
    publish(openContent());
    const std::vector<uint32_t> before = snapshot(world.block);
    FakeShareOs secondOs(world, kSecondLauncher);
    {
        PanelShareWriter second(secondOs);
        PanelError error;
        EXPECT_FALSE(second.start(error));
        EXPECT_FALSE(second.started());
        EXPECT_STRNE("", error.text);
    }
    EXPECT_EQ(before, snapshot(world.block));

    // One of another version too: the first 32 bytes mean the same in every version.
    world.block.version = 9;
    world.block.size = 200;
    PanelShareWriter third(secondOs);
    PanelError error;
    EXPECT_FALSE(third.start(error));
}

TEST_F(PanelShare, UT38_NewLauncherTakesOverACrashedOnesBlock)
{
    publish(openContent());
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(0));
    world.kill(kLauncher);
    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(goodContent(), error)) << error.text;
    // All between two frames: the reader still has the block and finds the new launcher in it.
    ASSERT_EQ(PanelShareStatus::Ready, reader.read(1)) << reader.error();
    EXPECT_TRUE(kSecondLauncher == reader.state().launcher);
    EXPECT_FALSE(reader.state().content.open);
}

TEST_F(PanelShare, UT38_StartOverACrashedLauncherSaysNoLauncherUntilPublish)
{
    publish(openContent());
    world.kill(kLauncher);
    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    EXPECT_EQ(PanelShareStatus::NoLauncher, reader.read(0));
}

TEST_F(PanelShare, UT38_LauncherThatLostTheBlockNeitherWritesNorClearsIt)
{
    PanelError error;
    ASSERT_TRUE(writer.start(error)) << error.text;  // started, nothing published yet
    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(openContent(), error)) << error.text;

    const std::vector<uint32_t> before = snapshot(world.block);
    PanelError refused;
    EXPECT_FALSE(writer.publish(goodContent(), refused));
    EXPECT_STRNE("", refused.text);
    EXPECT_EQ(before, snapshot(world.block));
    writer.stop();
    EXPECT_EQ(before, snapshot(world.block)) << "stop wiped another launcher's block";
}

// ---- Looking for a launcher ------------------------------------------------------------------

TEST_F(PanelShare, UT38_MissingBlockIsLookedForOnlyAtTheInterval)
{
    PanelShareReader slow(gameOs, kSecond);
    const int64_t start = 5 * kSecond;
    EXPECT_EQ(PanelShareStatus::NoLauncher, slow.read(start));
    EXPECT_EQ(1, gameOs.lookups) << "the first read looks at once";
    for (int i = 1; i < 90; ++i) EXPECT_EQ(PanelShareStatus::NoLauncher, slow.read(start + i * 11111111));
    EXPECT_EQ(1, gameOs.lookups);
    EXPECT_EQ(PanelShareStatus::NoLauncher, slow.read(start + kSecond));
    EXPECT_EQ(2, gameOs.lookups);
    publish(goodContent());
    EXPECT_EQ(PanelShareStatus::NoLauncher, slow.read(start + kSecond + 1));
    EXPECT_EQ(PanelShareStatus::Ready, slow.read(start + 2 * kSecond));
    EXPECT_EQ(3, gameOs.lookups);
    for (int i = 1; i < 90; ++i) EXPECT_EQ(PanelShareStatus::Ready, slow.read(start + (2 + i) * kSecond));
    EXPECT_EQ(3, gameOs.lookups) << "a block that is there isn't looked for";
}

TEST_F(PanelShare, UT38_BlockThatCantBeOpenedIsRefusedAndTriedAtTheInterval)
{
    publish(goodContent());
    world.openFails = true;
    PanelShareReader slow(gameOs, kSecond);
    EXPECT_EQ(PanelShareStatus::Refused, slow.read(0));
    EXPECT_STRNE("", slow.error());
    EXPECT_NE(PanelShareStatus::Ready, slow.read(kSecond - 1));
    EXPECT_EQ(1, gameOs.lookups);
    world.openFails = false;
    EXPECT_EQ(PanelShareStatus::Ready, slow.read(kSecond));
}

TEST_F(PanelShare, UT38_StoppedLauncherIsLookedForAtTheInterval)
{
    publish(openContent());
    PanelShareReader slow(gameOs, kSecond);
    ASSERT_EQ(PanelShareStatus::Ready, slow.read(0));
    world.kill(kLauncher);
    const int64_t stoppedAt = 10 * kSecond;
    ASSERT_EQ(PanelShareStatus::Stopped, slow.read(stoppedAt));
    const int lookups = gameOs.lookups;
    for (int i = 1; i < 90; ++i) EXPECT_NE(PanelShareStatus::Ready, slow.read(stoppedAt + i * 11111111));
    EXPECT_EQ(lookups, gameOs.lookups);

    FakeShareOs secondOs(world, kSecondLauncher);
    PanelShareWriter second(secondOs);
    PanelError error;
    ASSERT_TRUE(second.start(error)) << error.text;
    ASSERT_TRUE(second.publish(openContent(), error)) << error.text;
    EXPECT_EQ(PanelShareStatus::Ready, slow.read(stoppedAt + kSecond)) << slow.error();
    EXPECT_EQ(lookups + 1, gameOs.lookups);
}

TEST_F(PanelShare, UT38_ClosedReaderStartsAgain)
{
    publish(openContent());
    PanelShareReader slow(gameOs, kSecond);
    ASSERT_EQ(PanelShareStatus::Ready, slow.read(0));
    slow.close();
    EXPECT_FALSE(gameOs.mapped);
    EXPECT_FALSE(gameOs.watching);
    EXPECT_EQ(PanelShareStatus::Ready, slow.read(1)) << "no interval to wait for after close";
}

TEST_F(PanelShare, UT38_ReadingAndPublishingNeverAllocate)
{
    PanelContent content = openContent();
    PanelError error;
    startCountingAllocations();
    reader.read(0);  // no launcher
    writer.start(error);
    for (uint32_t n = 1; n < 50; ++n) {
        content.pictureNumber = n;
        content.open = n % 3 != 0;
        writer.publish(content, error);
        reader.read(n);
    }
    world.block.widthPixels = 0;
    world.block.sequence += 2;
    const PanelShareStatus refused = reader.read(51);
    writer.stop();
    reader.read(52);
    const uint64_t allocations = stopCountingAllocations();
    EXPECT_EQ(PanelShareStatus::Refused, refused);
    EXPECT_EQ(0u, allocations);
}
