// UT-15, the steering angle's shared memory (WheelShare.h; M7, SR-03). Written from the
// header: both sides run on a block in the test's memory; on Windows also on the real one.

#include <gtest/gtest.h>

#include "WheelShare.h"
#include "WheelShareWin.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
using namespace srxr::wheel;

constexpr int64_t kSecond = 1000000000;

struct Memory {
    WheelShareBlock block{};
    bool exists = false;
};

class FakeOs final : public WheelShareOs
{
public:
    explicit FakeOs(Memory& memory) : m_memory(memory) {}
    WheelShareBlock* createBlock(PanelError& error) noexcept override
    {
        if (fail) {
            error.set("UT-15 no memory");
            return nullptr;
        }
        m_memory.exists = true;
        return &m_memory.block;
    }
    const WheelShareBlock* openBlock() noexcept override
    {
        ++opens;
        return m_memory.exists ? &m_memory.block : nullptr;
    }
    void closeBlock() noexcept override { ++closes; }
    bool fail = false;
    int opens = 0, closes = 0;

private:
    Memory& m_memory;
};

uint64_t sampleOf(float angle, uint32_t ticks)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &angle, sizeof(bits));
    return (static_cast<uint64_t>(ticks) << 32) | bits;
}
}  // namespace

TEST(WheelShare, UT15_TheAngleAndItsAgeArrive)
{
    Memory memory;
    FakeOs launcher(memory), game(memory);
    WheelShareWriter writer(launcher);
    WheelShareReader reader(game, kSecond);
    PanelError error;
    EXPECT_FALSE(writer.publish(1.0f, 0)) << "not started";
    ASSERT_TRUE(writer.start(error));
    EXPECT_FALSE(reader.read(5 * kSecond).has_value()) << "no angle yet";

    ASSERT_TRUE(writer.publish(-7.5f, 5 * kSecond));
    std::optional<WheelAngle> got = reader.read(5 * kSecond + 3000000);
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(-7.5f, got->angleRad);
    EXPECT_NEAR(3.0e6, static_cast<double>(got->ageNs), 2.0 * kWheelTickNs);

    ASSERT_TRUE(writer.publish(0.0f, 0)) << "straight ahead at time 0 is an angle too";
    got = reader.read(0);
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(0.0f, got->angleRad);
    EXPECT_EQ(0, got->ageNs);

    // The time wraps after 2^32 ticks; the age doesn't notice.
    const int64_t nearWrap = ((int64_t{1} << 32) - 100) * kWheelTickNs;
    ASSERT_TRUE(writer.publish(0.1f, nearWrap));
    EXPECT_NEAR(5.0e6, static_cast<double>(reader.read(nearWrap + 5000000)->ageNs), 2.0 * kWheelTickNs);
}

TEST(WheelShare, UT15_TheLastGoodAngleStays)
{
    Memory memory;
    FakeOs launcher(memory), game(memory);
    WheelShareReader reader(game, 0);
    WheelShareWriter writer(launcher);
    PanelError error;
    ASSERT_TRUE(writer.start(error));
    ASSERT_TRUE(writer.publish(2.0f, kSecond));
    ASSERT_EQ(2.0f, reader.read(kSecond)->angleRad);

    // The writer refuses what no wheel does.
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 20.5f, -1.0e9f}) {
        EXPECT_FALSE(writer.publish(bad, kSecond));
        EXPECT_EQ(2.0f, reader.read(kSecond)->angleRad);
        memory.block.sample = sampleOf(bad, 7);  // and the reader doesn't trust it to
        EXPECT_EQ(2.0f, reader.read(kSecond)->angleRad) << bad;
    }
    memory.block.sample = sampleOf(3.0f, 7);
    memory.block.version = kWheelVersion + 1;
    EXPECT_EQ(2.0f, reader.read(kSecond)->angleRad) << "another version's block";
    memory.block.version = kWheelVersion;
    memory.block.magic = 0;
    EXPECT_EQ(2.0f, reader.read(kSecond)->angleRad) << "not this block at all";

    // The launcher closes and another one starts while the game holds the block.
    writer.stop();
    EXPECT_EQ(2.0f, reader.read(2 * kSecond)->angleRad);
    EXPECT_GE(reader.read(2 * kSecond)->ageNs, kSecond - kWheelTickNs);
    FakeOs next(memory);
    WheelShareWriter second(next);
    ASSERT_TRUE(second.start(error));
    EXPECT_EQ(2.0f, reader.read(2 * kSecond)->angleRad);
    ASSERT_TRUE(second.publish(-1.0f, 2 * kSecond));
    EXPECT_EQ(-1.0f, reader.read(2 * kSecond)->angleRad);
}

