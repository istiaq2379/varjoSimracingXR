// LayerState: reads layer-state.json (SR-04, SR-19, IF-08).
#include "LayerState.h"

#include "JsonValue.h"

#include <utility>

namespace srxr::frontend::menu {

namespace json = srxr::config::json;

namespace {

constexpr double kVersion = 1;

struct CentreWord {
    const char* text;
    Centre centre;
};
constexpr CentreWord kCentreWords[] = {
    {"restored", Centre::Restored}, {"set", Centre::Set}, {"needed", Centre::Needed},
    {"default", Centre::Default},   {"off", Centre::Off}};

// The member when it has this type, else nullptr.
const json::Value* member(const json::Value& object, const char* name, json::Type type)
{
    const json::Value* value = object.find(name);
    return value != nullptr && value->type == type ? value : nullptr;
}

}  // namespace

bool operator==(const LayerState& a, const LayerState& b)
{
    return a.running == b.running && a.centre == b.centre && a.reason == b.reason && a.menuOn == b.menuOn &&
           a.menuReason == b.menuReason && a.processId == b.processId;
}

std::filesystem::path layerStatePath(const std::filesystem::path& dataRoot)
{
    return dataRoot.empty() ? dataRoot : (dataRoot / "SimRacingXR" / "layer-state.json").lexically_normal();
}

std::optional<LayerState> parseLayerState(std::string_view text)
{
    const json::ParseResult parsed = json::parse(text);
    if (!parsed.ok || parsed.value.type != json::Type::Object) {
        return std::nullopt;
    }
    const json::Value* version = member(parsed.value, "version", json::Type::Number);
    const json::Value* session = member(parsed.value, "session", json::Type::String);
    const json::Value* centre = member(parsed.value, "centre", json::Type::String);
    const json::Value* process = member(parsed.value, "process_id", json::Type::Number);
    if (version == nullptr || version->number != kVersion || session == nullptr || centre == nullptr || process == nullptr ||
        !process->integer || !(process->number >= 1 && process->number <= 4294967295.0)) {
        return std::nullopt;
    }
    if (session->text != "running" && session->text != "ended") {
        return std::nullopt;
    }
    LayerState state;
    state.running = session->text == "running";
    state.processId = static_cast<std::uint32_t>(process->number);
    if (const json::Value* reason = member(parsed.value, "reason", json::Type::String)) {
        state.reason = reason->text;
    }
    if (const json::Value* menu = parsed.value.find("menu")) {
        if (menu->type != json::Type::String || (menu->text != "on" && menu->text != "off")) {
            return std::nullopt;
        }
        state.menuOn = menu->text == "on";
    }
    if (const json::Value* reason = member(parsed.value, "menu_reason", json::Type::String)) {
        state.menuReason = reason->text;
    }
    for (const CentreWord& word : kCentreWords) {
        if (centre->text == word.text) {
            state.centre = word.centre;
            return state;
        }
    }
    return std::nullopt;
}

bool centreNeeded(const std::optional<LayerState>& state)
{
    return state && state->running && state->centre == Centre::Needed;
}

bool maskingOff(const std::optional<LayerState>& state)
{
    return state && state->running && state->centre == Centre::Off;
}

bool menuOff(const std::optional<LayerState>& state)
{
    return state && state->running && !state->menuOn;
}

std::string menuOffText(const std::optional<LayerState>& state)
{
    if (!menuOff(state)) {
        return "";
    }
    return state->menuReason.empty() ? "The menu can't be shown in this game." : state->menuReason;
}

std::string centreText(const std::optional<LayerState>& state, const std::string& recenterKey)
{
    if (!state) {
        return "Centre: no game with the layer is running.";
    }
    if (!state->running) {
        return "Centre: the game's OpenXR session has ended.";
    }
    const std::string reason = state->reason.empty() ? "" : " " + state->reason;
    const std::string sit =
        "Sit in your driving position and " + (recenterKey.empty() ? std::string("choose Recenter") : "press " + recenterKey) + ".";
    switch (state->centre) {
    case Centre::Restored: return "Centre: restored from the last time.";
    case Centre::Set: return "Centre: set.";
    case Centre::Default: return "Centre: none saved yet. " + sit;
    case Centre::Off: return "No masks in this game." + reason;
    case Centre::Needed: break;
    }
    return sit + reason;
}

LayerStateReader::LayerStateReader(std::filesystem::path file, ReadTextFn readText, IsRunningFn isRunning)
    : file_(std::move(file)), readText_(std::move(readText)), isRunning_(std::move(isRunning))
{
}

const std::optional<LayerState>& LayerStateReader::poll()
{
    state_.reset();
    const std::optional<std::string> text = file_.empty() ? std::nullopt : readText_(file_);
    if (!text || (!goneText_.empty() && *text == goneText_)) {
        return state_;
    }
    goneText_.clear();
    state_ = parseLayerState(*text);
    if (state_ && !isRunning_(state_->processId)) {
        state_.reset();
        goneText_ = *text;
    }
    return state_;
}

}  // namespace srxr::frontend::menu
