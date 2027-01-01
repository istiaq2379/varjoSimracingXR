// GameProfiles: games.json (M13; SR-09, SR-14, IF-10; UT-17).
#include "GameProfiles.h"

#include "ConfigStore.h"
#include "EmbeddedConfig.h"
#include "JsonSchema.h"  // describeField

#include <algorithm>
#include <memory>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace srxr::openxr {

namespace json = srxr::config::json;

namespace {

const json::Value* member(const json::Value& object, const char* name, json::Type type)
{
    const json::Value* v = object.type == json::Type::Object ? object.find(name) : nullptr;
    return v != nullptr && v->type == type ? v : nullptr;
}

bool sameName(std::string_view a, std::string_view b)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

bool checkGamesDocument(const json::Value& document, std::string& error)
{
    std::vector<GameProfile> ignored;
    return gamesFromJson(document, ignored, error);
}

// One look at the folder's file: the document in use, and why the file there isn't it.
struct Document {
    std::shared_ptr<const json::Value> value;
    std::string error;
};
Document readDocument(const std::filesystem::path& folder, const config::FileReader& reader)
{
    Document out;
    bool missing = true;  // a folder that can't be used is never read
    config::ConfigLoader loader(folder, [&](const std::filesystem::path& file) {
        config::FileRead read = reader(file);
        missing = read.status == config::FileRead::Status::Missing;
        return read;
    });
    if (!registerGamesFile(loader, out.error)) {
        return out;
    }
    const config::LoadResult load = loader.load(kGamesFileName);
    out.value = load.config;
    if (!load.accepted && !missing) {
        out.error = load.error;
    }
    return out;
}

}  // namespace

bool gamesFromJson(const json::Value& document, std::vector<GameProfile>& out, std::string& error)
{
    error.clear();
    out.clear();
    const json::Value* games = member(document, "games", json::Type::Array);
    if (games == nullptr) {
        error = json::describeField("", document, "must have games");
        return false;
    }
    for (std::size_t i = 0; i < games->items.size(); ++i) {
        const json::Value& item = games->items[i];
        const std::string ptr = "/games/" + std::to_string(i);
        const json::Value* id = member(item, "id", json::Type::String);
        const json::Value* name = member(item, "name", json::Type::String);
        const json::Value* exe = member(item, "exe", json::Type::Array);
        const json::Value* enabled = member(item, "enabled", json::Type::Bool);
        if (id == nullptr || name == nullptr || exe == nullptr || enabled == nullptr) {
            error = json::describeField(ptr, item, "must have id, name, exe and enabled");  // the schema names the field
            return false;
        }
        GameProfile game;
        game.id = id->text;
        game.name = name->text;
        game.enabled = enabled->boolean;
        if (const json::Value* quirks = member(item, "quirks", json::Type::Object)) {
            if (const json::Value* graphics = member(*quirks, "graphics", json::Type::String)) {
                game.quirks.graphics = graphics->text;
            }
        }
        for (const GameProfile& other : out) {
            if (other.id == game.id) {
                error = json::describeField(ptr + "/id", *id, "\"" + game.id + "\" is used by two games");
                return false;
            }
        }
        for (std::size_t e = 0; e < exe->items.size(); ++e) {
            if (const GameProfile* other = findGame(out, exe->items[e].text)) {
                error = json::describeField(ptr + "/exe/" + std::to_string(e), exe->items[e],
                                            "\"" + exe->items[e].text + "\" already belongs to " + other->name);
                return false;
            }
            game.exe.push_back(exe->items[e].text);
        }
        out.push_back(std::move(game));
    }
    return true;
}

bool registerGamesFile(config::ConfigLoader& loader, std::string& error)
{
    return loader.registerFile(kGamesFileName, config::embeddedSchema(kGamesFileName), config::embeddedDefault(kGamesFileName),
                               checkGamesDocument, error);
}

GamesLoad loadGames(const std::filesystem::path& folder, const config::FileReader& reader)
{
    GamesLoad out;
    const Document document = readDocument(folder, reader);
    out.error = document.error;
    std::string why;
    out.ok = document.value && gamesFromJson(*document.value, out.games, why);
    if (!out.ok && out.error.empty()) {
        out.error = why;
    }
    return out;
}

const GameProfile* findGame(const std::vector<GameProfile>& games, std::string_view program)
{
    const std::size_t slash = program.find_last_of("\\/");
    const std::string_view file = slash == std::string_view::npos ? program : program.substr(slash + 1);
    for (const GameProfile& game : games) {
        if (std::any_of(game.exe.begin(), game.exe.end(), [&](const std::string& exe) { return sameName(exe, file); })) {
            return &game;
        }
    }
    return nullptr;
}

GameAnswer askGame(const GamesLoad& games, std::string_view program)
{
    GameAnswer answer;
    if (!games.ok) {
        answer.why = "The list of games can't be used: " + games.error;
        return answer;
    }
    const GameProfile* game = findGame(games.games, program);
    if (game == nullptr) {
        answer.why = "This program is not in games.json.";
        return answer;
    }
    answer.on = game->enabled;
    answer.name = game->name;
    answer.quirks = game->quirks;
    answer.why = game->enabled ? games.error : game->name + " is switched off in games.json.";
    return answer;
}

GameAnswer askGameForThisProgram()
{
#if defined(_WIN32)
    std::wstring path(32768, L'\0');  // the longest Windows has
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) {
        return {false, {}, {}, "The name of this program can't be read."};
    }
    path.resize(length);
    const config::ConfigFolder folder = config::resolveConfigFolderFromSystem();
    return askGame(loadGames(folder.ok ? folder.path : std::filesystem::path()), config::pathToUtf8(std::filesystem::path(path)));
#else
    return {true, {}, {}, {}};
#endif
}

bool saveGameEnabled(const std::filesystem::path& folder, const std::string& id, bool enabled, const WriteFileFn& write,
                     std::string& error, const config::FileReader& reader)
{
    const Document document = readDocument(folder, reader);
    error = document.error;
    if (!error.empty() || !document.value) {
        return false;
    }
    json::Value next = *document.value;
    bool found = false;
    for (auto& top : next.members) {
        if (top.first != "games") {
            continue;
        }
        for (json::Value& game : top.second.items) {
            const json::Value* gameId = member(game, "id", json::Type::String);
            if (gameId == nullptr || gameId->text != id) {
                continue;
            }
            for (auto& field : game.members) {
                if (field.first == "enabled") {
                    field.second = json::Value::makeBool(enabled);
                    found = true;
                }
            }
        }
    }
    if (!found) {
        error = "games.json has no game " + id;
        return false;
    }
    return write(folder / kGamesFileName, json::write(next), error);
}

}  // namespace srxr::openxr
