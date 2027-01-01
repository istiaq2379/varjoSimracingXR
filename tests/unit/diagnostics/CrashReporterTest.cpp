// UT-33 CrashReporter, the portable part (M19; SR-16), written from CrashReporter.h and
// docs/v-model/diagnostics.md: what the record says, the file names, and how many are kept.
// CrashReporterWinTest.cpp makes real faults, on Windows.

#include <gtest/gtest.h>

#include "CrashReporter.h"

#include <filesystem>
#include <fstream>
#include <set>

namespace dg = srxr::diagnostics;
namespace fs = std::filesystem;

namespace
{
std::string record(const dg::CrashWhat& what, std::size_t size = 32 * 1024)
{
    std::string text(size, '?');
    text.resize(dg::formatCrashRecord(what, text.data(), size));
    return text;
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

dg::CrashSetup setup(const std::string& program = "iRacing")
{
    dg::CrashSetup s;
    s.program = program;
    s.fileStamp = "20270101-120000";
    s.date = "2027-01-01T11:00:00Z";
    return s;
}
}  // namespace

TEST(CrashReporterTest, UT33_TheRecordSaysWhereAndWhat)
{
    dg::setCrashSetupForTesting(setup());
    dg::setCrashFact(dg::CrashFact::Runtime, "Varjo 4.10.0");
    dg::setCrashFact(dg::CrashFact::State, "mode mask");
    dg::keepLogLine("first line");
    dg::keepLogLine("second line");
    dg::CrashWhat what;
    what.code = 0xC0000005;
    what.address = 0x7FF612345678;
    what.module = "SimRacingXR_Layer.dll";
    what.offset = 0x1A2B;
    what.thread = 77;
    what.ours = true;
    what.dump = "the.dmp";
    const std::string text = record(what);
    for (const char* part : {"commit=", "program=iRacing", "started=2027-01-01T11:00:00Z", "fault_in=SimRacingXR", "exception=0xC0000005",
             "address=0x00007FF612345678", "module=SimRacingXR_Layer.dll+0x1A2B", "thread=77", "openxr_runtime=Varjo 4.10.0", "state=mode mask",
             "dump=the.dmp", "counters: frames_seen=", "first line\n  second line\n"}) {
        EXPECT_TRUE(has(text, part)) << part << " in\n" << text;
    }
    what.ours = false;
    EXPECT_TRUE(has(record(what), "fault_in=the game"));
}

TEST(CrashReporterTest, UT33_TheLastLinesAreKeptAndLongOnesCut)
{
    dg::setCrashSetupForTesting(setup());
    for (int i = 0; i < 100; ++i) dg::keepLogLine(("line " + std::to_string(i) + ".").c_str());
    dg::keepLogLine(std::string(5000, 'x').c_str());
    const std::string text = record({});
    EXPECT_FALSE(has(text, "line 60."));
    EXPECT_TRUE(has(text, "line 61."));
    EXPECT_TRUE(has(text, "line 99."));
    EXPECT_TRUE(has(text, std::string(383, 'x') + "\n"));
}

TEST(CrashReporterTest, UT33_ASmallBufferIsNeverOverrun)
{
    dg::setCrashSetupForTesting(setup(std::string(1000, 'p')));
    for (std::size_t size : {1u, 2u, 50u, 200u, 400u}) {
        std::string guarded(size + 8, '#');
        const std::size_t length = dg::formatCrashRecord({}, guarded.data(), size);
        EXPECT_LT(length, size);
        EXPECT_EQ('\0', guarded[length]);
        EXPECT_EQ("########", guarded.substr(size));
    }
}

TEST(CrashReporterTest, UT33_FileNamesAreSafe)
{
    EXPECT_EQ("SimRacingXR_Crash_20270101-120000_iRacing", dg::crashFileStem(setup()));
    EXPECT_EQ("SimRacingXR_Crash_20270101-120000_..evilLeMans", dg::crashFileStem(setup("../evil\\Le Mans:*")));
    EXPECT_EQ("SimRacingXR_Crash_20270101-120000_unknown", dg::crashFileStem(setup("\xE8\xBD\xAE")));
}

TEST(CrashReporterTest, UT33_TheOldestCrashesGoAndNothingElse)
{
    const fs::path folder = fs::temp_directory_path() / "srxr-ut33-keep";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto put = [&](const std::string& name) { std::ofstream(folder / name) << "x"; };
    for (const char* stamp : {"20270103", "20270101", "20270102"}) {
        put(std::string(dg::kCrashPrefix) + stamp + "_a.txt");
        put(std::string(dg::kCrashPrefix) + stamp + "_a.dmp");
    }
    put(std::string(dg::kCrashPrefix) + "20270104_b.txt");  // a crash of the game: no dump
    put("SimRacingXR_Layer.log");
    put(std::string(dg::kCrashPrefix) + "notes.md");
    dg::removeOldCrashes(folder, 3);
    std::set<std::string> left;
    for (const auto& entry : fs::directory_iterator(folder)) left.insert(entry.path().filename().string());
    EXPECT_TRUE(left == (std::set<std::string>{"SimRacingXR_Crash_20270103_a.txt", "SimRacingXR_Crash_20270103_a.dmp", "SimRacingXR_Crash_20270104_b.txt",
                            "SimRacingXR_Layer.log", "SimRacingXR_Crash_notes.md"}));
    dg::removeOldCrashes(folder / "not there", 3);
    fs::remove_all(folder);
}
