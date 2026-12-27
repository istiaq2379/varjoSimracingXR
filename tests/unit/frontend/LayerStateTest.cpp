// UT-39, reading what the layer in the game says about the rig's centre
// (src/frontend/HeadsetMenu/LayerState.h; SR-04, SR-19, IF-08). Written from that header,
// the README and src/varjo/README.md ("The files"), not from the .cpp file. The round trip
// uses the layer's own writer, layerStateText (src/varjo/FrameHook/RigAnchorStore.h).

#include <gtest/gtest.h>

#include "LayerState.h"
#include "RigAnchorStore.h"

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace menu = srxr::frontend::menu;
namespace fs = std::filesystem;
using menu::Centre;
using menu::parseLayerState;

namespace
{
bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string text(const std::string& centre, const std::string& reason = "", const std::string& session = "running")
{
    return "{\"version\": 1, \"session\": \"" + session + "\", \"centre\": \"" + centre + "\", \"reason\": \"" + reason +
           "\", \"menu\": \"on\", \"menu_reason\": \"\", \"process_id\": 1234}\n";
}
menu::LayerState state(Centre centre, const std::string& reason = "")
{
    menu::LayerState s;
    s.running = true;
    s.centre = centre;
    s.reason = reason;
    s.processId = 1234;
    return s;
}
}  // namespace

TEST(LayerStateText, UT39_WhatTheLayerWritesIsWhatTheLauncherReads)
{
    using Written = srxr::LayerState::Centre;
    const std::pair<Written, Centre> centres[] = {{Written::Restored, Centre::Restored}, {Written::Set, Centre::Set}, {Written::Needed, Centre::Needed},
        {Written::Off, Centre::Off}, {Written::Default, Centre::Default}};
    for (const auto& c : centres) {
        for (const bool running : {true, false}) {
            for (const char* reason : {"", "The saved rig centre can't be read.", "\"d3dcompiler_47.dll\" isn't in C:\\Windows\\System32"}) {
                srxr::LayerState written;
                written.centre = c.first;
                written.running = running;
                written.reason = reason;
                const std::string file = srxr::layerStateText(written, 4000000000u);
                SCOPED_TRACE(file);
                const std::optional<menu::LayerState> read = parseLayerState(file);
                ASSERT_TRUE(read.has_value());
                EXPECT_EQ(running, read->running);
                EXPECT_EQ(c.second, read->centre);
                // Only these two have a reason (src/varjo/README.md, "The files").
                const bool hasReason = c.second == Centre::Needed || c.second == Centre::Off;
                EXPECT_EQ(hasReason ? reason : "", read->reason);
                EXPECT_EQ(4000000000u, read->processId);
            }
        }
    }
}

TEST(LayerStateText, UT39_TheMenusStateReadsBackFromWhatTheLayerWrites)
{
    for (const bool on : {true, false}) {
        for (const char* reason : {"", "The headset menu can't start in this game: UT-39.", "no \"d3dcompiler_47.dll\" in C:\\Windows."}) {
            srxr::LayerState written;
            written.centre = srxr::LayerState::Centre::Needed;
            written.running = true;
            written.reason = "UT-39 centre.";
            srxr::MenuState menuState;
            menuState.on = on;
            std::snprintf(menuState.reason, sizeof(menuState.reason), "%s", reason);
            const std::string file = srxr::layerStateText(written, 77, menuState);
            SCOPED_TRACE(file);
            const std::optional<menu::LayerState> read = parseLayerState(file);
            ASSERT_TRUE(read.has_value());
            EXPECT_EQ(on, read->menuOn);
            EXPECT_EQ(on ? "" : reason, read->menuReason);
            EXPECT_EQ("UT-39 centre.", read->reason);
            EXPECT_EQ(77u, read->processId);
        }
    }
}

