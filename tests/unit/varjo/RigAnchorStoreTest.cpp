// UT-12, the file half: "Press the centre key, save, reload" -> "Same rig pose within 0.1 mm; a
// damaged file is refused" (SR-04, SR-11). RigAnchorStore keeps the rig's centre in
// rig-anchor.json and tells the launcher how it stands in layer-state.json. The text form is in
// tests/unit/detection/RigAnchorTest.cpp. Written from RigAnchorStore.h and src/varjo/README.md
// ("The rig's centre"). The layer's use of it (UT-15) is in FrameHookSpacesTest.cpp.

#include <gtest/gtest.h>

#include "FrameHookTestSupport.hpp"
#include "LocalAppData.hpp"
#include "RigAnchor.h"
#include "RigAnchorStore.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using srxr::LayerState;
using srxr::RigAnchorStore;
using srxr::detection::Pose;

namespace
{
const Pose kFirst{{0.0f, 0.6f, 0.0f, 0.8f}, {-1.334f, 0.2f, 0.831f}};
const Pose kSecond{{0.0f, -0.28f, 0.0f, 0.96f}, {0.1f, 1.2345678f, -2.0f / 3.0f}};
const Pose kThird{{0.0f, 0.0f, 0.0f, 1.0f}, {3.0f, 0.0f, 1e-7f}};

void expectSame(const Pose& want, const std::optional<Pose>& got)
{
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(want.position.x, got->position.x);
    EXPECT_EQ(want.position.y, got->position.y);
    EXPECT_EQ(want.position.z, got->position.z);
    EXPECT_NEAR(want.orientation.x, got->orientation.x, 1e-6f);
    EXPECT_NEAR(want.orientation.y, got->orientation.y, 1e-6f);
    EXPECT_NEAR(want.orientation.z, got->orientation.z, 1e-6f);
    EXPECT_NEAR(want.orientation.w, got->orientation.w, 1e-6f);
}

// Both files in memory; the writer thread may use them.
struct Files {
    std::mutex mutex;
    srxr::RigAnchorRead read;  // what reading gives; a write puts its text here
    bool failWrites = false;
    std::vector<std::string> anchorWrites;  // failed ones included
    std::vector<std::string> stateWrites;
    std::vector<std::string> log;

    srxr::RigAnchorFile anchorFile()
    {
        srxr::RigAnchorFile f;
        f.pathForLog = "fake/rig-anchor.json";
        f.read = [this] {
            std::lock_guard<std::mutex> lock(mutex);
            return read;
        };
        f.write = [this](const std::string& text, std::string& error) {
            std::lock_guard<std::mutex> lock(mutex);
            anchorWrites.push_back(text);
            if (failWrites) {
                error = "UT-12 the disk is full";
                return false;
            }
            read.status = srxr::RigAnchorRead::Status::Ok;
            read.text = text;
            return true;
        };
        return f;
    }
    srxr::LayerStateFile stateFile()
    {
        srxr::LayerStateFile f;
        f.pathForLog = "fake/layer-state.json";
        f.write = [this](const std::string& text, std::string& error) {
            std::lock_guard<std::mutex> lock(mutex);
            stateWrites.push_back(text);
            if (failWrites) error = "UT-12 the disk is full";
            return !failWrites;
        };
        return f;
    }
    RigAnchorStore::LogSink sink()
    {
        return [this](const std::string& line) {
            std::lock_guard<std::mutex> lock(mutex);
            log.push_back(line);
        };
    }
    std::unique_ptr<RigAnchorStore> store() { return std::make_unique<RigAnchorStore>(anchorFile(), stateFile(), sink()); }
    size_t logged(const std::string& text) { return srxr_test::linesContaining(log, text).size(); }
};

LayerState stateOf(LayerState::Centre centre, bool running = true, const char* reason = "")
{
    LayerState s;
    s.running = running;
    s.centre = centre;
    s.reason = reason;
    return s;
}
}  // namespace

// ---- The store, with the files in memory -----------------------------------------------

TEST(RigAnchorStoreFile, UT12_SavedCentreIsLoadedByTheNextStore)
{
    Files files;
    auto first = files.store();
    RigAnchorStore::Loaded none = first->load();
    EXPECT_FALSE(none.anchor.has_value());
    EXPECT_FALSE(none.unusable) << "no file is not a damaged one";
    first->save(kFirst);
    first->poll();
    ASSERT_EQ(1u, files.anchorWrites.size());

    auto next = files.store();
    const RigAnchorStore::Loaded loaded = next->load();
    expectSame(kFirst, loaded.anchor);
    EXPECT_FALSE(loaded.unusable);
    first->poll();
    next->poll();
    EXPECT_EQ(1u, files.anchorWrites.size()) << "loading writes nothing, nor does a poll with nothing new";
}