TEST(WheelShare, UT15_LooksForTheLauncherOnlyNowAndThen)
{
    Memory memory;
    FakeOs launcher(memory), game(memory);
    WheelShareReader reader(game, kSecond);
    for (int i = 0; i < 90; ++i) EXPECT_FALSE(reader.read(i * kSecond / 90).has_value());
    EXPECT_EQ(1, game.opens);
    WheelShareWriter writer(launcher);
    PanelError error;
    launcher.fail = true;
    EXPECT_FALSE(writer.start(error));
    EXPECT_STREQ("UT-15 no memory", error.text);
    launcher.fail = false;
    ASSERT_TRUE(writer.start(error));
    ASSERT_TRUE(writer.publish(0.5f, kSecond));
    EXPECT_EQ(0.5f, reader.read(kSecond)->angleRad) << "a launcher started after the game";
    for (int i = 0; i < 90; ++i) reader.read(3 * kSecond);
    EXPECT_EQ(2, game.opens) << "found once, then kept";
}

// The buttons that light masks (M17, IF-05), from a second writer on the block.
TEST(WheelShare, UT15_HeldButtonsArriveAndAreForgotten)
{
    Memory memory;
    FakeOs launcher(memory), buttonThread(memory), game(memory);
    WheelShareWriter wheel(launcher), writer(buttonThread);
    WheelShareReader reader(game, 0);
    PanelError error;
    const uint64_t one = buttonKey("Box", 1);
    EXPECT_NE(one, buttonKey("Box", 2));
    EXPECT_NE(one, buttonKey("Box #2", 1));
    EXPECT_FALSE(writer.publishButtons({one}, 0)) << "not started";
    ASSERT_TRUE(wheel.start(error));
    ASSERT_TRUE(wheel.publish(0.5f, 5 * kSecond));
    ASSERT_TRUE(writer.start(error));
    EXPECT_EQ(PressedButtons{}, reader.buttons(5 * kSecond)) << "an older launcher never says";

    ASSERT_TRUE(writer.publishButtons({one}, 5 * kSecond));
    EXPECT_EQ(PressedButtons{one}, reader.buttons(5 * kSecond));
    EXPECT_EQ(0.5f, reader.read(5 * kSecond)->angleRad) << "the other writer's angle stays";
    EXPECT_EQ(PressedButtons{}, reader.buttons(5 * kSecond + 2 * kCarMaxAgeNs)) << "the launcher hangs or is gone";
    ASSERT_TRUE(writer.publishButtons({}, 6 * kSecond));
    EXPECT_EQ(PressedButtons{}, reader.buttons(6 * kSecond));
}

// The car beside the angle (M12, SR-05): what widens the hand masks.
TEST(WheelShare, UT15_TheCarsStateArrivesAndGrowsOld)
{
    Memory memory;
    FakeOs launcher(memory), game(memory);
    WheelShareWriter writer(launcher);
    WheelShareReader reader(game, 0);
    PanelError error;
    EXPECT_FALSE(writer.publishCar({1.0f, false}, 0)) << "not started";
    ASSERT_TRUE(writer.start(error));
    EXPECT_FALSE(reader.car(kSecond).has_value()) << "an older launcher never says";

    ASSERT_TRUE(writer.publishCar({52.37f, false}, 5 * kSecond));
    std::optional<CarState> car = reader.car(5 * kSecond);
    ASSERT_TRUE(car.has_value());
    EXPECT_NEAR(52.37f, car->speedMps, 0.011f);
    EXPECT_FALSE(car->inPits);
    EXPECT_FALSE(reader.read(5 * kSecond).has_value()) << "no angle came with it";
    ASSERT_TRUE(writer.publishCar({0.0f, true}, 6 * kSecond));
    car = reader.car(6 * kSecond);
    ASSERT_TRUE(car.has_value());
    EXPECT_EQ(0.0f, car->speedMps);
    EXPECT_TRUE(car->inPits);
    EXPECT_TRUE(reader.car(6 * kSecond + kCarMaxAgeNs - kSecond / 10).has_value());
    EXPECT_FALSE(reader.car(6 * kSecond + kCarMaxAgeNs + kSecond / 10).has_value()) << "the launcher is gone";

    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), -1.0f, 1.0e9f}) EXPECT_FALSE(writer.publishCar({bad, false}, 9 * kSecond));
    EXPECT_FALSE(reader.car(9 * kSecond).has_value());
}

#if defined(_WIN32)
TEST(WheelShare, UT15_TheRealSharedMemory)
{
    const std::wstring suffix = L".UT15." + std::to_wstring(GetCurrentProcessId());
    PanelError error;
    const std::unique_ptr<WheelShareOs> launcher = makeWindowsWheelShareOs(error, suffix.c_str());
    const std::unique_ptr<WheelShareOs> game = makeWindowsWheelShareOs(error, suffix.c_str());
    ASSERT_TRUE(launcher != nullptr && game != nullptr) << error.text;
    WheelShareReader reader(*game, 0);
    EXPECT_FALSE(reader.read(0).has_value());
    WheelShareWriter writer(*launcher);
    ASSERT_TRUE(writer.start(error)) << error.text;
    EXPECT_FALSE(reader.read(0).has_value());
    ASSERT_TRUE(writer.publish(4.25f, kSecond));
    const std::optional<WheelAngle> got = reader.read(kSecond);
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(4.25f, got->angleRad);
    writer.stop();
    EXPECT_EQ(4.25f, reader.read(kSecond)->angleRad);
}
#endif
