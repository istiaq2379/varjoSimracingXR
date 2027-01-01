#pragma once

// GameProfiles and GameQuirks: games.json, in which programs the layer works and what is special
// about each (M13; SR-09, SR-14, IF-10; UT-17). Owner: openxr-integration-dev. Plain C++17;
// schemas/games.schema.json describes each field. No other code knows a game by name.
//
// The layer asks once, when a program creates its OpenXR instance. The launcher shows the list
// and switches a game on or off.

#include "ConfigLoader.h"
#include "JsonValue.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace srxr::openxr {

inline constexpr const char* kGamesFileName = "games.json";
inline constexpr const char* kBenchId = "bench";  // our own test program, not a game

struct GameQuirks {
    std::string graphics;  // "d3d11", "d3d12"; empty: not said
};

struct GameProfile {
    std::string id;
    std::string name;
    std::vector<std::string> exe;  // file names
    bool enabled = false;
    GameQuirks quirks;
};

// From a document that passed the schema. Refuses an id or an exe that two games have.
bool gamesFromJson(const config::json::Value& document, std::vector<GameProfile>& out, std::string& error);

// Registers games.json with its embedded schema and default.
bool registerGamesFile(config::ConfigLoader& loader, std::string& error);

struct GamesLoad {
    bool ok = false;  // games can be used: the file's, else the built-in ones
    std::vector<GameProfile> games;
    std::string error;  // why a file that is there isn't used; empty: it is, or there is none
};
// Reads games.json of this folder once. Throws only what reader throws.
GamesLoad loadGames(const std::filesystem::path& folder, const config::FileReader& reader = config::readFileFromDisk);

// The game this program belongs to; nullptr when it isn't listed. program: a file name or a whole
// path. Only ASCII letters compare without capitals.
const GameProfile* findGame(const std::vector<GameProfile>& games, std::string_view program);

// What the layer asks.
struct GameAnswer {
    bool on = false;
    std::string name;  // the game's; empty: not listed
    GameQuirks quirks;
    std::string why;  // one sentence when off; else a games.json that was refused, if any
};
GameAnswer askGame(const GamesLoad& games, std::string_view program);

// The same for the program this runs in and the person's own games.json. Off when the program's
// name can't be read. Off Windows: on, for the tests and tools there.
GameAnswer askGameForThisProgram();

// Switches one game on or off in the folder's games.json, from a fresh read; everything else in
// it stays. Without a file the built-in list is written with the change. Nothing is written when
// the file there is refused or has no such game. write puts the whole text in place at once.
using WriteFileFn = std::function<bool(const std::filesystem::path& file, const std::string& text, std::string& error)>;
bool saveGameEnabled(const std::filesystem::path& folder, const std::string& id, bool enabled, const WriteFileFn& write,
                     std::string& error, const config::FileReader& reader = config::readFileFromDisk);

}  // namespace srxr::openxr