TEST(RigAnchorStoreFile, UT12_LastOfQuickSavesWins)
{
    Files files;
    auto store = files.store();
    EXPECT_TRUE(store->trySave(kFirst));
    EXPECT_TRUE(store->trySave(kSecond));
    EXPECT_TRUE(store->trySave(kThird));
    EXPECT_TRUE(files.anchorWrites.empty()) << "trySave writes no file itself";
    store->poll();
    EXPECT_EQ(1u, files.anchorWrites.size());
    expectSame(kThird, files.store()->load().anchor);
}

TEST(RigAnchorStoreFile, UT12_LoadWritesWhatIsWaitingFirst)
{
    Files files;
    auto store = files.store();
    store->save(kFirst);
    expectSame(kFirst, store->load().anchor);
    EXPECT_EQ(1u, files.anchorWrites.size());
}

TEST(RigAnchorStoreFile, UT12_HandingOverOnTheFramePathAllocatesNothing)
{
    Files files;
    auto store = files.store();
    const LayerState state = stateOf(LayerState::Centre::Set);
    srxr_test::startCountingAllocations();
    bool taken = true;
    for (int i = 0; i < 10; ++i) taken = store->trySave(kFirst) && store->tryReport(state) && taken;
    EXPECT_EQ(0u, srxr_test::stopCountingAllocations());
    EXPECT_TRUE(taken);
}

TEST(RigAnchorStoreFile, UT12_TheThreadWritesAndStopFlushesAndIsSafeTwice)
{
    Files files;
    auto store = files.store();
    std::string error;
    ASSERT_TRUE(store->start(error)) << error;
    store->save(kFirst);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(files.mutex);
            if (!files.anchorWrites.empty()) break;
        }
        ASSERT_LT(std::chrono::steady_clock::now(), deadline) << "the thread never wrote";
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (int i = 0; i < 20; ++i) store->save(i % 2 == 0 ? kFirst : kThird);
    store->save(kSecond);
    store->report(stateOf(LayerState::Centre::Set));
    store->stop();
    expectSame(kSecond, files.store()->load().anchor);
    ASSERT_FALSE(files.stateWrites.empty());
    const size_t writes = files.anchorWrites.size();
    store->stop();
    EXPECT_EQ(writes, files.anchorWrites.size());
}

TEST(RigAnchorStoreFile, UT12_StopIsSafeWithoutAThread)
{
    Files files;
    auto store = files.store();
    store->stop();
    store->stop();
    store.reset();
    EXPECT_TRUE(files.anchorWrites.empty());
    EXPECT_TRUE(files.stateWrites.empty());
}

TEST(RigAnchorStoreFile, UT12_UnusableFileIsRefusedWithALineAndLeftAsItIs)
{
    struct Case {
        const char* name;
        srxr::RigAnchorRead::Status status;
        std::string text;
    };
    std::string damagedPose = *srxr::detection::anchorToText(kFirst);
    damagedPose.resize(damagedPose.size() / 2);
    const Case cases[] = {
        {"empty", srxr::RigAnchorRead::Status::Ok, ""},
        {"cut short", srxr::RigAnchorRead::Status::Ok, damagedPose},
        {"not JSON", srxr::RigAnchorRead::Status::Ok, "hello"},
        {"another version", srxr::RigAnchorRead::Status::Ok, R"({"version": 2, "position_m": [0, 0, 0], "orientation": [0, 0, 0, 1]})"},
        {"too long", srxr::RigAnchorRead::Status::Ok, std::string(srxr::detection::kMaxAnchorTextLength + 1, ' ')},
        {"can't be read", srxr::RigAnchorRead::Status::Failed, ""},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        Files files;
        files.read.status = c.status;
        files.read.text = c.text;
        files.read.error = c.status == srxr::RigAnchorRead::Status::Failed ? "UT-12 no access" : "";
        auto store = files.store();
        const RigAnchorStore::Loaded loaded = store->load();
        EXPECT_FALSE(loaded.anchor.has_value());
        EXPECT_TRUE(loaded.unusable);
        EXPECT_GE(files.log.size(), 1u);
        store->stop();
        store.reset();
        EXPECT_TRUE(files.anchorWrites.empty());

        // The next centre replaces it.
        store = files.store();
        store->load();
        store->save(kSecond);
        store->poll();
        expectSame(kSecond, files.store()->load().anchor);
    }
}

