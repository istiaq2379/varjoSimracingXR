// UT-44 LaunchProfile (M8d; UR-08, SR-09, SR-14), written from LaunchProfile.h and srxr's
// help: choosing a rig, wheel, button box and masks by id, name or last word, and when srxr
// writes them.

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "LaunchProfile.h"
#include "SrxrCli.h"

#include <map>

namespace
{
using namespace srxr::frontend::cli;
namespace cfg = srxr::config;
namespace fs = std::filesystem;
using srxr::frontend::maskswitch::MaskSwitches;

cfg::RigConfig twoRigs()
{
    cfg::RigConfig rig;
    std::string error;
    EXPECT_TRUE(cfg::rigFromJson(cfg::json::parse(cfg::embeddedDefault("rig.json")).value, rig, error)) << error;
    cfg::DeviceConfig gt = rig.rigs[0].wheels[0];
    gt.id = "gt";
    gt.name = "GT Wheel";
    rig.rigs[0].wheels.push_back(gt);
    cfg::RigProfile b = rig.rigs[0];
    b.id = "rig_b";
    b.name = "Rig B";
    b.masks[0].id = "footwell";
    b.masks[0].name = "Footwell";
    b.masks[0].enabled = true;
    rig.rigs.push_back(b);
    return rig;
}

TEST(LaunchProfileTest, UT44_ARigAndWheelByIdNameOrLastWord)
{
    for (const char* name : {"rig_b", "Rig B", "rig b", "B", "b"}) {
        cfg::RigConfig rig = twoRigs();
        MaskSwitches switches;
        const ProfileChange change = applyProfile({name, "", "", {}}, rig, switches);
        EXPECT_EQ("", change.error) << name;
        EXPECT_EQ("rig_b", rig.activeRig) << name;
        EXPECT_EQ(std::vector<std::string>{"rig: Rig B (rig_b)"}, change.lines);
    }
    cfg::RigConfig rig = twoRigs();
    MaskSwitches switches;
    EXPECT_EQ("", applyProfile({"B", "gt", "none", {}}, rig, switches).error);
    EXPECT_EQ("gt", *rig.rigs[1].activeWheel);
    EXPECT_FALSE(rig.rigs[1].activeButtonBox.has_value());
    EXPECT_EQ("wheel_1", *rig.rigs[0].activeWheel);
    EXPECT_EQ("", applyProfile({"", "1", "1", {}}, rig, switches).error);
    EXPECT_EQ("wheel_1", *rig.rigs[1].activeWheel);
    EXPECT_EQ("box_1", *rig.rigs[1].activeButtonBox);
}

TEST(LaunchProfileTest, UT44_MasksOfTheChosenRig)
{
    cfg::RigConfig rig = twoRigs();
    MaskSwitches switches;
    const ProfileChange change = applyProfile({"B", "", "", {{"footwell", false}, {"rim", true}, {"button_box", false}}}, rig, switches);
    EXPECT_EQ("", change.error);
    EXPECT_FALSE(rig.rigs[1].masks[0].enabled);
    EXPECT_TRUE(rig.rigs[1].wheels[0].masks[0].enabled);
    EXPECT_FALSE(switches.buttonBox);
    EXPECT_TRUE(switches.cabin);
    EXPECT_EQ(4u, change.lines.size());
}

TEST(LaunchProfileTest, UT44_WhatIsntThereChangesNothing)
{
    const cfg::RigConfig before = twoRigs();
    for (const ProfileChoice& choice : {ProfileChoice{"C", "", "", {}}, ProfileChoice{"B", "9", "", {}}, ProfileChoice{"B", "", "x", {}},
                                        ProfileChoice{"B", "", "", {{"cabin", false}, {"test_box", false}}}}) {
        cfg::RigConfig rig = before;
        MaskSwitches switches;
        const ProfileChange change = applyProfile(choice, rig, switches);
        EXPECT_NE("", change.error);
        EXPECT_TRUE(change.lines.empty());
        EXPECT_TRUE(rig == before);
        EXPECT_TRUE(switches == MaskSwitches{});
    }
    cfg::RigConfig rig = before;
    MaskSwitches switches;
    EXPECT_NE(std::string::npos, applyProfile({"C", "", "", {}}, rig, switches).error.find("Rig B (rig_b)"));
    rig.rigs[1].name = "Other A";
    EXPECT_NE(std::string::npos, applyProfile({"A", "", "", {}}, rig, switches).error.find("write its id"));
}

TEST(LaunchProfileTest, UT44_MaskOnOrOff)
{
    MaskChoice choice;
    std::string error;
    EXPECT_TRUE(parseMaskChoice("footwell=off", choice, error));
    EXPECT_EQ("footwell", choice.mask);
    EXPECT_FALSE(choice.on);
    EXPECT_TRUE(parseMaskChoice("rim=ON", choice, error));
    EXPECT_TRUE(choice.on);
    for (const char* bad : {"footwell", "=off", "footwell=", "footwell=maybe"}) EXPECT_FALSE(parseMaskChoice(bad, choice, error)) << bad;
}

// The whole program: a game that is there, a registered layer, and files kept in memory.
struct Platform final : CliPlatform {
    fs::path root = fs::temp_directory_path() / "srxr_ut44";
    std::map<std::string, std::string> files;
    std::string text;
    int starts = 0;
    bool writes = true;

