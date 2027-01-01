#pragma once

// PipelineConfig: pipeline.json, which parts run and how they connect (M10; SR-14, IF-07;
// UT-19). Plain C++17. The names a field takes are the enums of schemas/pipeline.schema.json,
// so an unknown one is refused at load with the field named. A new part needs its code, its
// name there and its value here; whoever builds the part switches on that value.

#include "ConfigLoader.h"
#include "JsonValue.h"

#include <string>

namespace srxr::config {

inline constexpr const char* kPipelineFileName = "pipeline.json";

enum class AngleSource { DirectInput, IRacing, None };
enum class HandFilter { OneEuro, None };

// The members start as the built-in config/pipeline.json has them.
struct PipelineConfig {
    AngleSource angleSource = AngleSource::DirectInput;
    bool cabin = true;  // mask_sources
    bool wheel = true;
    bool buttonBox = true;
    bool hands = true;
    HandFilter handFilter = HandFilter::OneEuro;
    // anchor_source and render_route have one name each so far, so there is nothing to choose.
};
bool operator==(const PipelineConfig& a, const PipelineConfig& b);

// From a document that passed the schema.
bool pipelineFromJson(const json::Value& document, PipelineConfig& out, std::string& error);

// Registers pipeline.json with its embedded schema and default.
bool registerPipelineFile(ConfigLoader& loader, std::string& error);

struct PipelineLoad {
    PipelineConfig config;  // always usable: the file's, else the built-in one
    std::string error;      // why a file that is there isn't used; empty: it is, or there is none
    LoadResult load;
};
// Reads pipeline.json of this folder once. Throws only what reader throws.
PipelineLoad loadPipeline(const std::filesystem::path& folder, const FileReader& reader = readFileFromDisk);

}  // namespace srxr::config
