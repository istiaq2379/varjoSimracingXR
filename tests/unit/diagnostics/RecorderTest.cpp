// UT-16: feed 10 samples and 10 log lines -> the CSV has the fixed header and columns, every
// line is in the log, and the health summary's values match the samples. Written from
// Recorder.h and docs/v-model/diagnostics.md.

#include <gtest/gtest.h>

#include "Recorder.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace dg = srxr::diagnostics;

namespace
{
std::vector<std::string> split(const std::string& text, char at)
{
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, at)) parts.push_back(part);
    if (!text.empty() && text.back() == at && at == ',') parts.emplace_back();
    return parts;
}

std::string readAll(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

class FakeProbe final : public dg::MemoryProbe
{
public:
    explicit FakeProbe(dg::MemorySample& next) : m_next(next) {}
    dg::MemorySample sample() noexcept override { return m_next; }
    void useDevice(void*) noexcept override {}

private:
    dg::MemorySample& m_next;
};

class RecorderRun : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_folder = fs::temp_directory_path() / ("srxr-recorder-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        settings.csv = true;
        settings.health.warmupS = 0.0;
    }
    void TearDown() override
    {
        std::error_code ignored;
        fs::remove_all(m_folder, ignored);
    }
    dg::RecorderSetup setup()
    {
        dg::RecorderSetup s;
        s.game = "iRacing, \"Simulator\"";
        s.layerOn = true;
        s.folder = m_folder;
        s.probe = std::make_unique<FakeProbe>(memory);
        s.settings = [this](const std::function<void(const std::string&)>&) -> std::optional<dg::RecorderSettings> {
            if (!changed) return std::nullopt;
            changed = false;
            return settings;
        };
        s.log = [this](const std::string& line) { log.push_back(line); };
        s.clockNs = [this] { return nowNs; };
        s.date = "2027-01-01T12:00:00Z";
        s.fileStamp = "20270101-120000";
        return s;
    }
    void step(dg::Recorder& r, double seconds = 1.0)
    {
        nowNs += static_cast<int64_t>(seconds * 1.0e9);
        r.sample();
    }
    fs::path csv() const { return m_folder / "SimRacingXR_Run_20270101-120000.csv"; }

    fs::path m_folder;
    dg::RecorderSettings settings;
    bool changed = true;
    dg::MemorySample memory{1000.0, 1500.0, 4000.0};
    std::vector<std::string> log;
    int64_t nowNs = 77'000'000'000;
};

dg::FrameWindow frames(double hookMs, std::optional<double> gpuMs, uint32_t missed = 0)
{
    dg::FrameWindow w;
    w.frames = 90;
    w.maskedFrames = 90;
    w.missedFrames = missed;
    w.hookP99Ms = hookMs;
    w.maskGpuP99Ms = gpuMs;
    w.layerGpuBytes = 3 * 1024 * 1024;
    return w;
}
}  // namespace

TEST_F(RecorderRun, UT16_TenSamplesGiveTenRowsTenLinesAndAMatchingSummary)
{
    dg::Recorder recorder(setup());
    for (int i = 1; i <= 10; ++i) {
        memory.cpuPrivateMb = 1000.0 + i;
        recorder.window(frames(0.01 * i, 0.02 * i, i == 4 ? 3u : 0u));
        step(recorder);
    }
    const dg::RunHealth health = recorder.finish(true);

    const std::vector<std::string> rows = split(readAll(csv()), '\n');
    ASSERT_EQ(11u, rows.size());
    EXPECT_EQ("time_s,commit,game,layer_on,cpu_private_mb,cpu_working_set_mb,gpu_dedicated_mb,gpu_layer_alloc_mb,hook_cpu_ms,mask_gpu_ms,missed_frames", rows[0]);
    for (size_t i = 1; i < rows.size(); ++i) EXPECT_EQ(11u, split(rows[i], ',').size()) << rows[i];
    const std::vector<std::string> fourth = split(rows[4], ',');
    EXPECT_EQ("4.000", fourth[0]);
    EXPECT_EQ("iRacing   Simulator ", fourth[2]) << "a name can't add a column";
    EXPECT_EQ("1", fourth[3]);
    EXPECT_EQ("1004.0", fourth[4]);
    EXPECT_EQ("1500.0", fourth[5]);
    EXPECT_EQ("4000.0", fourth[6]);
    EXPECT_EQ("3.0", fourth[7]);
    EXPECT_EQ("0.0400", fourth[8]);
    EXPECT_EQ("0.0800", fourth[9]);
    EXPECT_EQ("3", fourth[10]);

    EXPECT_EQ(10, std::count_if(log.begin(), log.end(), [](const std::string& l) { return l.rfind("memory cpu private 10", 0) == 0; }));
    EXPECT_NE(log.end(), std::find(log.begin(), log.end(), "memory cpu private 1007.0 MB, working set 1500.0 MB | gpu dedicated 4000.0 MB, layer 3.0 MB"));

    EXPECT_EQ("masking", health.state);
    EXPECT_NEAR(0.1, health.hookCpuMsP99.value_or(-1.0), 1e-9);
    EXPECT_NEAR(0.2, health.maskGpuMsP99.value_or(-1.0), 1e-9);
    EXPECT_EQ(3u, health.missedFrames.value_or(0));
    EXPECT_EQ(10u, health.csvRows.value_or(0));
    EXPECT_EQ(0u, health.csvGaps.value_or(99));
    EXPECT_FALSE(health.cpuPrivateGrowthMbPerH.has_value()) << "ten seconds say nothing about an hour";
    EXPECT_EQ(dg::Verdict::Pass, health.result);
    EXPECT_EQ(dg::formatRunHealth(health), readAll(m_folder / dg::kHealthFileName));
}

