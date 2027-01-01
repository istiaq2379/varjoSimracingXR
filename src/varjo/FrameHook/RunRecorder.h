#pragma once

// RunRecorder: what the layer gives diagnostics' Recorder (M11; SR-07, SR-08, SR-15, UT-16):
// diagnostics.json as its settings, and the system's folder, clock and memory probe.

#include "CrashReporter.h"
#include "RigMasks.h"
#include "Recorder.h"

#include <filesystem>
#include <functional>
#include <optional>

namespace srxr
{
// diagnostics.json's stamp, or nullopt without a file.
using DiagnosticsStamp = std::function<std::optional<MaskFileStamp>()>;

// Loads diagnostics.json on the first call and after each save. A refused file leaves the
// settings in use as they are and is logged once.
decltype(diagnostics::RecorderSetup::settings) recorderSettingsFrom(std::filesystem::path folder, config::FileReader read, DiagnosticsStamp stamp);

// The real one: CSV and summary in logFolder. The layer adds the game, its mode and the log.
diagnostics::RecorderSetup systemRecorderSetup(const std::filesystem::path& logFolder);
// The same for crash reports (M19, SR-16), with how many to keep from diagnostics.json.
diagnostics::CrashSetup systemCrashSetup(const std::filesystem::path& logFolder, const std::string& game);
}  // namespace srxr
