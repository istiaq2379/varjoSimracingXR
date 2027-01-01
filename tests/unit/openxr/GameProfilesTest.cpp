// UT-17, in which programs the layer works and what is special about each (M13; SR-09, SR-14,
// IF-10). Written from src/openxr/GameProfiles/GameProfiles.h and schemas/games.schema.json.

#include <gtest/gtest.h>

#include "GameProfiles.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

using namespace srxr::openxr;
namespace cfg = srxr::config;

namespace
{
const std::filesystem::path kFolder = std::filesystem::temp_directory_path() / "srxr-ut17";

// A reader with this text as games.json; nullopt: there is no file.
cfg::FileReader file(std::optional<std::string> text)
{
    return [text](const std::filesystem::path& path) {
        EXPECT_EQ("games.json", path.filename().string());
        cfg::FileRead read;
        read.status = text ? cfg::FileRead::Status::Ok : cfg::FileRead::Status::Missing;
        read.text = text.value_or("");
        return read;
    };
}

std::string oneGame(const std::string& enabled, const std::string& more = "")
{
    return R"({"version": 1, "games": [{"id": "iracing", "name": "iRacing", "exe": ["iRacingSim64DX11.exe"], "enabled": )" + enabled +
           R"(, "quirks": {"graphics": "d3d12"}})" + more + "]}";
}
}  // namespace

TEST(GameProfiles, UT17_OnlyListedGamesThatAreOn)
{
    const GamesLoad games = loadGames(kFolder, file(oneGame("true")));
    ASSERT_TRUE(games.ok) << games.error;
    EXPECT_EQ("", games.error);
    for (const char* name : {"iRacingSim64DX11.exe", "IRACINGSIM64DX11.EXE", "C:\\Games\\iRacing\\iRacingSim64DX11.exe", "D:/x/iracingsim64dx11.exe"}) {
        const GameAnswer answer = askGame(games, name);
        EXPECT_TRUE(answer.on) << name;
        EXPECT_EQ("iRacing", answer.name);
        EXPECT_EQ("d3d12", answer.quirks.graphics) << "the quirks come back as written";
        EXPECT_EQ("", answer.why);
    }
    for (const char* name : {"unknown.exe", "", "iRacingSim64DX11", "xiRacingSim64DX11.exe", "iRacingSim64DX11.exe\\other.exe"}) {
        const GameAnswer answer = askGame(games, name);
        EXPECT_FALSE(answer.on) << name;
        EXPECT_NE("", answer.why);
    }
    const GameAnswer off = askGame(loadGames(kFolder, file(oneGame("false"))), "iRacingSim64DX11.exe");
    EXPECT_FALSE(off.on);
    EXPECT_NE(std::string::npos, off.why.find("iRacing is switched off"));
}

TEST(GameProfiles, UT17_TheBuiltInListHoldsWithoutAGoodFile)
{
    const GamesLoad builtIn = loadGames(kFolder, file(std::nullopt));
    ASSERT_TRUE(builtIn.ok);
    EXPECT_EQ("", builtIn.error) << "no file is normal";
    for (const char* name : {"SimRacingXR.exe", "iRacingSim64DX11.exe", "Le Mans Ultimate.exe", "AssettoCorsaEVO.exe", "RRRE64.exe", "acs.exe"}) EXPECT_TRUE(askGame(builtIn, name).on) << name;
    EXPECT_EQ("d3d12", askGame(builtIn, "AssettoCorsaEVO.exe").quirks.graphics);
    EXPECT_FALSE(askGame(builtIn, "WRC.exe").on) << "off until the person decides about its anti-cheat";
    EXPECT_FALSE(askGame(builtIn, "hello_xr.exe").on);

    const GamesLoad broken = loadGames(kFolder, file("{ broken"));
    EXPECT_TRUE(askGame(broken, "iRacingSim64DX11.exe").on);
    EXPECT_NE("", askGame(broken, "iRacingSim64DX11.exe").why) << "the log says that the file isn't used";

    EXPECT_FALSE(askGame(GamesLoad{}, "iRacingSim64DX11.exe").on) << "no list at all: step aside";
}

TEST(GameProfiles, UT17_MistakesAreRefusedWithTheField)
{
    const auto error = [](const std::string& text) { return loadGames(kFolder, file(text)).error; };
    const std::string second = R"(, {"id": "ID", "name": "Two", "exe": ["EXE"], "enabled": true})";
    const auto with = [&](std::string id, std::string exe) {
        std::string more = second;
        more.replace(more.find("ID"), 2, id);
        more.replace(more.find("EXE"), 3, exe);
        return oneGame("true", more);
    };
    EXPECT_EQ("", error(with("two", "two.exe")));
    EXPECT_NE(std::string::npos, error(with("iracing", "two.exe")).find("/games/1/id"));
    EXPECT_NE(std::string::npos, error(with("two", "iracingsim64dx11.EXE")).find("/games/1/exe/0"));
    EXPECT_NE("", error(with("two", "folder/two.exe")));
    EXPECT_NE("", error(oneGame("1")));
    EXPECT_NE("", error(R"({"version": 2, "games": []})"));
    EXPECT_NE("", error(R"({"version": 1, "games": [], "route": "x"})"));
}

TEST(GameProfiles, UT17_SwitchingOneGameKeepsTheRest)
{
    std::string written, error;
    const auto write = [&](const std::filesystem::path& path, const std::string& text, std::string&) {
        EXPECT_EQ(kFolder / "games.json", path);
        written = text;
        return true;
    };
    ASSERT_TRUE(saveGameEnabled(kFolder, "lmu", false, write, error, file(std::nullopt))) << error;
    GamesLoad saved = loadGames(kFolder, file(written));
    ASSERT_TRUE(saved.ok && saved.error.empty()) << saved.error;
    EXPECT_FALSE(askGame(saved, "Le Mans Ultimate.exe").on);
    EXPECT_TRUE(askGame(saved, "iRacingSim64DX11.exe").on);
    ASSERT_TRUE(saveGameEnabled(kFolder, "lmu", true, write, error, file(written))) << error;
    EXPECT_TRUE(askGame(loadGames(kFolder, file(written)), "Le Mans Ultimate.exe").on);

    written.clear();
    EXPECT_FALSE(saveGameEnabled(kFolder, "nogame", true, write, error, file(std::nullopt)));
    EXPECT_NE(std::string::npos, error.find("nogame"));
    EXPECT_FALSE(saveGameEnabled(kFolder, "lmu", true, write, error, file("{ broken")));
    EXPECT_EQ("", written) << "the person's broken file is never overwritten";
    const auto fails = [](const std::filesystem::path&, const std::string&, std::string& why) {
        why = "UT-17 disk full";
        return false;
    };
    EXPECT_FALSE(saveGameEnabled(kFolder, "lmu", true, fails, error, file(std::nullopt)));
    EXPECT_EQ("UT-17 disk full", error);
}

TEST(GameProfiles, UT17_TheShippedFileIsTheBuiltInList)
{
    std::ifstream in(SRXR_UT17_REPO_ROOT "/config/games.json");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const GamesLoad shipped = loadGames(kFolder, file(text)), builtIn = loadGames(kFolder, file(std::nullopt));
    ASSERT_TRUE(shipped.ok && shipped.error.empty()) << shipped.error;
    ASSERT_EQ(builtIn.games.size(), shipped.games.size());
    for (std::size_t i = 0; i < shipped.games.size(); ++i) {
        EXPECT_EQ(builtIn.games[i].id, shipped.games[i].id);
        EXPECT_EQ(builtIn.games[i].exe, shipped.games[i].exe);
    }
}