TEST(RigAnchorStoreFile, UT12_FailedWriteIsLoggedAndTheNextCentreIsWritten)
{
    Files files;
    auto store = files.store();
    files.failWrites = true;
    store->save(kFirst);
    store->poll();
    EXPECT_EQ(1u, files.anchorWrites.size());
    EXPECT_GE(files.logged("UT-12 the disk is full"), 1u);
    files.failWrites = false;
    store->save(kSecond);
    store->poll();
    expectSame(kSecond, files.store()->load().anchor);
}

// ---- What the launcher is told ---------------------------------------------------------

TEST(RigAnchorStoreState, UT15_TextOfEachState)
{
    const char* const kReason = "The saved rig centre can't be read.";
    EXPECT_EQ(R"({"version": 1, "session": "running", "centre": "needed", "reason": "The saved rig centre can't be read.", "menu": "on", "menu_reason": "", "process_id": 1234})" "\n",
        srxr::layerStateText(stateOf(LayerState::Centre::Needed, true, kReason), 1234));
    EXPECT_EQ(R"({"version": 1, "session": "running", "centre": "restored", "reason": "", "menu": "on", "menu_reason": "", "process_id": 1})" "\n",
        srxr::layerStateText(stateOf(LayerState::Centre::Restored), 1));
    EXPECT_EQ(R"({"version": 1, "session": "running", "centre": "set", "reason": "", "menu": "on", "menu_reason": "", "process_id": 4294967295})" "\n",
        srxr::layerStateText(stateOf(LayerState::Centre::Set), 4294967295u));
    EXPECT_EQ(R"({"version": 1, "session": "ended", "centre": "default", "reason": "", "menu": "on", "menu_reason": "", "process_id": 7})" "\n",
        srxr::layerStateText(stateOf(LayerState::Centre::Default, false), 7));
}

TEST(RigAnchorStoreState, UT15_AReasonWithQuotesAndBackslashesIsStillOneLineOfJson)
{
    // Not in the macro: MSVC's preprocessor trips over a raw string with \" there.
    const std::string want =
        R"({"version": 1, "session": "running", "centre": "off", "reason": "the \"compiler\" in C:\\Windows failed", "menu": "on", "menu_reason": "", "process_id": 5})";
    EXPECT_EQ(want + "\n", srxr::layerStateText(stateOf(LayerState::Centre::Off, true, "the \"compiler\" in C:\\Windows failed"), 5));
    const std::string text = srxr::layerStateText(stateOf(LayerState::Centre::Off, true, "a\nb\tc\x01"), 5);
    for (size_t i = 0; i + 1 < text.size(); ++i) EXPECT_GE(static_cast<unsigned char>(text[i]), 0x20u) << i;
}

TEST(RigAnchorStoreState, UT15_WrittenOnlyWhenItChangesAndAgainAfterAFailure)
{
    Files files;
    auto store = files.store();
    store->report(stateOf(LayerState::Centre::Needed, true, "a"));
    store->poll();
    store->report(stateOf(LayerState::Centre::Needed, true, "a"));
    store->poll();
    EXPECT_EQ(1u, files.stateWrites.size());
    store->report(stateOf(LayerState::Centre::Needed, true, "b"));
    store->poll();
    EXPECT_EQ(2u, files.stateWrites.size());
    EXPECT_TRUE(store->tryReport(stateOf(LayerState::Centre::Set)));
    EXPECT_TRUE(store->tryReport(stateOf(LayerState::Centre::Set, false)));
    store->poll();
    ASSERT_EQ(3u, files.stateWrites.size()) << "two in quick succession: the last";
    EXPECT_NE(std::string::npos, files.stateWrites.back().find("\"ended\""));

    files.failWrites = true;
    store->report(stateOf(LayerState::Centre::Restored));
    store->poll();
    EXPECT_GE(files.logged("UT-12 the disk is full"), 1u);
    files.failWrites = false;
    const size_t before = files.stateWrites.size();
    store->report(stateOf(LayerState::Centre::Restored));  // the same: the last write failed, so it isn't there yet
    store->poll();
    EXPECT_EQ(before + 1, files.stateWrites.size());
    EXPECT_TRUE(files.anchorWrites.empty());
}

namespace
{
srxr::MenuState menuOff(const char* reason)
{
    srxr::MenuState m;
    m.on = false;
    std::snprintf(m.reason, sizeof(m.reason), "%s", reason);
    return m;
}
}  // namespace

