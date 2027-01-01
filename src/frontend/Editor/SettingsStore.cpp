// SettingsStore: opening, checking and saving the config files (SR-14, IF-06, IF-08).
#include "SettingsStore.h"

#include "DesktopPanel.h"
#include "DiagnosticsConfig.h"
#include "EmbeddedConfig.h"
#include "GameProfiles.h"
#include "InputConfig.h"
#include "MaskHotkeys.h"
#include "MenuHotkey.h"
#include "PictureFinderConfig.h"
#include "PipelineConfig.h"
#include "RecenterHotkey.h"
#include "RigConfig.h"
#include "RigMaskPanelConfig.h"
#include "RimCalibration.h"
#include "SrxrCli.h"
#include "TestMaskPanelConfig.h"

#include <utility>

namespace srxr::frontend::editor {

namespace json = config::json;

namespace {

constexpr const char* kLauncherFile = "launcher.json";

// Each section, as the launcher and srxr read it.
bool checkLauncher(const json::Value& document, std::string& error)
{
    const std::string text = json::write(document);
    const auto refuse = [&error](const std::string& why) {
        if (error.empty()) {
            error = why;
        }
    };
    error.clear();
    if (const cli::GameListResult games = cli::parseGameList(text); !games.ok) {
        refuse(games.error);
    }
    if (const testmask::PanelConfigResult panel = testmask::parsePanelConfig(text); !panel.ok && !panel.sectionMissing) {
        refuse(panel.error);
    }
    const rigmask::RigLimitsResult limits = rigmask::rigLimitsFromSchema(config::embeddedSchema(config::kRigFileName));
    if (const rigmask::RigPanelConfigResult panel = rigmask::parseRigPanelConfig(text, limits.limits); !panel.ok && !panel.sectionMissing) {
        refuse(panel.error);
    }
    const recenter::SectionResult recenter = recenter::parseRecenterSection(text);
    if (!recenter.ok && !recenter.sectionMissing) {
        refuse(recenter.error);
    }
    // One key for two jobs: the launcher would leave the second job without a key.
    const std::optional<recenter::Hotkey> recenterKey = recenter.ok ? std::optional(recenter.hotkey) : std::nullopt;
    maskswitch::HotkeysLoad keys = maskswitch::parseMaskHotkeys(text);
    maskswitch::refuseRepeatedHotkeys(keys, recenterKey);
    for (const maskswitch::GroupHotkey& key : keys.keys) {
        if (!key.error.empty()) {
            refuse(key.error);
        }
    }
    menu::MenuConfig menu = menu::parseMenuConfig(text);
    menu::refuseRepeatedHotkey(menu, recenterKey, keys);
    if (!menu.error.empty()) {
        refuse(menu.error);
    }
    for (const std::vector<std::string>& problems : {keys.problems, menu.problems, menu::parseDesktopConfig(text).problems, picture::parseSettings(text).problems}) {
        if (!problems.empty()) {
            refuse(problems.front());
        }
    }
    return error.empty();
}

}  // namespace

const std::vector<SettingsFile>& settingsFiles()
{
    static const std::vector<SettingsFile> files = {
        {config::kRigFileName, "Rig and masks", "It shows in the game at once."},
        {config::kCalibrationFileName, "Calibration", "The launcher uses it within a second."},
        {config::kInputFileName, "Wheel, buttons and keys", "The launcher uses it within a second."},
        {"games.json", "Games", "It counts from the next start of a game."},
        {"pipeline.json", "Parts that run", "It counts from the next start of the launcher and of a game."},
        {"diagnostics.json", "Diagnostics", "It counts from the next start of a game."},
        {kLauncherFile, "Launcher and headset menu", "It counts from the next start of the launcher."},
    };
    return files;
}

SettingsStore::SettingsStore(std::filesystem::path folder, ReplaceFileFn replace, config::FileReader reader)
    : folder_(std::move(folder)), replace_(std::move(replace)), reader_(std::move(reader)), checker_(folder_)
{
    if (!config::registerRigFile(checker_, error_) || !config::registerCalibrationFile(checker_, error_) ||
        !config::registerInputFile(checker_, error_) || !openxr::registerGamesFile(checker_, error_) ||
        !config::registerPipelineFile(checker_, error_) || !config::registerDiagnosticsFile(checker_, error_) ||
        !checker_.registerFile(kLauncherFile, config::embeddedSchema(kLauncherFile), config::embeddedDefault(kLauncherFile), checkLauncher, error_)) {
        return;
    }
    error_.clear();
    for (const SettingsFile& file : settingsFiles()) {
        schemas_[file.name] = json::parse(config::embeddedSchema(file.name)).value;
    }
}

const json::Value& SettingsStore::schema(const std::string& name) const
{
    static const json::Value none;
    const auto found = schemas_.find(name);
    return found != schemas_.end() ? found->second : none;
}

SettingsStore::Opened SettingsStore::open(const std::string& name) const
{
    Opened opened;
    if (!error_.empty() || schemas_.count(name) == 0) {
        opened.error = error_.empty() ? "no such file: " + name : error_;
        return opened;
    }
    config::FileRead read = reader_(folder_ / name);
    if (read.status == config::FileRead::Status::Failed) {
        opened.error = name + " can't be read: " + read.error;
        return opened;
    }
    opened.exists = read.status == config::FileRead::Status::Ok;
    opened.text = std::move(read.text);
    const config::LoadResult checked = checker_.check(name, opened.exists ? std::string_view(opened.text) : config::embeddedDefault(name));
    if (!checked.accepted) {
        opened.error = checked.error;
        return opened;
    }
    opened.document = *checked.config;
    opened.ok = true;
    return opened;
}

std::string SettingsStore::check(const std::string& name, const json::Value& document) const
{
    const config::LoadResult checked = checker_.check(name, json::write(document));
    return checked.accepted ? std::string() : checked.error;
}

bool SettingsStore::save(const std::string& name, const json::Value& document, Opened& opened, std::string& error) const
{
    error = opened.ok ? check(name, document) : opened.error;
    if (!error.empty()) {
        return false;
    }
    const config::FileRead now = reader_(folder_ / name);
    if (now.status == config::FileRead::Status::Failed) {
        error = name + " can't be read: " + now.error;
        return false;
    }
    const bool exists = now.status == config::FileRead::Status::Ok;
    if (exists != opened.exists || (exists && now.text != opened.text)) {
        error = name + " was changed meanwhile";
        return false;
    }
    std::string text = json::write(document);
    if (!writeFileAtomic(folder_ / name, text, replace_, error)) {
        return false;
    }
    opened = {true, document, true, std::move(text), {}};
    return true;
}

}  // namespace srxr::frontend::editor
