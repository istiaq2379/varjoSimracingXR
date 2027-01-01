// UT-16 in the layer (M11, SR-07, SR-08, SR-11, SR-15): the frames' numbers reach the
// recorder without an allocation on the frame path, the summary is written when the game
// ends, and diagnostics.json is read again after a save.

#include "FrameHookTestGame.hpp"

#include "GpuTimes.h"
#include "RunHealth.h"
#include "CrashReporter.h"
#include "RunRecorder.h"

#include <fstream>
#include <sstream>

namespace dg = srxr::diagnostics;

namespace
{
class CountingProbe final : public dg::MemoryProbe
{
public:
    explicit CountingProbe(std::vector<void*>& devices) : m_devices(devices) {}
    dg::MemorySample sample() noexcept override { return {100.0, 200.0, 300.0}; }
    void useDevice(void* device) noexcept override { m_devices.push_back(device); }

private:
    std::vector<void*>& m_devices;
};

std::string fileText(const std::filesystem::path& file)
{
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
}  // namespace

class FrameHookRecorder : public FrameHookMask
{
protected:
    srxr::FrameHookSettings recorded(srxr::LayerMode mode)
    {
        srxr::FrameHookSettings s = maskSettings(mode);
        s.logQueueLines = 512;
        s.recorderSetup = [this] {
            dg::RecorderSetup r;
            r.folder = m_dir.path() / "logs";
            r.probe = std::make_unique<CountingProbe>(m_devices);
            r.clockNs = &srxr_test::fakeClockNs;
            r.settings = [first = true](const std::function<void(const std::string&)>&) mutable -> std::optional<dg::RecorderSettings> {
                if (!first) return std::nullopt;
                first = false;
                dg::RecorderSettings out;
                out.sampleMs = 2;
                out.health.warmupS = 0.0;
                return out;
            };
            return r;
        };
        s.recorderThread = true;
        return s;
    }
    std::string health() const { return fileText(m_dir.path() / "logs" / dg::kHealthFileName); }