TEST(RigAnchorStoreState, UT15_TextWithTheMenuOffIsStillOneLineOfJson)
{
    const std::string want = R"({"version": 1, "session": "running", "centre": "set", "reason": "", "menu": "off", )"
                             R"("menu_reason": "no \"d3d\" in C:\\Windows.", "process_id": 5})";
    EXPECT_EQ(want + "\n", srxr::layerStateText(stateOf(LayerState::Centre::Set), 5, menuOff("no \"d3d\" in C:\\Windows.")));
    const std::string text = srxr::layerStateText(stateOf(LayerState::Centre::Set), 5, menuOff("a\nb\tc\x01"));
    for (size_t i = 0; i + 1 < text.size(); ++i) EXPECT_GE(static_cast<unsigned char>(text[i]), 0x20u) << i;

    srxr::MenuState on = menuOff("left over");
    on.on = true;
    EXPECT_NE(std::string::npos, srxr::layerStateText(stateOf(LayerState::Centre::Set), 5, on).find(R"("menu": "on", "menu_reason": "", )"));
}

TEST(RigAnchorStoreState, UT15_TheMenuWaitsForTheFirstReportThenIsWrittenAtOnce)
{
    const auto text = [](LayerState::Centre centre, bool running, const srxr::MenuState& menu) {
        // The process id is the store's own; the rest must be this.
        const std::string all = srxr::layerStateText(stateOf(centre, running), 1, menu);
        return all.substr(0, all.find("\"process_id\""));
    };
    const auto last = [](const Files& files) { return files.stateWrites.back().substr(0, files.stateWrites.back().find("\"process_id\"")); };
    Files files;
    auto store = files.store();
    store->reportMenu(menuOff("UT-15 one."));
    store->poll();
    EXPECT_TRUE(files.stateWrites.empty()) << "no session yet";
    store->report(stateOf(LayerState::Centre::Set));
    store->poll();
    ASSERT_EQ(1u, files.stateWrites.size()) << "both in one write";
    EXPECT_EQ(text(LayerState::Centre::Set, true, menuOff("UT-15 one.")), last(files));

    store->reportMenu(menuOff("UT-15 one."));
    store->poll();
    EXPECT_EQ(1u, files.stateWrites.size()) << "nothing new";
    EXPECT_TRUE(store->tryReportMenu(srxr::MenuState{}));
    store->poll();
    ASSERT_EQ(2u, files.stateWrites.size());
    EXPECT_EQ(text(LayerState::Centre::Set, true, {}), last(files));

    // A centre that is still waiting isn't lost, nor the menu with a new centre.
    store->report(stateOf(LayerState::Centre::Restored));
    EXPECT_TRUE(store->tryReportMenu(menuOff("UT-15 two.")));
    store->poll();
    ASSERT_EQ(3u, files.stateWrites.size());
    EXPECT_EQ(text(LayerState::Centre::Restored, true, menuOff("UT-15 two.")), last(files));
    store->report(stateOf(LayerState::Centre::Restored, false));
    store->poll();
    ASSERT_EQ(4u, files.stateWrites.size());
    EXPECT_EQ(text(LayerState::Centre::Restored, false, menuOff("UT-15 two.")), last(files));

    // After the end: with the next session's first report.
    store->reportMenu(srxr::MenuState{});
    store->poll();
    EXPECT_EQ(4u, files.stateWrites.size());
    store->report(stateOf(LayerState::Centre::Default));
    store->poll();
    ASSERT_EQ(5u, files.stateWrites.size());
    EXPECT_EQ(text(LayerState::Centre::Default, true, {}), last(files));
}

TEST(RigAnchorStoreState, UT15_ReportingTheMenuOnTheFramePathAllocatesNothing)
{
    Files files;
    auto store = files.store();
    store->report(stateOf(LayerState::Centre::Set));
    const srxr::MenuState off = menuOff("UT-15 off.");
    srxr_test::startCountingAllocations();
    bool taken = true;
    for (int i = 0; i < 10; ++i) taken = store->tryReportMenu(off) && taken;
    EXPECT_EQ(0u, srxr_test::stopCountingAllocations());
    EXPECT_TRUE(taken);
}

TEST(RigAnchorStoreState, UT15_WithoutAStateFileOnlyTheCentreIsKept)
{
    Files files;
    RigAnchorStore store(files.anchorFile(), srxr::LayerStateFile{}, files.sink());
    store.report(stateOf(LayerState::Centre::Set));
    store.save(kFirst);
    store.poll();
    store.stop();
    EXPECT_EQ(1u, files.anchorWrites.size());
}

