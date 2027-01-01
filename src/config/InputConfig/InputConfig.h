#pragma once

// InputConfig: input.json, the steering wheel the launcher reads (M7; SR-03, SR-14, IF-03;
// UT-01, UT-18) and the bench's keys and steps (M8; UT-10), and
// what keys and buttons do in a game (M8c; SR-18, UT-37). Plain C++17. schemas/input.schema.json describes each field.

#include "ConfigLoader.h"
#include "JsonValue.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace srxr::config {

inline constexpr const char* kInputFileName = "input.json";
inline constexpr long long kInputFileVersion = 1;

enum class WheelAxisName { X, Y, Z, Rx, Ry, Rz };
const char* toString(WheelAxisName axis);  // "x" ... "rz", as in the file

// What a key does on the bench, in the order of the schema.
enum class BenchAction {
    NextMask,
    Move,
    Turn,
    Size,
    AxisX,
    AxisY,
    AxisZ,
    More,
    Less,
    Finer,
    Coarser,
    MaskOnOff,
    WithWheel,
    Hands,
    SeeMasks,
    Surroundings,
    ShowCabin,
    ShowWheel,
    ShowButtonBox,
    MeasureRim,
    Recenter,
    Passthrough,
    ViewOffset,
    AddAnchor,
    DeleteAnchors,
    Help,
};
inline constexpr std::size_t kBenchActions = static_cast<std::size_t>(BenchAction::Help) + 1;
const char* toString(BenchAction action);  // "next_mask" ... "help", as in the file

struct BenchConfig {
    double moveStepM = 0.0;
    double turnStepDeg = 0.0;
    double pinchReachM = 0.0;
    double handleM = 0.0;
    int saveMs = 0;
    std::array<char, kBenchActions> keys{};  // lower case; '\t', ' ' and '\r' for tab, space and enter
};
bool operator==(const BenchConfig& a, const BenchConfig& b);

// What this typed character does; '=' counts as '+' and '_' as '-' (the same keys without
// Shift), capitals as small letters. nullopt: nothing.
std::optional<BenchAction> benchAction(const BenchConfig& bench, char typed);
// A key for the person: "Tab", "Space", "Enter", else the character.
std::string keyName(char key);

// What a mapped key or button does (M8c; SR-18, IF-11), in the order of the schema.
enum class InputAction { Recenter, Cabin, Wheel, ButtonBox, AllMasks, Mask, Outline, NextWheel, NextButtonBox };
inline constexpr std::size_t kInputActions = static_cast<std::size_t>(InputAction::NextButtonBox) + 1;
const char* toString(InputAction action);  // "recenter" ... "next_button_box", as in the file

// Either a key or a button of a game controller.
struct Binding {
    InputAction action = InputAction::Recenter;
    std::string mask;    // InputAction::Mask: the mask's id in rig.json
    std::string key;     // "Ctrl+F5"; empty: a button
    std::string device;  // the controller's name, as Windows shows it
    int button = 0;      // from 1
};
bool operator==(const Binding& a, const Binding& b);
std::string describeInput(const Binding& binding);  // "Ctrl+F5", "button 7 of Some Wheel"

struct InputConfig {
    std::string schemaRef;  // "$schema" as written; empty: not in the file
    std::optional<std::string> device;  // null in the file: the first wheel found
    WheelAxisName axis = WheelAxisName::X;
    bool invert = false;
    int pollMs = 0;
    std::vector<Binding> actions;      // missing in the file: none
    std::optional<BenchConfig> bench;  // missing in the file: benchConfig gives the built-in one
};

bool operator==(const InputConfig& a, const InputConfig& b);
inline bool operator!=(const InputConfig& a, const InputConfig& b) { return !(a == b); }

// From a document that passed the schema. Refuses a key or button given to two actions, and names both.
bool inputFromJson(const json::Value& document, InputConfig& out, std::string& error);
// inputFromJson(parse(inputToJson(c))) == c.
std::string inputToJson(const InputConfig& config);

// The file's bench section, else the built-in input.json's.
BenchConfig benchConfig(const InputConfig& config);

// Registers input.json with its embedded schema and default.
bool registerInputFile(ConfigLoader& loader, std::string& error);

struct InputLoad {
    bool ok = false;
    InputConfig config;
    LoadResult load;
};

// loader.load("input.json"); registers the file first if the loader doesn't know it.
InputLoad loadInputConfig(ConfigLoader& loader);

}  // namespace srxr::config