    std::vector<void*> m_devices;
};

TEST_F(FrameHookRecorder, UT16_AMaskedRunEndsWithItsSummary)
{
    srxr_test::fakeRenderer().timing.gpuSamples = 10;
    srxr_test::fakeRenderer().timing.gpuP99Ms = 0.1;
    srxr_test::fakeRenderer().allocatedBytes = 2 * 1024 * 1024;
    auto layer = makeActiveLayer(recorded(srxr::LayerMode::Mask));
    MaskGame g;
    ASSERT_NO_FATAL_FAILURE(startInstance(g));
    ASSERT_NO_FATAL_FAILURE(startSession(g));
    EXPECT_EQ(std::vector<void*>{g.device}, m_devices);
    EXPECT_EQ(0, g.frames(30, std::chrono::milliseconds(1)));
    srxr_test::startCountingAllocations();
    const int failures = g.frames(36);
    EXPECT_EQ(0u, srxr_test::stopCountingAllocations());
    EXPECT_EQ(0, failures);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    endGame(g);

    const std::string summary = health();
    EXPECT_NE(std::string::npos, summary.find("state=masking")) << summary;
    EXPECT_NE(std::string::npos, summary.find("clean_shutdown=yes")) << summary;
    EXPECT_NE(std::string::npos, summary.find("mask_gpu_ms_p99=0.2000 ")) << "two draws a frame, one for each eye\n" << summary;
    EXPECT_NE(std::string::npos, summary.find("csv_rows=n/a")) << summary;
    const std::vector<std::string> lines = srxr_test::readLines(goodLog());
    const auto has = [&lines](const char* text) {
        return std::any_of(lines.begin(), lines.end(), [text](const std::string& l) { return l.find(text) != std::string::npos; });
    };
    EXPECT_TRUE(has("memory cpu private 100.0 MB, working set 200.0 MB | gpu dedicated 300.0 MB, layer 2.0 MB"));
    EXPECT_TRUE(has("Run health "));
}

TEST_F(FrameHookRecorder, UT16_PassThroughIsRecordedAndOffIsNot)
{
    {
        auto layer = makeActiveLayer(recorded(srxr::LayerMode::PassThrough));
        MaskGame g;
        ASSERT_NO_FATAL_FAILURE(startInstance(g));
        ASSERT_NO_FATAL_FAILURE(startSession(g));
        EXPECT_EQ(0, g.frames(24, std::chrono::milliseconds(1)));
        endGame(g);
        EXPECT_NE(std::string::npos, health().find("state=passthrough")) << health();
    }
    std::filesystem::remove(m_dir.path() / "logs" / dg::kHealthFileName);
    auto layer = makeActiveLayer(recorded(srxr::LayerMode::Off));
    MaskGame g;
    ASSERT_EQ(XR_SUCCESS, negotiate(&g.request));
    const XrInstanceCreateInfo game = gameCreateInfo();
    ASSERT_EQ(XR_SUCCESS, g.request.createApiLayerInstance(&game, &g.chain.createInfo, &g.instance));
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    EXPECT_TRUE(health().empty());
}

// UT-33 in the layer (M19, SR-16, SR-11): what follows a fault. A real fault needs Windows
// (CrashReporterWinTest.cpp); here the layer is only told that it had one.
TEST_F(FrameHookRecorder, UT33_AfterAFaultEveryCallPassesThrough)
{
    struct Reset {
        ~Reset() { dg::setLayerFaultedForTesting(false); }
    } reset;
    std::string game;
    srxr::FrameHookSettings s = recorded(srxr::LayerMode::Mask);
    s.startCrashReports = [&game](const std::string& name, std::string& error) {
        game = name;
        error = "UT-33 says no";
        return false;
    };
    auto layer = makeActiveLayer(s);
    MaskGame g;
    ASSERT_NO_FATAL_FAILURE(startInstance(g));
    EXPECT_EQ(std::string(gameCreateInfo().applicationInfo.applicationName), game);
    ASSERT_NO_FATAL_FAILURE(startSession(g));
    EXPECT_EQ(0, g.frames(12));
    expectMaskedFrameWentDown(g);

    dg::setLayerFaultedForTesting(true);
    const auto draws = srxr_test::fakeRenderer().drawCalls;
    EXPECT_EQ(0, g.frames(12, std::chrono::milliseconds(1))) << "the game goes on";
    EXPECT_EQ(draws, srxr_test::fakeRenderer().drawCalls) << "nothing is drawn any more";
    const int ended = srxr_test::fakeRenderer().endSessionCalls;
    endGame(g);
    EXPECT_LT(ended, srxr_test::fakeRenderer().endSessionCalls) << "what the session held on the graphics card is given back";
    const std::vector<std::string> lines = srxr_test::readLines(goodLog());
    const auto count = [&lines](const char* text) {
        return std::count_if(lines.begin(), lines.end(), [text](const std::string& l) { return l.find(text) != std::string::npos; });
    };
    EXPECT_EQ(1, count("A crash would leave no report (UT-33 says no)"));
    EXPECT_EQ(1, count("has switched itself off"));
}

TEST_F(FrameHookRecorder, UT16_AFailingRecorderLeavesTheGameAlone)
{
    srxr::FrameHookSettings s = recorded(srxr::LayerMode::Mask);
    s.recorderSetup = []() -> dg::RecorderSetup { throw std::runtime_error("no clock"); };
    auto layer = makeActiveLayer(s);
    MaskGame g;
    ASSERT_NO_FATAL_FAILURE(startInstance(g));
    ASSERT_NO_FATAL_FAILURE(startSession(g));
    EXPECT_EQ(0, g.frames(12));
    expectMaskedFrameWentDown(g);
    endGame(g);
}

TEST_F(FrameHookRecorder, UT16_DiagnosticsJsonIsReadAgainAfterASave)
{
    std::string text = "{\"version\": 1, \"mode\": \"development\", \"sample_ms\": 500, \"keep_csv\": 3, \"warmup_s\": 5, "
                       "\"budgets\": {\"hook_cpu_ms\": 0.2, \"mask_gpu_ms\": 0.4}}";
    int reads = 0;
    srxr::MaskFileStamp stamp{1, 1};
    const auto settings = srxr::recorderSettingsFrom(
        std::filesystem::absolute("cfg"),
        [&](const std::filesystem::path&) {
            ++reads;
            srxr::config::FileRead read;
            read.status = srxr::config::FileRead::Status::Ok;
            read.text = text;
            return read;
        },
        [&]() -> std::optional<srxr::MaskFileStamp> { return stamp; });
    std::vector<std::string> log;
    const auto note = [&log](const std::string& line) { log.push_back(line); };
    std::optional<dg::RecorderSettings> got = settings(note);
    ASSERT_TRUE(got.has_value());
    EXPECT_TRUE(got->csv);
    EXPECT_EQ(500, got->sampleMs);
    EXPECT_EQ(3, got->keepCsv);
    EXPECT_EQ(0.2, got->health.hookBudgetMs);
    EXPECT_EQ(0.4, got->health.maskGpuBudgetMs);
    EXPECT_FALSE(settings(note).has_value());
    EXPECT_EQ(1, reads);

    text = "{ half a file";
    stamp.modified = 2;
    log.clear();
    got = settings(note);
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(500, got->sampleMs) << "the last good ones stay";
    EXPECT_FALSE(log.empty());
}

TEST(GpuTimes, UT16_P99IsNearestRankAndTheWindowStartsOver)
{
    srxr::GpuTimes times;
    for (int i = 200; i >= 1; --i) times.add(i * 0.01);
    uint32_t count = 0;
    double mean = 0.0, p99 = 0.0, max = 0.0;
    times.take(count, mean, p99, max);
    EXPECT_EQ(200u, count);
    EXPECT_NEAR(1.005, mean, 1e-9);
    EXPECT_NEAR(1.98, p99, 1e-9);
    EXPECT_NEAR(2.0, max, 1e-9);
    times.take(count, mean, p99, max);
    EXPECT_EQ(0u, count);
    EXPECT_EQ(0.0, p99);
}

TEST_F(FrameHookRecorder, UT16_TheLogOfTheRunBeforeIsKept)
{
    srxr::LayerLog log(8);
    for (const char* run : {"first", "second", "third"}) {
        ASSERT_TRUE(log.start(goodLog()));
        log.writeOutsideFrame("%s", run);
        log.stop();
    }
    EXPECT_NE(std::string::npos, fileText(goodLog()).find("third"));
    EXPECT_NE(std::string::npos, fileText(goodLog("layer.previous.log")).find("second"));
}

TEST_F(FrameHookRecorder, UT16_ALogOverItsCapStartsOver)
{
    srxr::LayerLog log(64);
    ASSERT_TRUE(log.start(goodLog(), 200));
    for (int i = 0; i < 12; ++i) log.writeOutsideFrame("line %02d of a long race", i);
    log.stop();
    const std::string all = fileText(goodLog("layer.previous.log")) + fileText(goodLog());
    EXPECT_LT(fileText(goodLog()).size(), 260u);
    EXPECT_LT(fileText(goodLog("layer.previous.log")).size(), 260u);
    EXPECT_NE(std::string::npos, all.find("line 11 "));
}
