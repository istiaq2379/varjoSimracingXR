// UT-39, the settings half: launcher.json's "headsetMenu" section and which keys are taken
// from the game when (src/frontend/HeadsetMenu/MenuHotkey.h; SR-14, SR-19).
// Written from that header, its README, docs/plan/m5-locked-to-the-rig-and-menu.md (part B)
// and schemas/launcher.schema.json, not from the .cpp file. What the keys do is in
// MenuModelTest.cpp. Files are fakes, except the two shipped ones.
//
// Not covered here: registering the keys with Windows and drawing the panel (step B5).

#include <gtest/gtest.h>

#include "JsonValue.h"
#include "LauncherLogic.h"  // pathToUtf8
#include "MaskHotkeys.h"
#include "MenuHotkey.h"
#include "RecenterHotkey.h"
#include "SrxrCli.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef SRXR_UT39_REPO_ROOT
#error "SRXR_UT39_REPO_ROOT must be defined (tests/unit/frontend/HeadsetMenu.cmake)"
#endif

namespace fs = std::filesystem;
namespace cli = srxr::frontend::cli;
namespace json = srxr::config::json;
namespace mask = srxr::frontend::maskswitch;
namespace recenter = srxr::frontend::recenter;
using namespace srxr::frontend::menu;
using srxr::frontend::IsFileFn;
using srxr::frontend::pathToUtf8;
using srxr::frontend::ReadTextFn;