    fs::path config(const char* name) const { return root / "data" / "SimRacingXR" / "config" / name; }
    Platform()
    {
        const std::string exe = srxr::frontend::pathToUtf8((root / "game.exe").lexically_normal());
        files[key(root / "exe" / "config" / "launcher.json")] =
            R"({"version": 1, "games": [{"id": "sim", "name": "Sim", "exeCandidates": [")" + escaped(exe) + R"("]}]})";
        files[key(root / "game.exe")] = "";
        files[key(config("rig.json"))] = cfg::rigToJson(twoRigs());
    }
    static std::string escaped(const std::string& s)
    {
        std::string out;
        for (const char c : s) out += c == '\\' ? std::string("\\\\") : std::string(1, c);
        return out;
    }
    static std::string key(const fs::path& p) { return p.lexically_normal().generic_string(); }
    cfg::RigConfig rig()
    {
        cfg::RigConfig out;
        std::string error;
        EXPECT_TRUE(cfg::rigFromJson(cfg::json::parse(files[key(config("rig.json"))]).value, out, error)) << error;
        return out;
    }

    std::vector<std::string> environment() override { return {}; }
    fs::path exeDir() override { return root / "exe"; }
    fs::path dataRoot() override { return root / "data"; }
    fs::path absolute(const fs::path& p) override { return p; }
    bool isFile(const fs::path& f) override { return files.count(key(f)) != 0; }
    std::optional<std::string> readFile(const fs::path& f) override
    {
        const auto found = files.find(key(f));
        return found == files.end() ? std::nullopt : std::optional(found->second);
    }
    std::vector<std::string> runningProcesses(bool& ok) override
    {
        ok = true;
        return {};
    }
    std::optional<srxr::openxr::RegistrationStatus> registration(const fs::path&) override { return std::nullopt; }
    bool setRegistered(const fs::path&, bool, std::string&) override { return true; }
    std::vector<std::string> globalEnvironmentWarnings(const srxr::frontend::LayerVariables&) override { return {}; }
    std::string utcNow() override { return "2027-01-01T00:00:00Z"; }
    bool start(const LaunchPlan&, std::uint32_t& id, std::string&) override
    {
        ++starts;
        id = 1;
        return true;
    }
    bool writeLines(const fs::path&, const std::vector<std::string>&, std::string&) override { return true; }
    bool replaceText(const fs::path& f, const std::string& t, std::string& error) override
    {
        if (!writes) {
            error = "disk full";
            return false;
        }
        files[key(f)] = t;
        return true;
    }
    void out(const std::string& t) override { text += t; }
    void err(const std::string& t) override { text += t; }
};

int run(Platform& platform, std::vector<std::string> more)
{
    std::vector<std::string> args{"launch", "sim", "--no-layer"};
    args.insert(args.end(), more.begin(), more.end());
    platform.text.clear();
    return runCli(args, platform, {"1", "c", "b"});
}

TEST(LaunchProfileTest, UT44_SrxrSavesTheChoiceAndStarts)
{
    Platform platform;
    EXPECT_EQ(kExitOk, run(platform, {"--rig", "B", "--wheel=gt", "--mask", "footwell=off", "--mask", "cabin=off"})) << platform.text;
    EXPECT_EQ(1, platform.starts);
    EXPECT_EQ("rig_b", platform.rig().activeRig);
    EXPECT_EQ("gt", *platform.rig().rigs[1].activeWheel);
    EXPECT_FALSE(platform.rig().rigs[1].masks[0].enabled);
    const auto switches = srxr::frontend::maskswitch::parseSwitches(platform.files[Platform::key(platform.config("mask-switches.cfg"))]);
    ASSERT_TRUE(switches.switches.has_value());
    EXPECT_FALSE(switches.switches->cabin);
    EXPECT_NE(std::string::npos, platform.text.find("wheel: GT Wheel (gt)")) << platform.text;
}

TEST(LaunchProfileTest, UT44_NothingIsWrittenUnlessTheGameStarts)
{
    Platform platform;
    const auto before = platform.files;
    EXPECT_EQ(kExitOk, run(platform, {"--rig", "B", "--dry-run"}));
    EXPECT_NE(std::string::npos, platform.text.find("rig: Rig B")) << platform.text;
    EXPECT_EQ(kExitUsage, run(platform, {"--rig", "C"}));
    EXPECT_EQ(kExitUsage, run(platform, {"--mask", "footwell"}));
    EXPECT_EQ(kExitRefused, run(platform, {"--rig", "B", "--exe", "nowhere.exe"}));
    platform.writes = false;
    EXPECT_EQ(kExitRefused, run(platform, {"--rig", "B"}));
    EXPECT_NE(std::string::npos, platform.text.find("disk full")) << platform.text;
    EXPECT_TRUE(before == platform.files);
    EXPECT_EQ(0, platform.starts);
}

TEST(LaunchProfileTest, UT44_ADamagedRigFileIsNeverReplaced)
{
    Platform platform;
    platform.files[Platform::key(platform.config("rig.json"))] = "{ damaged";
    EXPECT_EQ(kExitRefused, run(platform, {"--wheel", "1"}));
    EXPECT_EQ("{ damaged", platform.files[Platform::key(platform.config("rig.json"))]);
    EXPECT_EQ(0, platform.starts);
    EXPECT_EQ(kExitOk, run(platform, {}));  // without the options it isn't looked at
}

TEST(LaunchProfileTest, UT44_WithoutARigFileTheBuiltInOneIsUsed)
{
    Platform platform;
    platform.files.erase(Platform::key(platform.config("rig.json")));
    EXPECT_EQ(kExitOk, run(platform, {"--wheel", "none"})) << platform.text;
    EXPECT_FALSE(platform.rig().rigs[0].activeWheel.has_value());
}

TEST(LaunchProfileTest, UT44_ListShowsTheProfiles)
{
    Platform platform;
    EXPECT_EQ(kExitOk, runCli({"list"}, platform, {"1", "c", "b"}));
    for (const char* part : {"* rig Rig A (rig_a)", "rig Rig B (rig_b)", "wheel GT Wheel (gt)", "footwell"}) {
        EXPECT_NE(std::string::npos, platform.text.find(part)) << part << " not in\n" << platform.text;
    }
}

}  // namespace
