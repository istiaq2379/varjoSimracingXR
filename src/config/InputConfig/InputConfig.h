#pragma once

// InputConfig: input.json, the steering wheel the launcher reads (M7; SR-03, SR-14, IF-03;
// UT-01, UT-18). Plain C++17. schemas/input.schema.json describes each field.

#include "ConfigLoader.h"
#include "JsonValue.h"

#include <optional>
#include <string>

namespace srxr::config {

inline constexpr const char* kInputFileName = "input.json";
inline constexpr long long kInputFileVersion = 1;

enum class WheelAxisName { X, Y, Z, Rx, Ry, Rz };
const char* toString(WheelAxisName axis);  // "x" ... "rz", as in the file

struct InputConfig {
    std::string schemaRef;  // "$schema" as written; empty: not in the file
    std::optional<std::string> device;  // null in the file: the first wheel found
    WheelAxisName axis = WheelAxisName::X;
    bool invert = false;
    int pollMs = 0;
};

bool operator==(const InputConfig& a, const InputConfig& b);
inline bool operator!=(const InputConfig& a, const InputConfig& b) { return !(a == b); }

// From a document that passed the schema.
bool inputFromJson(const json::Value& document, InputConfig& out, std::string& error);
// inputFromJson(parse(inputToJson(c))) == c.
std::string inputToJson(const InputConfig& config);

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
