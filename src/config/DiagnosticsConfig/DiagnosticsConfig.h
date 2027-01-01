#pragma once

// DiagnosticsConfig: diagnostics.json, what the layer writes down while a game runs (M11;
// SR-14, SR-15, IF-06; UT-16). Plain C++17. schemas/diagnostics.schema.json describes each field.

#include "ConfigLoader.h"
#include "JsonValue.h"

#include <string>

namespace srxr::config {

inline constexpr const char* kDiagnosticsFileName = "diagnostics.json";

struct DiagnosticsConfig {
    bool development = false;  // mode
    int sampleMs = 0;
    int keepCsv = 0;
    double warmupS = 0.0;
    int timesMb = 50;                // optional in the file, as the next three
    bool tracy = false;              // in a profiling build only
    int keepCrashes = 10;
    bool crashDumpWithData = false;  // crash.dump
    double hookCpuBudgetMs = 0.0;
    double maskGpuBudgetMs = 0.0;
};

// From a document that passed the schema.
bool diagnosticsFromJson(const json::Value& document, DiagnosticsConfig& out, std::string& error);

// Registers diagnostics.json with its embedded schema and default.
bool registerDiagnosticsFile(ConfigLoader& loader, std::string& error);

struct DiagnosticsLoad {
    bool ok = false;  // config is usable: the file's, the last good one or the built-in one
    DiagnosticsConfig config;
    LoadResult load;
};
// loader.load("diagnostics.json"); registers the file first if the loader doesn't know it.
DiagnosticsLoad loadDiagnosticsConfig(ConfigLoader& loader);

}  // namespace srxr::config
