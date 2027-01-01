// RunRecorder: the layer's side of diagnostics' Recorder (M11; SR-07, SR-08, SR-15; UT-16).
#include "RunRecorder.h"

#include "Profiler.h"

#include "ConfigFile.h"
#include "DiagnosticsConfig.h"

#include <chrono>
#include <ctime>
#include <memory>
#include <string>
#include <utility>

namespace srxr
{
namespace
{
std::string timeText(const char* format, bool utc)
{
    const std::time_t now = std::time(nullptr);
    std::tm parts{};
#if defined(_WIN32)
    if (utc) {
        gmtime_s(&parts, &now);
    } else {
        localtime_s(&parts, &now);
    }
#else
    if (utc) {
        gmtime_r(&now, &parts);
    } else {
        localtime_r(&now, &parts);
    }
#endif
    char text[40] = "";
    std::strftime(text, sizeof(text), format, &parts);
    return text;
}
}  // namespace

decltype(diagnostics::RecorderSetup::settings) recorderSettingsFrom(std::filesystem::path folder, config::FileReader read, DiagnosticsStamp stamp)
{
    struct State {
        config::ConfigLoader loader;
        DiagnosticsStamp stamp;
        bool loaded = false;
        std::optional<MaskFileStamp> seen;
    };
    auto state = std::make_shared<State>(State{config::ConfigLoader(std::move(folder), std::move(read)), std::move(stamp), false, std::nullopt});
    return [state](const std::function<void(const std::string&)>& log) -> std::optional<diagnostics::RecorderSettings> {
        const std::optional<MaskFileStamp> now = state->stamp ? state->stamp() : std::nullopt;
        if (state->loaded && now == state->seen) {
            return std::nullopt;
        }
        state->loaded = true;
        state->seen = now;  // taken before the read: a save in between is read again
        const config::DiagnosticsLoad load = config::loadDiagnosticsConfig(state->loader);
        for (const std::string& line : load.load.logLines) {
            log(line);
        }
        if (!load.ok) {
            return std::nullopt;
        }
        diagnostics::RecorderSettings settings;
        settings.csv = load.config.development;
        settings.sampleMs = load.config.sampleMs;
        settings.keepCsv = load.config.keepCsv;
        settings.timesMb = load.config.timesMb;
        diagnostics::setProfiling(load.config.development && load.config.tracy);  // a profiling build only
        settings.health.warmupS = load.config.warmupS;
        settings.health.hookBudgetMs = load.config.hookCpuBudgetMs;
        settings.health.maskGpuBudgetMs = load.config.maskGpuBudgetMs;
        return settings;
    };
}

diagnostics::CrashSetup systemCrashSetup(const std::filesystem::path& logFolder, const std::string& game)
{
    diagnostics::CrashSetup setup;
    setup.folder = logFolder;
    setup.program = game;
    setup.date = timeText("%Y-%m-%dT%H:%M:%SZ", true);
    setup.fileStamp = timeText("%Y%m%d-%H%M%S", false);
    config::ConfigLoader loader(systemRigMaskSource().folder, config::readFileFromDisk);
    const config::DiagnosticsLoad load = config::loadDiagnosticsConfig(loader);  // the recorder logs what is wrong with it
    if (load.ok) {
        setup.keep = load.config.keepCrashes;
        setup.withData = load.config.crashDumpWithData;
    }
    return setup;
}

diagnostics::RecorderSetup systemRecorderSetup(const std::filesystem::path& logFolder)
{
    diagnostics::RecorderSetup setup;
    setup.folder = logFolder;
    setup.probe = diagnostics::makeSystemMemoryProbe();
    setup.clockNs = [] {
        return static_cast<int64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    setup.crash = [] { return diagnostics::crashReporterOn() ? std::optional<bool>(diagnostics::crashReported()) : std::nullopt; };
    setup.date = timeText("%Y-%m-%dT%H:%M:%SZ", true);
    setup.fileStamp = timeText("%Y%m%d-%H%M%S", false);
    const RigMaskSource source = systemRigMaskSource();  // the config folder, resolved the same way
    const std::filesystem::path file = systemConfigFile(config::kDiagnosticsFileName);
    setup.settings = recorderSettingsFrom(source.folder, config::readFileFromDisk, [file] { return stampFile(file); });
    return setup;
}
}  // namespace srxr
