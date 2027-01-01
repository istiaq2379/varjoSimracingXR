// UT-42 WheelReader (M7; SR-03, SR-14, IF-03, IF-14), written from WheelReader.h: which
// device is read, the angle a game gets, a wheel that is pulled out, and the settings files.

#include <gtest/gtest.h>

#include "WheelReader.h"

#include <chrono>
#include <map>
#include <thread>

namespace
{
using namespace srxr::frontend::wheelinput;
namespace cfg = srxr::config;
namespace wheel = srxr::wheel;

constexpr double kDegree = 3.14159265358979323846 / 180.0;

struct FakeDevice final : WheelDevice {
    std::vector<FoundDevice> connected{{"Pedals", false}, {"Wheel base", true}};
    std::string listError, openError;
    srxr::detection::WheelAxis range{0, 32768, 65535};
    long raw = 32768;
    bool answers = true;
    int lists = 0, opens = 0, closes = 0;
    std::string opened;
    cfg::WheelAxisName axis = cfg::WheelAxisName::X;

    std::vector<FoundDevice> list(std::string& error) override
    {
        ++lists;
        error = listError;
        return connected;
    }
    bool open(std::size_t index, cfg::WheelAxisName wanted, srxr::detection::WheelAxis& out, std::string& error) override
    {
        ++opens;
        error = openError;
        opened = connected.at(index).name;
        axis = wanted;
        out = range;
        return openError.empty();
    }
    bool read(long& out, std::string& error) override
    {
        out = raw;
        if (!answers) error = "unplugged";
        return answers;
    }
    void close() override { ++closes; }
    void wait(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
};

struct FakeShare final : wheel::WheelShareOs {
    explicit FakeShare(wheel::WheelShareBlock& b) : block(b) {}
    wheel::WheelShareBlock& block;
    bool fails = false;
    wheel::WheelShareBlock* createBlock(wheel::PanelError& error) noexcept override
    {
        if (fails) error.set("no memory");
        return fails ? nullptr : &block;
    }
    const wheel::WheelShareBlock* openBlock() noexcept override { return &block; }
    void closeBlock() noexcept override {}
};

WheelSettings settings(double rangeDeg = 900.0)
{
    WheelSettings s;
    s.input.pollMs = 1;
    s.rangeDeg = rangeDeg;
    return s;
}

class WheelReaderSteps : public ::testing::Test
{
protected:
    double sharedDeg(std::int64_t now = 0)
    {
        const std::optional<wheel::WheelAngle> angle = game.read(now);
        return angle ? angle->angleRad / kDegree : -9999.0;
    }
    wheel::WheelShareBlock block{};
    FakeShare launcherOs{block}, gameOs{block};
    wheel::WheelShareWriter writer{launcherOs};
    wheel::WheelShareReader game{gameOs, 0};
    FakeDevice device;
    WheelReader reader{device, writer};
};
}  // namespace

TEST(WheelChoice, UT42_TheNamedDeviceElseTheFirstWheel)
{
    const std::vector<FoundDevice> found{{"Pedals", false}, {"Base A", true}, {"Base B", true}};
    std::string error;
    EXPECT_EQ(1, chooseDevice(found, std::nullopt, error));
    EXPECT_EQ(2, chooseDevice(found, std::string("Base B"), error));
    EXPECT_EQ(0, chooseDevice(found, std::string("Pedals"), error)) << "a base that doesn't call itself a wheel can be chosen";
    EXPECT_TRUE(error.empty());
    EXPECT_EQ(-1, chooseDevice(found, std::string("Base C"), error));
    EXPECT_EQ("\"Base C\" isn't connected; connected: Pedals, Base A, Base B", error);
    EXPECT_EQ(-1, chooseDevice({{"Pedals", false}}, std::nullopt, error));
    EXPECT_EQ("no steering wheel found; connected: Pedals", error);
    EXPECT_EQ(-1, chooseDevice({}, std::nullopt, error));
    EXPECT_EQ("no steering wheel found", error);
}

TEST_F(WheelReaderSteps, UT42_TheGameGetsTheAngle)
{
    reader.use(settings());
    reader.step(0);
    EXPECT_EQ("Wheel base", reader.status().device);
    EXPECT_NEAR(0.0, sharedDeg(), 1e-4);
    device.raw = 65535;
    reader.step(1);
    EXPECT_NEAR(450.0, sharedDeg(), 1e-3) << "full right of 900 degrees";
    EXPECT_NEAR(450.0, reader.status().angleDeg, 1e-3);
    device.raw = 0;
    reader.step(2);
    EXPECT_NEAR(-450.0, sharedDeg(), 1e-3);

    // The range and the direction change without opening the wheel again.
    WheelSettings s = settings(540.0);
    s.input.invert = true;
    reader.use(s);
    reader.step(3);
    EXPECT_NEAR(270.0, sharedDeg(), 1e-3);
    EXPECT_EQ(1, device.opens);

    // Another device and axis.
    s.input.device = "Pedals";
    s.input.axis = cfg::WheelAxisName::Rz;
    reader.use(s);
    reader.step(4);
    EXPECT_EQ("Pedals", device.opened);
    EXPECT_EQ(cfg::WheelAxisName::Rz, device.axis);
    EXPECT_EQ(2, device.opens);

    // The widest range the files allow still fits what the game accepts.
    s.rangeDeg = 2160.0;
    reader.use(s);
    device.raw = 0;
    reader.step(5);
    EXPECT_NEAR(1080.0, sharedDeg(), 1e-2);
}

TEST_F(WheelReaderSteps, UT42_AWheelThatGoesKeepsItsLastAngleAndIsFoundAgain)
{
    reader.use(settings());
    device.raw = 65535;
    reader.step(0);
    device.answers = false;
    reader.step(1);
    EXPECT_EQ("Wheel base stopped answering: unplugged", reader.status().error);
    EXPECT_TRUE(reader.status().device.empty());
    EXPECT_NEAR(450.0, sharedDeg(), 1e-3);

    device.connected = {};
    for (int i = 0; i < 1000; ++i) reader.step(1 + i * 2000000LL);  // every 2 ms for 2 s
    EXPECT_EQ(1, device.lists) << "looked for only every kRetryNs";
    reader.step(1 + WheelReader::kRetryNs);
    EXPECT_EQ(2, device.lists);
    EXPECT_EQ("no steering wheel found", reader.status().error);

    device.connected = {{"Wheel base", true}};
    device.answers = true;
    device.raw = 32768;
    reader.step(1 + 2 * WheelReader::kRetryNs);
    EXPECT_TRUE(reader.status().error.empty());
    EXPECT_NEAR(0.0, sharedDeg(), 1e-3);
}

TEST_F(WheelReaderSteps, UT42_WhatFailsIsSaid)
{
    reader.use(settings());
    device.listError = "listing failed";
    launcherOs.fails = true;
    reader.step(0);
    EXPECT_EQ("listing failed", reader.status().error);
    EXPECT_EQ("no memory", reader.status().shareError);

    device.listError.clear();
    device.openError = "busy";
    reader.step(WheelReader::kRetryNs);
    EXPECT_EQ("Wheel base: busy", reader.status().error);

    device.openError.clear();
    device.range = {0, 0, 0};
    reader.step(2 * WheelReader::kRetryNs);
    EXPECT_EQ("Wheel base gives no range for axis x", reader.status().error);

    // The wheel is read and shown while games can't get the angle yet.
    device.range = {0, 32768, 65535};
    device.raw = 65535;
    reader.step(3 * WheelReader::kRetryNs);
    EXPECT_NEAR(450.0, reader.status().angleDeg, 1e-3);
    EXPECT_EQ("no memory", reader.status().shareError);
    launcherOs.fails = false;
    reader.step(4 * WheelReader::kRetryNs);
    EXPECT_TRUE(reader.status().shareError.empty());
    EXPECT_NEAR(450.0, sharedDeg(), 1e-3);
}

TEST(WheelThreadRun, UT42_ReadsUntilItEnds)
{
    static wheel::WheelShareBlock block;
    block.sample = 0;
    {
        WheelThread thread(settings(), [](std::string&) {
            WheelThread::Parts parts;
            auto device = std::make_unique<FakeDevice>();
            device->raw = 65535;
            parts.device = std::move(device);
            parts.share = std::make_unique<FakeShare>(block);
            return parts;
        });
        const auto until = [&](double degrees) {
            for (int i = 0; i < 5000 && std::abs(thread.status().angleDeg - degrees) > 1e-3; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            EXPECT_NEAR(degrees, thread.status().angleDeg, 1e-3);
        };
        until(450.0);
        thread.use(settings(360.0));
        until(180.0);
    }
    EXPECT_NE(0u, block.sample.load());

    WheelThread none(settings(), [](std::string& error) {
        error = "no DirectInput";
        return WheelThread::Parts{};
    });
    for (int i = 0; i < 5000 && none.status().error.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    EXPECT_EQ("no DirectInput", none.status().error);
}

// --- The files --------------------------------------------------------------------------------

namespace
{
class WheelFiles : public ::testing::Test
{
protected:
    void SetUp() override
    {
        folder = std::filesystem::temp_directory_path() /
                 ("srxr_ut42_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(folder);
    }
    void TearDown() override
    {
        std::error_code ec;
        std::filesystem::remove_all(folder, ec);
    }
    void put(const char* name, const std::string& text)
    {
        std::string error;
        ASSERT_TRUE(srxr::frontend::writeFileAtomic(folder / name, text, {}, error)) << error;
    }
    std::string text(const char* name) { return cfg::readFileFromDisk(folder / name).text; }
    std::filesystem::path folder;
};
}  // namespace

TEST_F(WheelFiles, UT42_SettingsAreSavedAndReadBack)
{
    WheelSettingsStore store(folder, {});
    EXPECT_TRUE(store.error().empty()) << store.error();
    EXPECT_FALSE(store.input().device.has_value());
    EXPECT_EQ(900.0, store.rangeDeg("rig", "wheel"));

    cfg::InputConfig input = store.input();
    input.device = "Base \"B\"";
    input.axis = cfg::WheelAxisName::Rz;
    input.invert = true;
    std::string error;
    ASSERT_TRUE(store.saveInput(input, error)) << error;
    ASSERT_TRUE(store.saveRange("rig", "wheel", 540.0, error)) << error;
    WheelSettingsStore again(folder, {});
    EXPECT_TRUE(again.input() == input);
    EXPECT_EQ(540.0, again.rangeDeg("rig", "wheel")) << "a wheel without an entry: the file's default";

    // A calibrated wheel gets its own; the others keep theirs.
    cfg::ConfigLoader loader(folder);
    cfg::CalibrationConfig calibration = cfg::loadCalibration(loader).config;
    cfg::WheelRecord record;
    record.rig = "rig";
    record.wheel = "gt";
    record.mask = "rim";
    record.hubAxis = {0.0, 0.0, -1.0};
    record.rimRadiusM = 0.15;
    record.points = 12;
    calibration.wheels = {record};
    put("calibration.json", cfg::calibrationToJson(calibration));
    ASSERT_TRUE(store.saveRange("rig", "gt", 360.0, error)) << error;
    EXPECT_EQ(360.0, store.rangeDeg("rig", "gt")) << "the entry written meanwhile isn't lost";
    EXPECT_EQ(540.0, store.rangeDeg("rig", "wheel"));
}

TEST_F(WheelFiles, UT42_ABadValueOrABrokenFileIsNeverWrittenOver)
{
    WheelSettingsStore store(folder, {});
    std::string error;
    for (const double bad : {0.0, 89.0, 2161.0, -900.0}) {
        EXPECT_FALSE(store.saveRange("rig", "wheel", bad, error)) << bad;
        EXPECT_FALSE(error.empty());
    }
    EXPECT_EQ(900.0, store.rangeDeg("rig", "wheel"));
    EXPECT_FALSE(std::filesystem::exists(folder / "calibration.json"));

    put("calibration.json", "{ broken");
    put("input.json", "{ \"version\": 9 }");
    store.refresh();
    EXPECT_NE(std::string::npos, store.error().find("calibration.json"));
    EXPECT_NE(std::string::npos, store.error().find("input.json"));
    EXPECT_EQ(900.0, store.rangeDeg("rig", "wheel")) << "what was good stays in use";
    EXPECT_FALSE(store.saveRange("rig", "wheel", 540.0, error));
    EXPECT_FALSE(store.saveInput(store.input(), error));
    EXPECT_EQ("{ broken", text("calibration.json"));
    EXPECT_EQ("{ \"version\": 9 }", text("input.json"));
}
