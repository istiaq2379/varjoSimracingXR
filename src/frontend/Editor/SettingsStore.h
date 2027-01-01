// SettingsStore: every config file as the editor opens and saves it (M18; SR-14, IF-06, IF-08,
// UT-22). Owner: frontend-dev.
//
// A file is checked with the same schema and the same checks as by the program that reads it, so
// nothing is saved that the layer or the launcher would refuse. Portable C++17. UI thread only.
#pragma once

#include "ConfigLoader.h"
#include "FileAccess.h"  // ReplaceFileFn
#include "JsonValue.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace srxr::frontend::editor {

struct SettingsFile {
    std::string name;    // "rig.json"
    std::string title;   // "Rig and masks"
    std::string effect;  // when a change shows, one sentence
};
const std::vector<SettingsFile>& settingsFiles();

class SettingsStore {
public:
    SettingsStore(std::filesystem::path folder, ReplaceFileFn replace, config::FileReader reader = config::readFileFromDisk);

    // Why nothing can be edited; empty: all is well.
    const std::string& error() const { return error_; }

    const config::json::Value& schema(const std::string& name) const;

    struct Opened {
        bool ok = false;
        config::json::Value document;  // the file's, or the built-in one when there is no file
        bool exists = false;
        std::string text;              // the file's
        std::string error;             // why it can't be edited; names the field
    };
    Opened open(const std::string& name) const;

    // Why this document would be refused, with the field named; empty: it may be saved.
    std::string check(const std::string& name, const config::json::Value& document) const;

    // Replaces the file, unless it isn't any more as it was opened. opened is then as saved.
    // Comments in the file are lost. False with the cause.
    bool save(const std::string& name, const config::json::Value& document, Opened& opened, std::string& error) const;

private:
    std::filesystem::path folder_;
    ReplaceFileFn replace_;
    config::FileReader reader_;
    config::ConfigLoader checker_;
    std::map<std::string, config::json::Value> schemas_;
    std::string error_;
};

}  // namespace srxr::frontend::editor
