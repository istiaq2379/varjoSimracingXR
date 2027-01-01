// UT-33 CrashReporter with real faults (M19; SR-16), on Windows, built with /EHa as the layer is.
// One process per test (CTest runs each one apart), since a process reports one crash.

#include <gtest/gtest.h>

#include "CrashReporter.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace dg = srxr::diagnostics;
namespace fs = std::filesystem;

namespace
{
class CrashReporterWinTest : public ::testing::Test
{
protected:
    fs::path folder;
    void SetUp() override
    {
        if (dg::crashReporterOn()) {
            GTEST_SKIP() << "one reporter per process: run each test on its own, as CTest does";
        }
        folder = fs::temp_directory_path() / ("srxr-ut33-" + std::to_string(GetCurrentProcessId()));
        fs::remove_all(folder);
        dg::CrashSetup setup;
        setup.folder = folder;
        setup.program = "test";
        setup.fileStamp = "20270101-120000";
        std::string error;
        ASSERT_TRUE(dg::startCrashReporter(setup, error)) << error;
        dg::armCrashGuard();
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(folder, ec);
    }
    std::string read(const char* extension) const
    {
        std::ostringstream text;
        text << std::ifstream(folder / (std::string("SimRacingXR_Crash_20270101-120000_test") + extension), std::ios::binary).rdbuf();
        return text.str();
    }
    std::size_t files() const
    {
        std::size_t count = 0;
        for ([[maybe_unused]] const auto& entry : fs::directory_iterator(folder)) ++count;
        return count;
    }
};

__declspec(noinline) void writeToNowhere()
{
    volatile int* const nowhere = nullptr;
    *nowhere = 1;
}

// A runtime that crashes and the game's own handler around it.
__declspec(noinline) void callDown(bool& caughtByUs)
{
    try {
        const dg::Downstream downstream;
        writeToNowhere();
    } catch (const std::exception&) {
        caughtByUs = true;
    }
}
int gameHandler(bool& caughtByUs)
{
    __try {
        callDown(caughtByUs);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
    return 0;
}
int filterDirectly()
{
    // As Windows does for a fault nobody handles; the test process must live on.
    const LPTOP_LEVEL_EXCEPTION_FILTER ours = SetUnhandledExceptionFilter(nullptr);
    __try {
        writeToNowhere();
    } __except (ours(GetExceptionInformation()), EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
    return 0;
}
}  // namespace

TEST_F(CrashReporterWinTest, UT33_AFaultInOurWorkLeavesBothFilesAndIsCaught)
{
    std::mutex held;
    bool caught = false;
    try {
        const std::lock_guard<std::mutex> lock(held);
        writeToNowhere();
    } catch (const dg::LayerFault&) {
        caught = true;
    }
    EXPECT_TRUE(caught);
    EXPECT_TRUE(held.try_lock()) << "locks are given back on the way out";
    held.unlock();
    EXPECT_TRUE(dg::layerFaulted());
    EXPECT_TRUE(dg::crashReported());
    EXPECT_EQ("MDMP", read(".dmp").substr(0, 4));
    const std::string record = read(".txt");
    EXPECT_NE(std::string::npos, record.find("exception=0xC0000005")) << record;
    EXPECT_NE(std::string::npos, record.find("fault_in=SimRacingXR")) << record;
    EXPECT_NE(std::string::npos, record.find("dump=SimRacingXR_Crash_20270101-120000_test.dmp")) << record;

    // A second one is caught too, and writes nothing more.
    fs::remove(folder / "SimRacingXR_Crash_20270101-120000_test.dmp");
    EXPECT_THROW(writeToNowhere(), dg::LayerFault);
    EXPECT_EQ(1u, files());
}

TEST_F(CrashReporterWinTest, UT33_AFaultOnAnotherThreadOfOursIsReported)
{
    std::atomic<bool> caught{false};
    std::thread([&caught] {
        dg::armCrashGuard();
        try {
            writeToNowhere();
        } catch (...) {
            caught = true;
        }
    }).join();
    EXPECT_TRUE(caught);
    EXPECT_TRUE(dg::layerFaulted());
    EXPECT_TRUE(dg::crashReported());
}

TEST_F(CrashReporterWinTest, UT33_AGuardGivesBackWhatItHoldsAfterAFaultAndThroughASecondOne)
{
    // As MaskRenderer does with the game's D3D state.
    static int givenBack;
    givenBack = 0;
    struct Holds {
        ~Holds()
        {
            try {
                ++givenBack;
                writeToNowhere();
            } catch (...) {
            }
        }
    };
    EXPECT_THROW(
        {
            const Holds holds;
            writeToNowhere();
        },
        dg::LayerFault);
    EXPECT_EQ(1, givenBack);
}

TEST_F(CrashReporterWinTest, UT33_AFaultBelowUsGoesToTheGameAsWithoutUs)
{
    bool caughtByUs = false;
    EXPECT_EQ(1, gameHandler(caughtByUs));
    EXPECT_FALSE(caughtByUs);
    EXPECT_FALSE(dg::layerFaulted());
    EXPECT_EQ(0u, files());
}

TEST_F(CrashReporterWinTest, UT33_AnUnhandledCrashIsReported)
{
    EXPECT_EQ(1, filterDirectly());
    EXPECT_FALSE(dg::layerFaulted());
    EXPECT_NE(std::string::npos, read(".txt").find("exception=0xC0000005"));
    EXPECT_EQ("MDMP", read(".dmp").substr(0, 4)) << "the fault is in this module";
}