namespace
{
bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string readRepoFile(const fs::path& relative)
{
    std::ifstream in(fs::path(SRXR_UT39_REPO_ROOT) / relative, std::ios::binary);
    EXPECT_TRUE(in) << "cannot open " << relative;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
std::string shippedConfig() { return readRepoFile(fs::path("config") / "launcher.json"); }

std::string withSection(const std::string& section) { return "{\"version\": 1, \"headsetMenu\": " + section + "}"; }
std::string withField(const std::string& name, const std::string& value) { return withSection("{\"" + name + "\": " + value + "}"); }
std::string withHotkey(const std::string& text) { return withField("hotkey", "\"" + text + "\""); }

// A whole, valid launcher.json with this text after the games.
std::string gameList(const std::string& more)
{
    return "{\"version\": 1, \"games\": [{\"id\": \"g\", \"name\": \"G\", \"exeCandidates\": [\"C:/g.exe\"]}]" + more + "}";
}

std::string keyText(const std::optional<recenter::Hotkey>& key) { return key ? recenter::toString(*key) : "none"; }

recenter::Hotkey hotkey(const std::string& text)
{
    recenter::Hotkey key;
    std::string error;
    EXPECT_TRUE(recenter::parseHotkey(text, recenter::PlainKeys::Allowed, key, error)) << text << ": " << error;
    return key;
}

// Every key name in RecenterHotkey.h, except the arrows.
std::vector<std::string> keysButArrows()
{
    std::vector<std::string> keys = {"Home", "End", "PageUp", "PageDown", "Insert", "Delete", "Space"};
    for (char c = 'A'; c <= 'Z'; ++c) keys.emplace_back(1, c);
    for (int i = 0; i <= 9; ++i) {
        keys.push_back(std::to_string(i));
        keys.push_back("Numpad" + std::to_string(i));
    }
    for (int i = 1; i <= 24; ++i) keys.push_back("F" + std::to_string(i));
    return keys;
}
const std::vector<std::string> kArrows = {"Up", "Down", "Left", "Right"};

// The numbers of the section. The limits are the README's; one test holds the schema to them.
struct NumberField {
    const char* name;
    std::function<double(const MenuSettings&)> get;
    const char* byDefault;
    const char* minimum;
    const char* maximum;
    const char* belowMinimum;
    const char* aboveMaximum;
};
const std::vector<NumberField>& numberFields()
{
    static const std::vector<NumberField> fields = {
        {"distanceMeters", [](const MenuSettings& s) { return s.distanceMeters; }, "1.2", "0.3", "5", "0.299", "5.001"},
        {"belowEyeMeters", [](const MenuSettings& s) { return s.belowEyeMeters; }, "0.2", "-1", "1", "-1.001", "1.001"},
        {"widthMeters", [](const MenuSettings& s) { return s.widthMeters; }, "0.8", "0.1", "3", "0.099", "3.001"},
        {"pictureWidthPixels", [](const MenuSettings& s) { return double(s.pictureWidthPixels); }, "1024", "256", "2048", "255", "2049"},
        {"pictureHeightPixels", [](const MenuSettings& s) { return double(s.pictureHeightPixels); }, "768", "256", "2048", "255", "2049"},
        {"positionStepMeters", [](const MenuSettings& s) { return s.positionStepMeters; }, "0.01", "0.001", "0.1", "0.0009", "0.1001"},
        {"turnStepDegrees", [](const MenuSettings& s) { return s.turnStepDegrees; }, "0.5", "0.1", "10", "0.09", "10.1"},
    };
    return fields;
}

// Every number has its default, except the one named.
void expectDefaultNumbers(const MenuSettings& settings, const std::string& except = "")
{
    for (const NumberField& field : numberFields()) {
        if (field.name != except) {
            EXPECT_EQ(std::stod(field.byDefault), field.get(settings)) << field.name;
        }
    }
}

void expectAllDefaults(const MenuConfig& config)
{
    EXPECT_EQ("Shift+Down", keyText(config.hotkey));
    EXPECT_TRUE(config.error.empty()) << config.error;
    EXPECT_TRUE(config.problems.empty());
    expectDefaultNumbers(config.settings);
}

// The hotkey is refused with its name, and nothing else is.
void expectHotkeyRefused(const std::string& launcherJson)
{
    SCOPED_TRACE(launcherJson);
    const MenuConfig config = parseMenuConfig(launcherJson);
    EXPECT_EQ("none", keyText(config.hotkey));
    EXPECT_TRUE(contains(config.error, "headsetMenu.hotkey")) << config.error;
    EXPECT_FALSE(config.sectionMissing);
    EXPECT_TRUE(config.problems.empty());
    expectDefaultNumbers(config.settings);
}

mask::HotkeysLoad maskKeys(const std::string& section) { return mask::parseMaskHotkeys("{\"maskHotkeys\": " + section + "}"); }

// launcher.json files in memory; nullopt: there, but it can't be read.
class MenuConfigLoad : public ::testing::Test
{
protected:
    const fs::path m_dataRoot = "data";
    const fs::path m_exeDir = "app";
    const fs::path m_personal = m_dataRoot / "SimRacingXR" / "config" / "launcher.json";
    const fs::path m_bundled = m_exeDir / "config" / "launcher.json";
    std::map<fs::path, std::optional<std::string>> m_files;

    MenuConfig load()
    {
        const IsFileFn isFile = [this](const fs::path& file) { return m_files.count(file) != 0; };
        const ReadTextFn readText = [this](const fs::path& file) { return m_files.at(file); };
        return loadMenuConfig(m_dataRoot, m_exeDir, isFile, readText);
    }
};

const std::string kIRacing = "iRacingSim64DX11.exe";

KeysToRegister keys(bool menuKey, bool navigationKeys)
{
    KeysToRegister k;
    k.menuKey = menuKey;
    k.navigationKeys = navigationKeys;
    return k;
}

void expectKeys(const std::string& front, const std::vector<std::string>& games, bool inFront)
{
    SCOPED_TRACE("in front: \"" + front + "\"");
    const KeysToRegister closed = keysToRegister(front, games, false);
    EXPECT_EQ(inFront, closed.menuKey);
    EXPECT_FALSE(closed.navigationKeys) << "the menu is closed";
    const KeysToRegister open = keysToRegister(front, games, true);
    EXPECT_EQ(inFront, open.menuKey);
    EXPECT_EQ(inFront, open.navigationKeys);
}
}  // namespace

// ---- The shipped files and the defaults ------------------------------------------------

TEST(MenuConfigShipped, UT39_ShippedFileGivesShiftDownAndTheDefaults)
{
    const MenuConfig config = parseMenuConfig(shippedConfig());
    EXPECT_FALSE(config.sectionMissing);
    expectAllDefaults(config);
    EXPECT_TRUE(defaultMenuHotkey() == (recenter::Hotkey{recenter::kModShift, 0x28}));  // Windows' code for the Down key
    ASSERT_TRUE(config.hotkey.has_value());
    EXPECT_TRUE(*config.hotkey == defaultMenuHotkey());
}

TEST(MenuConfigShipped, UT39_ShippedFileAndSchemaListTheSameFieldsAndLimits)
{
    const json::ParseResult configJson = json::parse(shippedConfig());
    ASSERT_TRUE(configJson.ok) << configJson.error;
    const json::Value* section = configJson.value.find(kMenuSection);
    ASSERT_NE(nullptr, section);
    const json::ParseResult schemaJson = json::parse(readRepoFile(fs::path("schemas") / "launcher.schema.json"));
    ASSERT_TRUE(schemaJson.ok) << schemaJson.error;
    const json::Value* fields = &schemaJson.value;
    for (const char* name : {"$defs", kMenuSection, "properties"}) {
        fields = fields->find(name);
        ASSERT_NE(nullptr, fields) << name;
    }
    EXPECT_EQ(numberFields().size() + 1, section->members.size());
    EXPECT_EQ(numberFields().size() + 1, fields->members.size());

    const json::Value* key = fields->find("hotkey");
    ASSERT_NE(nullptr, key);
    ASSERT_NE(nullptr, key->find("default"));
    EXPECT_EQ("Shift+Down", key->find("default")->text);
    for (const NumberField& field : numberFields()) {
        SCOPED_TRACE(field.name);
        EXPECT_NE(nullptr, section->find(field.name));
        const json::Value* rule = fields->find(field.name);
        ASSERT_NE(nullptr, rule);
        const std::pair<const char*, const char*> expected[] = {
            {"default", field.byDefault}, {"minimum", field.minimum}, {"maximum", field.maximum}};
        for (const auto& e : expected) {
            ASSERT_NE(nullptr, rule->find(e.first)) << e.first;
            EXPECT_EQ(std::stod(e.second), rule->find(e.first)->number) << e.first;
        }
    }
}

TEST(MenuConfigShipped, UT39_ShippedHotkeysAreAllDifferent)
{
    const std::string text = shippedConfig();
    const recenter::SectionResult recenterKey = recenter::parseRecenterSection(text);
    ASSERT_TRUE(recenterKey.ok) << recenterKey.error;
    mask::HotkeysLoad masks = mask::parseMaskHotkeys(text);
    mask::refuseRepeatedHotkeys(masks, recenterKey.hotkey);
    MenuConfig config = parseMenuConfig(text);
    refuseRepeatedHotkey(config, recenterKey.hotkey, masks);
    expectAllDefaults(config);
}

TEST(MenuConfig, UT39_MissingSectionOrFieldGivesTheDefault)
{
    for (const std::string& text : {std::string("{}"), gameList("")}) {
        SCOPED_TRACE(text);
        const MenuConfig config = parseMenuConfig(text);
        EXPECT_TRUE(config.sectionMissing);
        expectAllDefaults(config);
    }
    const MenuConfig empty = parseMenuConfig(withSection("{}"));
    EXPECT_FALSE(empty.sectionMissing);
    expectAllDefaults(empty);
}

// ---- The numbers -----------------------------------------------------------------------

TEST(MenuConfig, UT39_EachNumberIsAcceptedAtBothLimits)
{
    for (const NumberField& field : numberFields()) {
        for (const char* value : {field.minimum, field.maximum}) {
            SCOPED_TRACE(std::string(field.name) + " = " + value);
            const MenuConfig config = parseMenuConfig(withField(field.name, value));
            EXPECT_EQ(std::stod(value), field.get(config.settings));
            EXPECT_TRUE(config.problems.empty());
            EXPECT_EQ("Shift+Down", keyText(config.hotkey));
            expectDefaultNumbers(config.settings, field.name);
        }
    }
}

TEST(MenuConfig, UT39_EachNumberIsRefusedByNamePastBothLimitsAndAsAnotherType)
{
    for (const NumberField& field : numberFields()) {
        for (const char* value : {field.belowMinimum, field.aboveMaximum, "-1e300", "1e300", "\"1\"", "null", "true", "[]", "{}"}) {
            SCOPED_TRACE(std::string(field.name) + " = " + value);
            const MenuConfig config = parseMenuConfig(withField(field.name, value));
            ASSERT_EQ(1u, config.problems.size());
            EXPECT_TRUE(contains(config.problems[0], std::string("headsetMenu.") + field.name)) << config.problems[0];
            expectDefaultNumbers(config.settings);
            EXPECT_EQ("Shift+Down", keyText(config.hotkey)) << "a refused number costs only itself";
            EXPECT_TRUE(config.error.empty()) << config.error;
        }
    }
}

TEST(MenuConfig, UT39_PictureSizesMustBeWhole)
{
    for (const char* name : {"pictureWidthPixels", "pictureHeightPixels"}) {
        SCOPED_TRACE(name);
        const MenuConfig config = parseMenuConfig(withField(name, "1000.5"));
        ASSERT_EQ(1u, config.problems.size());
        EXPECT_TRUE(contains(config.problems[0], name)) << config.problems[0];
        expectDefaultNumbers(config.settings);
    }
}

TEST(MenuConfig, UT39_EveryRefusedFieldIsNamedAndTheGoodOnesAreKept)
{
    const MenuConfig config = parseMenuConfig(withSection(
        "{\"hotkey\": 5, \"distanceMeters\": 9, \"belowEyeMeters\": -0.5, \"pictureWidthPixels\": 1, \"positionStepMeters\": 0.05}"));
    EXPECT_EQ("none", keyText(config.hotkey));
    EXPECT_TRUE(contains(config.error, "headsetMenu.hotkey")) << config.error;
    ASSERT_EQ(2u, config.problems.size());
    const std::string both = config.problems[0] + "\n" + config.problems[1];
    EXPECT_TRUE(contains(both, "headsetMenu.distanceMeters")) << both;
    EXPECT_TRUE(contains(both, "headsetMenu.pictureWidthPixels")) << both;
    EXPECT_EQ(1.2, config.settings.distanceMeters);
    EXPECT_EQ(1024u, config.settings.pictureWidthPixels);
    EXPECT_EQ(-0.5, config.settings.belowEyeMeters);
    EXPECT_EQ(0.05, config.settings.positionStepMeters);
}

TEST(MenuConfig, UT39_UnknownFieldIsReportedAndIgnored)
{
    const MenuConfig config = parseMenuConfig(withSection("{\"hotkey\": \"M\", \"distance\": 2}"));
    EXPECT_EQ("M", keyText(config.hotkey));
    EXPECT_TRUE(config.error.empty()) << config.error;
    ASSERT_EQ(1u, config.problems.size());
    EXPECT_TRUE(contains(config.problems[0], "headsetMenu.distance")) << config.problems[0];
    expectDefaultNumbers(config.settings);
}

TEST(MenuConfig, UT39_BrokenJsonOrSectionLeavesNoHotkey)
{
    for (const std::string& text : {std::string(), std::string("{ not json"), std::string("{\"headsetMenu\": {\"hotkey\": \"I\"}"),
             std::string("[]"), withSection("null"), withSection("[]"), withSection("\"I\""), withSection("5")}) {
        SCOPED_TRACE(text);
        const MenuConfig config = parseMenuConfig(text);
        EXPECT_EQ("none", keyText(config.hotkey));
        EXPECT_FALSE(config.error.empty()) << "error says why there is no hotkey";
        EXPECT_FALSE(config.sectionMissing);
        expectDefaultNumbers(config.settings);
    }
}

// ---- The hotkey ------------------------------------------------------------------------

TEST(MenuHotkey, UT39_PlainKeysAreAccepted)
{
    for (const std::string& key : keysButArrows()) {
        SCOPED_TRACE(key);
        const MenuConfig config = parseMenuConfig(withHotkey(key));
        EXPECT_EQ(key, keyText(config.hotkey));
        EXPECT_TRUE(config.error.empty()) << config.error;
    }
    EXPECT_EQ("I", keyText(parseMenuConfig(withHotkey(" i ")).hotkey));
    EXPECT_EQ("Shift+I", keyText(parseMenuConfig(withHotkey("shift+i")).hotkey));
    EXPECT_EQ("Ctrl+Alt+M", keyText(parseMenuConfig(withHotkey("alt+ctrl+m")).hotkey));
}

TEST(MenuHotkey, UT39_PlainLettersAreStillRefusedForRecenterAndTheMasks)
{
    for (char c = 'A'; c <= 'Z'; ++c) {
        const std::string letter(1, c);
        SCOPED_TRACE(letter);
        EXPECT_FALSE(recenter::parseRecenterSection("{\"recenter\": {\"hotkey\": \"" + letter + "\"}}").ok);
        for (const mask::MaskGroup group : mask::kMaskGroups) {
            const mask::HotkeysLoad load = maskKeys(std::string("{\"") + mask::hotkeyField(group) + "\": \"" + letter + "\"}");
            EXPECT_EQ("none", keyText(load[group].hotkey)) << mask::hotkeyField(group);
            EXPECT_FALSE(load[group].error.empty());
        }
        recenter::Hotkey out;
        std::string error;
        EXPECT_FALSE(recenter::parseHotkey(letter, out, error));
        EXPECT_FALSE(recenter::parseHotkey(letter, recenter::PlainKeys::Refused, out, error));
        EXPECT_TRUE(recenter::parseHotkey(letter, recenter::PlainKeys::Allowed, out, error)) << error;
    }
}

TEST(MenuHotkey, UT39_TheOpenMenusOwnKeysAreRefused)
{
    for (const std::string& arrow : kArrows) {
        expectHotkeyRefused(withHotkey(arrow));
        for (const char* modifier : {"Ctrl+", "Alt+", "Shift+", "Ctrl+Shift+"}) {
            const MenuConfig config = parseMenuConfig(withHotkey(modifier + arrow));
            EXPECT_EQ(modifier + arrow, keyText(config.hotkey)) << "with a modifier it is another key";
            EXPECT_TRUE(config.error.empty()) << config.error;
        }
    }
    expectHotkeyRefused(withHotkey("uP"));
    expectHotkeyRefused(withHotkey("Enter"));
    expectHotkeyRefused(withHotkey("Ctrl+Enter"));
}

TEST(MenuHotkey, UT39_TheOtherHotkeyRulesStillHold)
{
    for (const char* text : {"", "Ctrl", "Shift", "II", "I+M", "Ctrl+Ctrl+I", "Ctrl+", "Escape", "F25", "Shift+Numpad5", "Ctrl+Shift+Numpad5",
             "Ctrl+Alt+Delete"}) {
        expectHotkeyRefused(withHotkey(text));
    }
    for (const char* value : {"5", "null", "true", "[\"I\"]", "{}"}) expectHotkeyRefused(withField("hotkey", value));
}

TEST(MenuHotkey, UT39_TheErrorGivesLineAndColumn)
{
    const MenuConfig config = parseMenuConfig("{\n  \"headsetMenu\": {\n    \"hotkey\": \"Up\"\n  }\n}\n");
    EXPECT_TRUE(contains(config.error, "headsetMenu.hotkey (line 3 column 15)")) << config.error;
}

// ---- One key, one action ---------------------------------------------------------------

TEST(MenuHotkey, UT39_AHotkeyThatRecenterHasIsRefusedNamingIt)
{
    MenuConfig config = parseMenuConfig(withSection("{\"hotkey\": \"alt+ctrl+home\", \"distanceMeters\": 2}"));
    ASSERT_EQ("Ctrl+Alt+Home", keyText(config.hotkey));
    refuseRepeatedHotkey(config, hotkey("Ctrl+Alt+Home"), maskKeys("{}"));
    EXPECT_EQ("none", keyText(config.hotkey));
    EXPECT_TRUE(contains(config.error, "headsetMenu.hotkey")) << config.error;
    EXPECT_TRUE(contains(config.error, "recenter")) << config.error;
    EXPECT_EQ(2.0, config.settings.distanceMeters);
}

TEST(MenuHotkey, UT39_AHotkeyThatAMaskHasIsRefusedNamingIt)
{
    for (const mask::MaskGroup group : mask::kMaskGroups) {
        SCOPED_TRACE(mask::hotkeyField(group));
        MenuConfig config = parseMenuConfig(withHotkey("F13"));
        refuseRepeatedHotkey(config, hotkey("Ctrl+Alt+Home"), maskKeys(std::string("{\"") + mask::hotkeyField(group) + "\": \"F13\"}"));
        EXPECT_EQ("none", keyText(config.hotkey));
        EXPECT_TRUE(contains(config.error, "headsetMenu.hotkey")) << config.error;
        EXPECT_TRUE(contains(config.error, mask::displayName(group)) || contains(config.error, mask::hotkeyField(group))) << config.error;
        EXPECT_FALSE(contains(config.error, "recenter")) << config.error;
    }
}

TEST(MenuHotkey, UT39_AHotkeyNobodyElseHasIsKept)
{
    MenuConfig config = parseMenuConfig(withHotkey("Shift+Down"));
    refuseRepeatedHotkey(config, hotkey("Ctrl+Alt+Down"), maskKeys("{\"cabin\": \"Ctrl+Shift+Down\"}"));  // with other modifiers it is another key
    expectAllDefaults(config);
    refuseRepeatedHotkey(config, std::nullopt, maskKeys("{\"cabin\": 5, \"wheel\": 5, \"buttonBox\": 5}"));  // none has a hotkey
    expectAllDefaults(config);
}

TEST(MenuHotkey, UT39_ARefusedHotkeyKeepsItsOwnError)
{
    MenuConfig config = parseMenuConfig(withHotkey("Up"));
    const std::string before = config.error;
    refuseRepeatedHotkey(config, std::nullopt, maskKeys("{\"cabin\": 5}"));
    EXPECT_EQ("none", keyText(config.hotkey));
    EXPECT_EQ(before, config.error);
}

// ---- From the files --------------------------------------------------------------------

TEST_F(MenuConfigLoad, UT39_TakesThePersonsCopyThenTheBundledOne)
{
    m_files[m_bundled] = shippedConfig();
    MenuConfig config = load();
    EXPECT_EQ(m_bundled, config.source);
    expectAllDefaults(config);

    m_files[m_personal] = withHotkey("M");
    config = load();
    EXPECT_EQ(m_personal, config.source);
    EXPECT_EQ("M", keyText(config.hotkey));

    m_files[m_personal] = gameList("");  // from before the menu
    m_files[m_bundled] = withHotkey("K");
    config = load();
    EXPECT_EQ(m_bundled, config.source);
    EXPECT_EQ("K", keyText(config.hotkey));
}

TEST_F(MenuConfigLoad, UT39_NoFileOrNoSectionGivesTheDefaults)
{
    MenuConfig config = load();
    EXPECT_TRUE(config.source.empty());
    expectAllDefaults(config);
    m_files[m_personal] = gameList("");
    m_files[m_bundled] = gameList("");
    config = load();
    EXPECT_TRUE(config.source.empty());
    expectAllDefaults(config);
}

TEST_F(MenuConfigLoad, UT39_ABrokenOrUnreadableFileIsRefusedNotSkipped)
{
    m_files[m_bundled] = shippedConfig();
    for (const std::optional<std::string>& personal : {std::optional<std::string>("{ broken"), std::optional<std::string>()}) {
        SCOPED_TRACE(personal ? "broken" : "unreadable");
        m_files[m_personal] = personal;
        const MenuConfig config = load();
        EXPECT_EQ("none", keyText(config.hotkey));
        EXPECT_EQ(m_personal, config.source);
        EXPECT_TRUE(contains(config.error, pathToUtf8(m_personal))) << config.error;
        expectDefaultNumbers(config.settings);
    }
}

TEST_F(MenuConfigLoad, UT39_ErrorsNameTheFileAndTheField)
{
    m_files[m_personal] = withSection("{\"hotkey\": \"Up\", \"widthMeters\": 4}");
    const MenuConfig config = load();
    EXPECT_TRUE(contains(config.error, pathToUtf8(m_personal))) << config.error;
    EXPECT_TRUE(contains(config.error, "headsetMenu.hotkey")) << config.error;
    ASSERT_EQ(1u, config.problems.size());
    EXPECT_TRUE(contains(config.problems[0], pathToUtf8(m_personal))) << config.problems[0];
    EXPECT_TRUE(contains(config.problems[0], "headsetMenu.widthMeters")) << config.problems[0];
}

TEST(MenuConfigSrxr, UT39_SrxrAcceptsAndIgnoresTheSection)
{
    const cli::GameListResult shipped = cli::parseGameList(shippedConfig());
    EXPECT_TRUE(shipped.ok) << shipped.error;
    for (const char* section : {"{}", "{\"hotkey\": \"I\", \"distanceMeters\": 1.2}", "{\"hotkey\": \"Up\", \"widthMeters\": 99, \"seat\": 1}"}) {
        SCOPED_TRACE(section);
        const cli::GameListResult games = cli::parseGameList(gameList(std::string(", \"headsetMenu\": ") + section));
        ASSERT_TRUE(games.ok) << games.error;  // what the menu refuses doesn't stop srxr
        EXPECT_EQ(1u, games.list.games.size());
    }
    const cli::GameListResult misspelt = cli::parseGameList(gameList(", \"headsetmenu\": {}"));
    EXPECT_FALSE(misspelt.ok);
    EXPECT_TRUE(contains(misspelt.error, "headsetmenu")) << misspelt.error;
}

// ---- When the keys are registered ------------------------------------------------------

TEST(MenuKeysToRegister, UT39_OnlyWhileIRacingIsInFrontAndTheRestOnlyWhileOpen)
{
    const cli::GameListResult shipped = cli::parseGameList(shippedConfig());
    ASSERT_TRUE(shipped.ok) << shipped.error;
    const std::vector<std::string> games = gameProcesses(shipped.list);
    EXPECT_EQ((std::vector<std::string>{kIRacing, "Le Mans Ultimate.exe", "AssettoCorsaEVO.exe", "WRC.exe", "RRRE64.exe", "acs.exe"}), games) << "the sim, not the UI that srxr starts";

    expectKeys(kIRacing, games, true);
    for (const char* other : {"", "iRacingUI.exe", "explorer.exe", "SimRacingXR_Launcher.exe"}) expectKeys(other, games, false);
}

TEST(MenuKeysToRegister, UT39_NameCaseAndFullPathsDontMatter)
{
    const std::vector<std::string> games = {kIRacing};
    for (const char* front : {"iracingsim64dx11.exe", "IRACINGSIM64DX11.EXE", "C:\\Program Files (x86)\\iRacing\\iRacingSim64DX11.exe",
             "c:\\program files (x86)\\iracing\\IRACINGSIM64dx11.EXE", "D:/Games/iRacing/iRacingSim64DX11.exe", "iRacing\\iRacingSim64DX11.exe"}) {
        expectKeys(front, games, true);
        expectKeys(front, {"IRACINGSIM64DX11.exe"}, true);
    }
}

TEST(MenuKeysToRegister, UT39_OnlyTheWholeFileNameCounts)
{
    const std::vector<std::string> games = {kIRacing};
    for (const char* front : {"iRacingSim64DX11", "iRacingSim64DX11.exe.bak", "myiRacingSim64DX11.exe", "Sim64DX11.exe",
             "C:\\iRacingSim64DX11.exe\\notepad.exe", "C:\\iRacing\\", "C:\\iRacingSim64DX11.exe\\"}) {
        expectKeys(front, games, false);
    }
}

TEST(MenuKeysToRegister, UT39_NoGamesOrNoWindowTakesNoKeys)
{
    expectKeys("", {}, false);
    expectKeys(kIRacing, {}, false);
}

TEST(MenuKeysToRegister, UT39_AnyListedGameCounts)
{
    const std::vector<std::string> games = {kIRacing, "acs2.exe"};
    expectKeys("ACS2.exe", games, true);
    expectKeys(kIRacing, games, true);
    expectKeys("notepad.exe", games, false);
}

TEST(MenuKeysToRegister, UT39_AGameWithoutALayerProcessGivesItsExeNames)
{
    cli::GameEntry direct;
    direct.id = "direct";
    direct.exeCandidates = {"%ProgramFiles%\\Direct\\Direct.exe", "D:/Other/DirectVR.exe"};
    cli::GameEntry viaUi;
    viaUi.id = "viaui";
    viaUi.exeCandidates = {"C:\\Ui.exe"};
    viaUi.layerProcess = "Sim.exe";
    cli::GameList list;
    list.games = {direct, viaUi};
    std::vector<std::string> processes = gameProcesses(list);
    std::sort(processes.begin(), processes.end());
    EXPECT_EQ((std::vector<std::string>{"Direct.exe", "DirectVR.exe", "Sim.exe"}), processes);
    expectKeys("C:\\Program Files\\Direct\\Direct.exe", processes, true);
    expectKeys("C:\\Ui.exe", processes, false);
    EXPECT_TRUE(gameProcesses(cli::GameList{}).empty());
}

TEST(MenuKeysToRegister, UT39_EqualityComparesBoth)
{
    EXPECT_TRUE(keys(true, false) == keys(true, false));
    EXPECT_FALSE(keys(true, false) != keys(true, false));
    EXPECT_TRUE(keys(true, false) != keys(false, false));
    EXPECT_TRUE(keys(true, false) != keys(true, true));
}

// ---- loadGameProcesses: whose windows take the menu key ------------------------------------------

namespace
{
class GameProcesses : public ::testing::Test
{
protected:
    const fs::path m_own = fs::path("data") / "SimRacingXR" / "config" / "launcher.json";
    const fs::path m_bundled = fs::path("exe") / "config" / "launcher.json";
    std::map<fs::path, std::string> m_files;
    fs::path m_unreadable;

