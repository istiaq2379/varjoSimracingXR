// UT-32: counters and time stamps (SR-15, IF-09). The core counters always count, the rest and
// the stamps only in development mode; many threads lose nothing; a full ring keeps the newest
// and says how many went; the Recorder puts them in the log, the summary and the times file.
// Written from Counters.h, Recorder.h and docs/v-model/diagnostics.md.

#include <gtest/gtest.h>

#include "Counters.h"
#include "Recorder.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace dg = srxr::diagnostics;

namespace
{
uint64_t of(const dg::CountTable& table, dg::Count what) { return table[static_cast<size_t>(what)]; }

class Counters : public ::testing::Test
{
protected:
    void SetUp() override
    {
        dg::setDevelopmentMode(false);
        drain();
        before = dg::countsNow();
    }
    void TearDown() override { dg::setDevelopmentMode(false); }
    static std::vector<dg::Stamped> drain(uint64_t* lost = nullptr)
    {
        std::vector<dg::Stamped> all(dg::kStampsKept);
        uint64_t gone = 0;
        all.resize(dg::takeStamps(all.data(), all.size(), gone));
        if (lost != nullptr) *lost = gone;
        return all;
    }
    uint64_t since(dg::Count what) const { return of(dg::countsNow(), what) - of(before, what); }
    dg::CountTable before{};
};

std::string readAll(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
}  // namespace

TEST_F(Counters, UT32_OnlyTheCoreCountsInProductionMode)
{
    for (size_t i = 0; i < dg::kCounts; ++i) dg::count(static_cast<dg::Count>(i));
    dg::stamp(dg::Moment::EndFrameEntered, 5);
    for (size_t i = 0; i < dg::kCounts; ++i) {
        const dg::Count what = static_cast<dg::Count>(i);
        EXPECT_EQ(what <= dg::Count::Errors ? 1u : 0u, since(what)) << dg::countName(what);
    }
    EXPECT_TRUE(drain().empty());

    dg::setDevelopmentMode(true);
    for (size_t i = 0; i < dg::kCounts; ++i) dg::count(static_cast<dg::Count>(i));
    dg::stamp(dg::Moment::MaskDrawn, 7);
    EXPECT_EQ(1u, since(dg::Count::LocateViews));
    EXPECT_EQ(1u, since(dg::Count::MasksDrawn));
    EXPECT_EQ(2u, since(dg::Count::EndFrame));
    const std::vector<dg::Stamped> stamps = drain();
    ASSERT_EQ(1u, stamps.size());
    EXPECT_EQ(7, stamps[0].ns);
    EXPECT_EQ(dg::Moment::MaskDrawn, stamps[0].what);
    EXPECT_EQ(static_cast<uint32_t>(of(dg::countsNow(), dg::Count::EndFrame)), stamps[0].frame);
}

TEST_F(Counters, UT32_ThreadsLoseNoCountAndNoStamp)
{
    dg::setDevelopmentMode(true);
    constexpr int kThreads = 4;
    static constexpr int kEach = 2000;  // together less than the ring holds
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t] {
            for (int i = 0; i < kEach; ++i) {
                dg::count(dg::Count::PollEvent);
                dg::stamp(dg::Moment::Error, t * kEach + i);
            }
        });
    }
    std::vector<int> seen(kThreads * kEach, 0);
    const auto take = [&seen] {
        uint64_t lost = 0;
        for (const dg::Stamped& s : drain(&lost)) ++seen.at(static_cast<size_t>(s.ns));
        EXPECT_EQ(0u, lost);
    };
    for (int i = 0; i < 20; ++i) take();  // while they write
    for (std::thread& thread : threads) thread.join();
    take();
    EXPECT_EQ(static_cast<uint64_t>(kThreads * kEach), since(dg::Count::PollEvent));
    for (const int times : seen) EXPECT_EQ(1, times);
}

TEST_F(Counters, UT32_AFullRingKeepsTheNewestAndSaysWhatWent)
{
    dg::setDevelopmentMode(true);
    const int64_t all = static_cast<int64_t>(dg::kStampsKept) + 100;
    for (int64_t i = 0; i < all; ++i) dg::stamp(dg::Moment::EndFrameEntered, i);
    uint64_t lost = 0;
    const std::vector<dg::Stamped> kept = drain(&lost);
    ASSERT_EQ(dg::kStampsKept, kept.size());
    EXPECT_EQ(100u, lost);
    EXPECT_EQ(100, kept.front().ns);
    EXPECT_EQ(all - 1, kept.back().ns);
}