TEST(LayerStateText, UT39_TheMenuFieldIsOnWhenMissingAndOnlyOnOrOff)
{
    const auto with = [](const std::string& fields) {
        return parseLayerState("{\"version\": 1, \"session\": \"running\", \"centre\": \"set\", " + fields + "\"process_id\": 5}");
    };
    const auto missing = with("");
    ASSERT_TRUE(missing.has_value()) << "written by an older layer";
    EXPECT_TRUE(missing->menuOn);
    EXPECT_EQ("", missing->menuReason);
    const auto on = with("\"menu\": \"on\", ");
    ASSERT_TRUE(on.has_value());
    EXPECT_TRUE(on->menuOn);
    const auto off = with("\"menu\": \"off\", ");
    ASSERT_TRUE(off.has_value());
    EXPECT_FALSE(off->menuOn);
    EXPECT_EQ("", off->menuReason);
    const auto why = with("\"menu\": \"off\", \"menu_reason\": \"UT-39 why.\", ");
    ASSERT_TRUE(why.has_value());
    EXPECT_EQ("UT-39 why.", why->menuReason);
    EXPECT_FALSE(*missing == *off);
    EXPECT_FALSE(*off == *why) << "a new reason is a change";
    for (const char* value : {"\"maybe\"", "\"Off\"", "\"\"", "false", "true", "0", "null", "[]", "{}"}) {
        EXPECT_FALSE(with(std::string("\"menu\": ") + value + ", ").has_value()) << value;
    }
}

TEST(LayerStateText, UT39_TheMenusTextIsTheLayersReasonOrOneOfItsOwn)
{
    menu::LayerState s = state(Centre::Set);
    EXPECT_FALSE(menu::menuOff(s));
    EXPECT_EQ("", menu::menuOffText(s));
    s.menuOn = false;
    EXPECT_TRUE(menu::menuOff(s));
    EXPECT_EQ("The menu can't be shown in this game.", menu::menuOffText(s));
    s.menuReason = "UT-39 a full sentence.";
    EXPECT_EQ("UT-39 a full sentence.", menu::menuOffText(s));
    s.running = false;
    EXPECT_FALSE(menu::menuOff(s));
    EXPECT_EQ("", menu::menuOffText(s));
    EXPECT_FALSE(menu::menuOff(std::nullopt));
    EXPECT_EQ("", menu::menuOffText(std::nullopt));
}

TEST(LayerStateText, UT39_UnusableTextIsNoState)
{
    const std::string good = text("needed", "why");
    ASSERT_TRUE(parseLayerState(good).has_value());
    const auto with = [&](const std::string& from, const std::string& to) {
        std::string t = good;
        const std::size_t at = t.find(from);
        EXPECT_NE(std::string::npos, at) << from;
        return t.replace(at, from.size(), to);
    };
    const std::vector<std::string> bad = {
        "", " ", "null", "[]", "hello", good.substr(0, good.size() / 2), good.substr(0, good.size() - 2),
        with("\"version\": 1", "\"version\": 2"), with("\"version\": 1", "\"version\": \"1\""), with("\"version\": 1, ", ""),
        with("\"running\"", "\"paused\""), with("\"running\"", "1"), with("\"session\": \"running\", ", ""),
        with("\"needed\"", "\"lost\""), with("\"needed\"", "\"Needed\""), with("\"needed\"", "null"), with("\"centre\": \"needed\", ", ""),
        with("1234", "-1"), with("1234", "1.5"), with("1234", "4294967296"), with("1234", "\"1234\""), with(", \"process_id\": 1234", ""),
    };
    for (const std::string& t : bad) EXPECT_FALSE(parseLayerState(t).has_value()) << t;
}

TEST(LayerStateText, UT39_AReasonMayBeMissingAndOtherFieldsAreIgnored)
{
    for (const char* centre : {"needed", "off"}) {
        const std::optional<menu::LayerState> read =
            parseLayerState(std::string("{\"new\": [1, {}], \"process_id\": 5, \"centre\": \"") + centre + "\", \"session\": \"running\", \"version\": 1}");
        ASSERT_TRUE(read.has_value()) << centre;
        EXPECT_EQ("", read->reason);
        EXPECT_EQ(5u, read->processId);
    }
}

