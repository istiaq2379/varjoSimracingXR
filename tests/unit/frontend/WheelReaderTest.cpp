// UT-42 WheelReader (M7; SR-03, SR-14, IF-03, IF-14), written from WheelReader.h: which
// device is read, the angle a game gets, a wheel that is pulled out, and the settings files.

#include <cstring>
#include <gtest/gtest.h>

#include "IracingAngle.h"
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
    block.car = 0;
    {
        WheelThread thread(settings(), [](std::string&) {
            WheelThread::Parts parts;
            auto device = std::make_unique<FakeDevice>();
            device->raw = 65535;
            parts.device = std::move(device);
            parts.share = std::make_unique<FakeShare>(block);
            parts.car = [] { return std::optional<wheel::CarState>({12.5f, true}); };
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
    EXPECT_EQ(1250u | wheel::kCarInPits, static_cast<std::uint32_t>(block.car.load()));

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

// ---- The angle from iRacing (M10, pipeline.json's angle_source; UT-19) ----------------------

namespace {
// A telemetry block as iRacing lays it out: two variables, three buffers, the second newest.
struct Telemetry {
    std::vector<unsigned char> bytes = std::vector<unsigned char>(1024, 0);

    Telemetry()
    {
        put(4, 1);      // connected
        put(24, 2);     // variables
        put(28, 200);   // their list
        put(32, 3);     // buffers
        put(36, 64);    // bytes in each
        variable(0, "SteeringWheelAngleMax", 4, 0);
        variable(1, "SteeringWheelAngle", 4, 8);
        for (int b = 0; b < 3; ++b) {
            put(48 + 16 * b, b == 1 ? 30 : 10 + b);
            put(52 + 16 * b, 600 + 64 * b);
            angle(b, 0.1f * static_cast<float>(b));
        }
    }
    void put(std::size_t at, std::int32_t value) { std::memcpy(&bytes[at], &value, 4); }
    void angle(int buffer, float left) { std::memcpy(&bytes[600 + 64 * static_cast<std::size_t>(buffer) + 8], &left, 4); }
    void variable(std::size_t i, const char* name, std::int32_t type, std::int32_t offset)
    {
        put(200 + 144 * i, type);
        put(204 + 144 * i, offset);
        std::memcpy(&bytes[200 + 144 * i + 16], name, std::strlen(name) + 1);
    }
    bool read(double& rad, std::string& error) const { return readIracingAngle(bytes.data(), bytes.size(), rad, error); }
};
}  // namespace

TEST(IracingAngle, UT19_TheNewestSampleCountedToTheRight)
{
    Telemetry t;
    double rad = 9.0;
    std::string error;
    ASSERT_TRUE(t.read(rad, error)) << error;
    EXPECT_NEAR(-0.1, rad, 1e-6);
    t.angle(1, -2.5f);
    ASSERT_TRUE(t.read(rad, error)) << error;
    EXPECT_NEAR(2.5, rad, 1e-6);
}

TEST(IracingAngle, UT19_NothingOutsideTheBlockIsEverRead)
{
    double rad = 9.0;
    std::string error;
    EXPECT_FALSE(readIracingAngle(nullptr, 0, rad, error));
    EXPECT_EQ("iRacing isn't running", error);
    Telemetry closed;
    closed.put(4, 0);
    EXPECT_FALSE(closed.read(rad, error));
    EXPECT_EQ("iRacing isn't running", error);

    const std::int32_t wild[] = {-1, -2147483647 - 1, 2147483647, 1000, 1021};
    for (const std::size_t at : {24u, 28u, 32u, 36u, 52u, 68u, 84u, 200u + 144u, 204u + 144u}) {
        for (const std::int32_t value : wild) {
            Telemetry t;
            t.put(at, value);
            std::vector<unsigned char> exact(t.bytes);  // its own allocation, so a sanitizer sees an overrun
            readIracingAngle(exact.data(), exact.size(), rad, error);
        }
    }
    for (std::size_t size = 0; size < 1024; size += 7) {
        const Telemetry t;
        const std::vector<unsigned char> cut(t.bytes.begin(), t.bytes.begin() + static_cast<std::ptrdiff_t>(size));
        EXPECT_EQ(size >= 600 + 64 + 12, readIracingAngle(cut.data(), cut.size(), rad, error)) << size;
    }
    Telemetry noAngle;
    noAngle.variable(1, "Speed", 4, 8);
    EXPECT_FALSE(noAngle.read(rad, error));
    EXPECT_NE(std::string::npos, error.find("no steering angle"));
}

TEST(WheelReaderStep, UT19_ASourceThatKnowsTheAngleNeedsNoDeviceOrRange)
{
    struct Source final : WheelDevice {
        long raw = 1500000;
        std::vector<FoundDevice> list(std::string&) override { return {{"telemetry", true}}; }
        bool givesAngle() const override { return true; }
        bool open(std::size_t, cfg::WheelAxisName, srxr::detection::WheelAxis&, std::string&) override { return true; }
        bool read(long& out, std::string&) override
        {
            out = raw;
            return true;
        }
        void close() override {}
        void wait(int) override {}
    } source;
    wheel::WheelShareBlock block{};
    FakeShare share(block);
    wheel::WheelShareWriter writer(share);
    WheelReader reader(source, writer);
    WheelSettings settings;
    settings.input.device = "A wheel that isn't there";
    settings.rangeDeg = 540.0;
    reader.use(settings);
    reader.step(1);
    EXPECT_EQ("telemetry", reader.status().device) << reader.status().error;
    EXPECT_NEAR(1.5 * 180.0 / 3.14159265358979, reader.status().angleDeg, 1e-3);
    settings.input.invert = true;
    reader.use(settings);
    reader.step(2);
    EXPECT_NEAR(-1.5 * 180.0 / 3.14159265358979, reader.status().angleDeg, 1e-3);
}

// M12: whether the car stands still or is in the pits.
TEST(IracingCar, UT42_SpeedAndPitRoad)
{
    EXPECT_FALSE(readIracingCar(nullptr, 0).has_value());
    Telemetry t;
    EXPECT_FALSE(readIracingCar(t.bytes.data(), t.bytes.size()).has_value()) << "no speed in it";
    t.variable(0, "Speed", 4, 8);
    t.angle(1, 41.5f);
    std::optional<wheel::CarState> car = readIracingCar(t.bytes.data(), t.bytes.size());
    ASSERT_TRUE(car.has_value());
    EXPECT_EQ(41.5f, car->speedMps);
    EXPECT_FALSE(car->inPits) << "iRacing doesn't say";
    t.variable(1, "OnPitRoad", 1, 13);
    t.bytes[600 + 64 + 13] = 1;
    t.angle(1, -3.0f);
    car = readIracingCar(t.bytes.data(), t.bytes.size());
    ASSERT_TRUE(car.has_value());
    EXPECT_EQ(3.0f, car->speedMps) << "rolling backwards is moving too";
    EXPECT_TRUE(car->inPits);
    t.put(204 + 144, 64);  // just outside its buffer
    car = readIracingCar(t.bytes.data(), t.bytes.size());
    ASSERT_TRUE(car.has_value());
    EXPECT_FALSE(car->inPits);
}