TEST_F(Counters, UT32_TheTextNamesTheCoreAndWhatCounted)
{
    dg::CountTable table{};
    table[static_cast<size_t>(dg::Count::EndFrame)] = 90;
    table[static_cast<size_t>(dg::Count::LocateViews)] = 180;
    char text[200];
    const size_t length = dg::formatCounts(table, text, sizeof(text));
    EXPECT_STREQ("frames_seen=90 passthrough_fallbacks=0 errors=0 xrLocateViews=180", text);
    EXPECT_EQ(std::string(text).size(), length);
    char small[16];
    EXPECT_EQ(15u, dg::formatCounts(table, small, sizeof(small)));
    EXPECT_STREQ("frames_seen=90 ", small);
}

TEST_F(Counters, UT32_TheRecorderWritesCountsAndTimesInDevelopmentModeOnly)
{
    const fs::path folder = fs::temp_directory_path() / ("srxr-counters-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);
    std::ofstream(folder / "SimRacingXR_Times_20260101-000000.csv") << "old";
    int64_t now = 1000000000;
    std::vector<std::string> log;
    dg::RecorderSettings settings;
    settings.health.warmupS = 0.0;
    settings.keepCsv = 1;
    bool changed = true;
    dg::RecorderSetup setup;
    setup.game = "iRacing";
    setup.folder = folder;
    setup.fileStamp = "20270101-120000";
    setup.clockNs = [&now] { return now; };
    setup.log = [&log](const std::string& line) { log.push_back(line); };
    setup.settings = [&](const std::function<void(const std::string&)>&) -> std::optional<dg::RecorderSettings> {
        if (!changed) return std::nullopt;
        changed = false;
        return settings;
    };
    dg::count(dg::Count::EndFrame);  // before this run
    const auto frame = [&now] {
        dg::stamp(dg::Moment::EndFrameEntered, now);
        dg::count(dg::Count::EndFrame);
        dg::count(dg::Count::WaitFrame);
    };
    const auto logged = [&log](const std::string& part) {
        for (const std::string& line : log) {
            if (line.find(part) != std::string::npos) return true;
        }
        return false;
    };
    const fs::path times = folder / "SimRacingXR_Times_20270101-120000.csv";
    {
        dg::Recorder recorder(std::move(setup));
        frame();
        now += 1000000000;
        recorder.sample();
        EXPECT_FALSE(fs::exists(times)) << "production mode";
        EXPECT_FALSE(logged("counters "));

        settings.csv = true;
        changed = true;
        recorder.sample();
        EXPECT_TRUE(dg::developmentMode());
        now += 500000000;
        frame();
        dg::count(dg::Count::Fallbacks);
        recorder.sample();
        EXPECT_TRUE(logged("counters mode=development frames_seen=2 passthrough_fallbacks=1 errors=0 xrWaitFrame=1"));
        EXPECT_FALSE(fs::exists(folder / "SimRacingXR_Times_20260101-000000.csv")) << "keep_csv counts for these too";

        const dg::RunHealth health = recorder.finish(true);
        EXPECT_EQ("development", health.mode);
        EXPECT_EQ(2u, health.framesSeen.value_or(0));
        EXPECT_EQ(1u, health.passthroughFallbacks.value_or(0));
        EXPECT_NE(std::string::npos, dg::formatRunHealth(health).find("\nmode=development frames_seen=2\nerrors="));
    }
    EXPECT_FALSE(dg::developmentMode()) << "nothing counts for a run that is over";
    const std::string rows = readAll(times);
    EXPECT_EQ(0u, rows.rfind("time_s,frame,moment\n1.500000,", 0)) << rows;
    EXPECT_NE(std::string::npos, rows.find(",end_frame_entered\n"));
    std::error_code ignored;
    fs::remove_all(folder, ignored);
}

TEST_F(Counters, UT32_TheRunLogToolReadsTheLastCountersLine)
{
    std::istringstream log(
        "[     0.001] SimRacingXR layer XR_APILAYER_SRXR in \"iRacing\" (engine \"x\"), OpenXR 1.0 requested\n"
        "[     1.000] counters mode=development frames_seen=90 passthrough_fallbacks=0 errors=0 xrWaitFrame=90\n"
        "[     2.000] counters mode=production frames_seen=180 passthrough_fallbacks=1 errors=0\n");
    const dg::LayerLogReport report = dg::parseLayerLog(log);
    EXPECT_EQ(0u, report.unparsedLines);
    const dg::RunHealth health = dg::evaluateRunHealth(*report.lastSession(), dg::RunHealthInput{});
    EXPECT_EQ("production", health.mode);
    EXPECT_EQ(180u, health.framesSeen.value_or(0));
    EXPECT_EQ(1u, health.passthroughFallbacks.value_or(0));
}
