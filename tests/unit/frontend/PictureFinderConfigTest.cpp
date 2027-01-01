// UT-48, the settings half (M7b; SR-14, SR-20), written from PictureFinderConfig.h,
// RigMaskEditor.h and schemas/launcher.schema.json: launcher.json's pictureFinder section,
// where the trained model is looked for, and a part's size put into the masks.

#include <gtest/gtest.h>

#include "JsonValue.h"
#include "PictureFinderConfig.h"
#include "RigMaskEditor.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace
{
namespace fs = std::filesystem;
namespace json = srxr::config::json;
namespace pic = srxr::frontend::picture;
namespace rm = srxr::frontend::rigmask;

std::string repoFile(const fs::path& relative)
{
    std::ifstream in(fs::path(SRXR_REPO_ROOT) / relative, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

double valueOf(const pic::Settings& s, const std::string& field)
{
    const std::map<std::string, double> all = {{"minScore", s.find.minScore}, {"marginShare", s.find.marginShare},
        {"backgroundTolerance", s.find.outline.backgroundTolerance}, {"minAreaShare", s.find.outline.minAreaShare},
        {"outlinePoints", static_cast<double>(s.find.outline.points)}, {"maxPicturePixels", s.maxPicturePixels}};
    return all.at(field);
}

std::string section(const std::string& body) { return "{\"version\": 1, \"pictureFinder\": {" + body + "}}"; }
}  // namespace

TEST(PictureFinderConfig, UT48_TheSchemaTheFileAndTheCodeAgree)
{
    const json::ParseResult schema = json::parse(repoFile("schemas/launcher.schema.json"));
    ASSERT_TRUE(schema.ok) << schema.error;
    const json::Value& fields = *schema.value.find("$defs")->find("pictureFinder")->find("properties");
    EXPECT_EQ(6u, fields.members.size());
    const pic::SettingsLoad shipped = pic::parseSettings(repoFile("config/launcher.json"));
    EXPECT_TRUE(shipped.problems.empty());
    for (const auto& [name, field] : fields.members) {
        EXPECT_NEAR(field.find("default")->number, valueOf(pic::Settings{}, name), 1e-6) << name;
        EXPECT_NEAR(field.find("default")->number, valueOf(shipped.settings, name), 1e-6) << name;
        for (const char* limit : {"minimum", "maximum"}) {
            const double at = field.find(limit)->number;
            const pic::SettingsLoad taken = pic::parseSettings(section("\"" + name + "\": " + json::formatNumber(at)));
            EXPECT_TRUE(taken.problems.empty()) << name << " " << limit;
            EXPECT_NEAR(at, valueOf(taken.settings, name), 1e-6) << name;
            const double past = at + (limit[1] == 'i' ? -1.0 : 1.0) * (field.find("type")->text == "integer" ? 1.0 : 0.0001);
            const pic::SettingsLoad refused = pic::parseSettings(section("\"" + name + "\": " + json::formatNumber(past)));
            EXPECT_EQ(1u, refused.problems.size()) << name << " " << past;
            EXPECT_NEAR(field.find("default")->number, valueOf(refused.settings, name), 1e-6) << name;
        }
    }
}

TEST(PictureFinderConfig, UT48_MistakesAreReportedAndTheDefaultsHold)
{
    for (const std::string& text : {std::string("{"), std::string("{\"pictureFinder\": 3}"), section("\"minScore\": \"high\""), section("\"outlinePoints\": 20.5"), section("\"colour\": 1")}) {
        const pic::SettingsLoad load = pic::parseSettings(text);
        EXPECT_EQ(1u, load.problems.size()) << text;
        EXPECT_NEAR(0.5, load.settings.find.minScore, 1e-6);
    }
    bool missing = false;
    EXPECT_TRUE(pic::parseSettings("{\"version\": 1}", &missing).problems.empty());
    EXPECT_TRUE(missing);
}

TEST(PictureFinderConfig, UT48_ThePersonsFilesComeFirst)
{
    const fs::path root = "data", exe = "app";
    std::map<fs::path, std::string> files = {{exe / "config" / "launcher.json", section("\"minScore\": 0.6")}};
    const auto isFile = [&files](const fs::path& f) { return files.count(f) != 0; };
    const auto read = [&files](const fs::path& f) { return std::optional<std::string>(files.at(f)); };
    EXPECT_NEAR(0.6, pic::loadSettings(root, exe, isFile, read).settings.find.minScore, 1e-6);
    files[root / "SimRacingXR" / "config" / "launcher.json"] = "{\"version\": 1}";  // an older copy, without the section
    EXPECT_NEAR(0.6, pic::loadSettings(root, exe, isFile, read).settings.find.minScore, 1e-6);
    files[root / "SimRacingXR" / "config" / "launcher.json"] = section("\"minScore\": 0.7");
    EXPECT_NEAR(0.7, pic::loadSettings(root, exe, isFile, read).settings.find.minScore, 1e-6);

    EXPECT_TRUE(pic::modelFile(root, exe, isFile).empty());
    files[exe / "models" / "parts.onnx"] = "";
    EXPECT_EQ(exe / "models" / "parts.onnx", pic::modelFile(root, exe, isFile));
    files[pic::ownModelFile(root)] = "";
    EXPECT_EQ(pic::ownModelFile(root), pic::modelFile(root, exe, isFile));
}

TEST(PictureFinderConfig, UT48_ASizeFromAPictureGoesIntoTheMasks)
{
    const rm::RigLimitsResult limits = rm::embeddedRigLimits();
    ASSERT_TRUE(limits.ok) << limits.error;
    rm::RigMaskEditor editor(limits.limits);
    const rm::RigFileChecker checker;
    srxr::config::RigConfig rig;
    std::string error;
    ASSERT_TRUE(checker.parse(repoFile("config/rig.json"), rig, error)) << error;
    editor.load(rig);
    ASSERT_TRUE(editor.setWheelWidth(0.28, error)) << error;
    EXPECT_TRUE(editor.setWheelWidth(0.28, error)) << "the same again is no mistake";
    ASSERT_TRUE(editor.setButtonBoxSize(0.25, 0.12, error)) << error;
    const srxr::config::RigProfile& now = editor.config().rigs[0];
    EXPECT_NEAR(0.14, now.wheels[0].masks[0].majorRadiusM + now.wheels[0].masks[0].minorRadiusM, 1e-4);
    EXPECT_NEAR(0.25, now.buttonBoxes[0].masks[0].sizeM[0], 1e-4);
    EXPECT_TRUE(rm::serialiseRig(editor.config(), checker).ok);

    const srxr::config::RigConfig before = editor.config();
    EXPECT_FALSE(editor.setButtonBoxSize(0.25, -1.0, error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(editor.setWheelWidth(0.01, error));
    EXPECT_TRUE(before == editor.config());
}