TEST_F(RecorderRun, UT16_ProductionWritesNoCsvAndASavedChangeTakesEffect)
{
    settings.csv = false;
    dg::Recorder recorder(setup());
    recorder.window(frames(0.01, std::nullopt));
    step(recorder);
    EXPECT_FALSE(fs::exists(csv()));
    settings.csv = true;
    changed = true;
    step(recorder);  // no window since: the frame columns are empty
    const std::vector<std::string> rows = split(readAll(csv()), '\n');
    ASSERT_EQ(2u, rows.size());
    EXPECT_EQ(",,", rows[1].substr(rows[1].size() - 2));
    EXPECT_EQ(11u, split(rows[1], ',').size());
}

TEST_F(RecorderRun, UT16_TheSummaryIsThereBeforeTheEndAndFailsOverBudget)
{
    settings.csv = false;
    dg::Recorder recorder(setup());
    recorder.window(frames(0.01, 0.1));
    step(recorder);
    EXPECT_NE(std::string::npos, readAll(m_folder / dg::kHealthFileName).find("clean_shutdown=no")) << "a game that never ends cleanly leaves this one";
    recorder.window(frames(0.35, 0.6));
    step(recorder);
    const dg::RunHealth health = recorder.finish(true);
    EXPECT_EQ(dg::Verdict::Fail, health.hookCpuVerdict);
    EXPECT_EQ(dg::Verdict::Fail, health.maskGpuVerdict);
    EXPECT_FALSE(health.csvRows.has_value());
    EXPECT_NE(std::string::npos, readAll(m_folder / dg::kHealthFileName).find("result=FAIL"));
}

TEST_F(RecorderRun, UT16_MissingRowsAreCountedAndTheWarmUpIsLeftOut)
{
    settings.health.warmupS = 2.5;
    dg::Recorder recorder(setup());
    recorder.window(frames(5.0, 5.0, 9));  // loading: over every budget
    step(recorder);
    recorder.window(frames(0.1, 0.1, 1));
    step(recorder, 4.0);  // three rows are missing
    const dg::RunHealth health = recorder.finish(true);
    EXPECT_EQ(3u, health.csvGaps.value_or(0));
    EXPECT_EQ(dg::Verdict::Fail, health.csvVerdict);
    EXPECT_NEAR(0.1, health.hookCpuMsP99.value_or(-1.0), 1e-9);
    EXPECT_EQ(1u, health.missedFrames.value_or(0));
}

TEST_F(RecorderRun, UT16_ANewSamplePeriodIsNotAGap)
{
    dg::Recorder recorder(setup());
    step(recorder);
    step(recorder);
    settings.sampleMs = 250;
    changed = true;
    step(recorder);  // the old period was still running
    step(recorder, 0.25);
    step(recorder, 0.25);
    const dg::RunHealth health = recorder.finish(true);
    EXPECT_EQ(5u, health.csvRows.value_or(0));
    EXPECT_EQ(0u, health.csvGaps.value_or(99));
}

TEST_F(RecorderRun, UT16_OldCsvFilesGoAndNothingElse)
{
    settings.keepCsv = 2;
    fs::create_directories(m_folder);
    for (const char* name : {"SimRacingXR_Run_20260101-000000.csv", "SimRacingXR_Run_20260201-000000.csv", "SimRacingXR_Run_20260301-000000.csv", "mine.csv"}) {
        std::ofstream(m_folder / name) << "x";
    }
    dg::Recorder recorder(setup());
    step(recorder);
    EXPECT_FALSE(fs::exists(m_folder / "SimRacingXR_Run_20260101-000000.csv"));
    EXPECT_FALSE(fs::exists(m_folder / "SimRacingXR_Run_20260201-000000.csv"));
    EXPECT_TRUE(fs::exists(m_folder / "SimRacingXR_Run_20260301-000000.csv"));
    EXPECT_TRUE(fs::exists(m_folder / "mine.csv"));
    EXPECT_TRUE(fs::exists(csv()));
}

TEST_F(RecorderRun, UT16_TheThreadSamplesAndStopsAtOnce)
{
    settings.sampleMs = 5;
    dg::RecorderSetup s = setup();
    s.clockNs = [] { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    dg::Recorder recorder(std::move(s));
    std::string error;
    ASSERT_TRUE(recorder.start(error)) << error;
    for (int i = 0; i < 50; ++i) {
        recorder.window(frames(0.01, 0.01, 1));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const dg::RunHealth health = recorder.finish(true);
    EXPECT_GE(health.csvRows.value_or(0), 3u);
    EXPECT_GE(health.missedFrames.value_or(0), 40u) << "windows between two samples are added up";
}