TEST(LayerStateText, UT39_OnlyNeededAsksForARecenter)
{
    EXPECT_TRUE(menu::centreNeeded(state(Centre::Needed)));
    EXPECT_FALSE(menu::centreNeeded(std::nullopt));
    menu::LayerState ended = state(Centre::Needed);
    ended.running = false;
    EXPECT_FALSE(menu::centreNeeded(ended));
    for (const Centre c : {Centre::Restored, Centre::Set, Centre::Default, Centre::Off}) EXPECT_FALSE(menu::centreNeeded(state(c)));

    EXPECT_TRUE(menu::maskingOff(state(Centre::Off)));
    EXPECT_FALSE(menu::maskingOff(state(Centre::Needed)));
    EXPECT_FALSE(menu::maskingOff(std::nullopt));

    const std::string needed = menu::centreText(state(Centre::Needed, "UT-39 why."), "Ctrl+Alt+Home");
    EXPECT_TRUE(contains(needed, "Sit in your driving position and press Ctrl+Alt+Home")) << needed;
    EXPECT_TRUE(contains(needed, "UT-39 why."));
    EXPECT_FALSE(contains(menu::centreText(state(Centre::Needed), ""), "press .")) << "no recenter hotkey: another way is named";

    for (const char* reason : {"", "UT-39 why."}) {
        const std::string off = menu::centreText(state(Centre::Off, reason), "Ctrl+Alt+Home");
        EXPECT_TRUE(contains(off, "No masks in this game.")) << off;
        EXPECT_TRUE(contains(off, reason));
        EXPECT_FALSE(contains(off, "Ctrl+Alt+Home"));
        EXPECT_FALSE(contains(off, "ecenter"));
    }
}

TEST(LayerStatePath, UT39_InTheDataFolderAndEmptyWithoutOne)
{
    EXPECT_EQ(fs::path("data") / "SimRacingXR" / "layer-state.json", menu::layerStatePath("data"));
    EXPECT_TRUE(menu::layerStatePath({}).empty());
}

namespace
{
class LayerStateReaderTest : public ::testing::Test
{
protected:
    std::optional<std::string> file;
    std::vector<std::uint32_t> running = {1234};
    std::vector<fs::path> asked;
    int processChecks = 0;
    menu::LayerStateReader reader{"data/layer-state.json",
        [this](const fs::path& f) {
            asked.push_back(f);
            return file;
        },
        [this](std::uint32_t pid) {
            ++processChecks;
            for (const std::uint32_t r : running) {
                if (r == pid) return true;
            }
            return false;
        }};
};
}  // namespace

TEST_F(LayerStateReaderTest, UT39_FollowsTheFile)
{
    EXPECT_FALSE(reader.poll().has_value());
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(fs::path("data/layer-state.json"), asked[0]);
    file = text("needed", "why");
    ASSERT_TRUE(reader.poll().has_value());
    EXPECT_TRUE(state(Centre::Needed, "why") == *reader.state());
    file = text("set");
    ASSERT_TRUE(reader.poll().has_value());
    EXPECT_EQ(Centre::Set, reader.state()->centre);
    file = "{\"vers";
    EXPECT_FALSE(reader.poll().has_value());
    EXPECT_FALSE(reader.state().has_value());
    file = text("off", "why");
    ASSERT_TRUE(reader.poll().has_value());
    EXPECT_EQ(Centre::Off, reader.state()->centre);
    file.reset();
    EXPECT_FALSE(reader.poll().has_value());
}

TEST_F(LayerStateReaderTest, UT39_AGameThatIsGoneLeavesNoStateAndIsNotLookedForAgain)
{
    file = text("needed");
    ASSERT_TRUE(reader.poll().has_value());
    running.clear();  // it crashed: the file still says running
    EXPECT_FALSE(reader.poll().has_value());
    const int checks = processChecks;
    running = {1234};  // another program with its id
    for (int i = 0; i < 5; ++i) EXPECT_FALSE(reader.poll().has_value());
    EXPECT_EQ(checks, processChecks);
    file = text("needed", "a new game start");
    EXPECT_TRUE(reader.poll().has_value());
}