// ---- The real files --------------------------------------------------------------------

#if defined(_WIN32)
namespace
{
std::string slurp(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}
size_t filesUnder(const fs::path& folder)
{
    size_t n = 0;
    for (const auto& e : fs::recursive_directory_iterator(folder)) n += e.is_regular_file() ? 1 : 0;
    return n;
}
}  // namespace

TEST(RigAnchorStoreSystemFile, UT12_KeptInTheConfigFolderAlsoWithANonAsciiName)
{
    for (const wchar_t* name : {L"plain", L"J\u00f6rg \u65e5\u672c \u017elu\u0165"}) {
        srxr_test::TempDir dir;
        const fs::path root = dir.path() / name;
        fs::create_directories(root);
        const srxr_test::LocalAppData redirect(root.c_str());
        std::vector<std::string> log;
        const auto sink = [&log](const std::string& line) { log.push_back(line); };
        const fs::path anchorPath = root / "SimRacingXR" / "config" / "rig-anchor.json";
        const fs::path statePath = root / "SimRacingXR" / "layer-state.json";
        {
            RigAnchorStore store(srxr::systemRigAnchorFile(), srxr::systemLayerStateFile(), sink);
            EXPECT_FALSE(store.load().unusable);
            for (const Pose& p : {kFirst, kSecond}) {  // the second replaces a file that is there
                store.save(p);
                store.report(stateOf(LayerState::Centre::Set));
                store.poll();
            }
        }
        ASSERT_TRUE(fs::is_regular_file(anchorPath));
        ASSERT_TRUE(fs::is_regular_file(statePath));
        EXPECT_EQ(2u, filesUnder(root)) << "no temp file left";
        EXPECT_EQ(srxr::detection::anchorToText(kSecond).value(), slurp(anchorPath));

        RigAnchorStore next(srxr::systemRigAnchorFile(), srxr::systemLayerStateFile(), sink);
        expectSame(kSecond, next.load().anchor);
    }
}

TEST(RigAnchorStoreSystemFile, UT12_DamagedAndOversizedFilesAreLeftAsTheyAre)
{
    srxr_test::TempDir dir;
    const srxr_test::LocalAppData redirect(dir.path().c_str());
    const fs::path anchorPath = dir.path() / "SimRacingXR" / "config" / "rig-anchor.json";
    fs::create_directories(anchorPath.parent_path());
    for (const std::string& text : {std::string("{\"version\": 1, \"posi"), std::string(3 * 1024 * 1024, 'x')}) {
        srxr_test::writeTextFile(anchorPath, text);
        {
            std::vector<std::string> log;
            RigAnchorStore store(srxr::systemRigAnchorFile(), srxr::LayerStateFile{}, [&log](const std::string& l) { log.push_back(l); });
            const RigAnchorStore::Loaded loaded = store.load();
            EXPECT_TRUE(loaded.unusable);
            EXPECT_FALSE(loaded.anchor.has_value());
            EXPECT_GE(log.size(), 1u);
        }
        EXPECT_TRUE(text == slurp(anchorPath));
        EXPECT_EQ(1u, filesUnder(dir.path()));
    }
}

TEST(RigAnchorStoreSystemFile, UT12_WithoutLocalAppDataNothingIsReadOrWritten)
{
    const srxr_test::LocalAppData unset(nullptr);
    const srxr::RigAnchorFile anchor = srxr::systemRigAnchorFile();
    const srxr::LayerStateFile state = srxr::systemLayerStateFile();
    ASSERT_TRUE(anchor.read != nullptr && anchor.write != nullptr && state.write != nullptr);
    EXPECT_EQ(srxr::RigAnchorRead::Status::Missing, anchor.read().status);
    std::string error;
    EXPECT_FALSE(anchor.write("x", error));
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_FALSE(state.write("x", error));
    EXPECT_FALSE(error.empty());

    std::vector<std::string> log;
    RigAnchorStore store(anchor, state, [&log](const std::string& l) { log.push_back(l); });
    const RigAnchorStore::Loaded loaded = store.load();
    EXPECT_FALSE(loaded.anchor.has_value());
    EXPECT_FALSE(loaded.unusable) << "no folder counts as never set up";
    store.save(kFirst);
    store.poll();
    EXPECT_GE(log.size(), 1u) << "the log says the centre isn't kept";
}
#endif