    GameProcessesLoad load()
    {
        return loadGameProcesses("data", "exe", [this](const fs::path& f) { return m_files.count(f) > 0; },
            [this](const fs::path& f) -> std::optional<std::string> {
                if (f == m_unreadable || m_files.count(f) == 0) return std::nullopt;
                return m_files.at(f);
            });
    }
    static std::string gameWith(const std::string& more)
    {
        return "{\"version\": 1, \"games\": [{\"id\": \"g\", \"name\": \"G\", \"exeCandidates\": [\"C:/a/start.exe\", \"D:/b/other.exe\"]" + more + "}]}";
    }
};
}  // namespace

TEST_F(GameProcesses, UT39_TheShippedListNamesTheSimsWindow)
{
    m_files[m_bundled] = shippedConfig();
    const GameProcessesLoad load = this->load();
    EXPECT_TRUE(load.error.empty()) << load.error;
    EXPECT_EQ(1, std::count(load.processes.begin(), load.processes.end(), "iRacingSim64DX11.exe"));
}

TEST_F(GameProcesses, UT39_ThePersonsListWinsAndTheExesStandInForAMissingLayerProcess)
{
    m_files[m_bundled] = shippedConfig();
    m_files[m_own] = gameWith(", \"layerProcess\": \"Sim.exe\"");
    EXPECT_EQ((std::vector<std::string>{"Sim.exe"}), load().processes);
    m_files[m_own] = gameWith("");
    EXPECT_EQ((std::vector<std::string>{"start.exe", "other.exe"}), load().processes);
}

TEST(AddProcesses, UT39_GamesOfGamesJsonJoinTheListOnce)
{
    std::vector<std::string> processes{"Sim.exe"};
    addProcesses(processes, {"SIM.EXE", "RRRE64.exe", "RRRE.exe", "rrre.exe"});
    EXPECT_EQ((std::vector<std::string>{"Sim.exe", "RRRE64.exe", "RRRE.exe"}), processes);
}

TEST_F(GameProcesses, UT39_ABrokenOrUnreadableListIsRefusedNotSkipped)
{
    m_files[m_bundled] = shippedConfig();
    m_files[m_own] = "{\"version\": 1, \"games\": [";
    GameProcessesLoad broken = load();
    EXPECT_TRUE(broken.processes.empty());
    EXPECT_TRUE(contains(broken.error, "launcher.json")) << broken.error;
    m_unreadable = m_own;
    broken = load();
    EXPECT_TRUE(broken.processes.empty());
    EXPECT_FALSE(broken.error.empty());
    m_files.clear();
    broken = load();
    EXPECT_TRUE(broken.processes.empty());
    EXPECT_FALSE(broken.error.empty()) << "no list at all";
}
