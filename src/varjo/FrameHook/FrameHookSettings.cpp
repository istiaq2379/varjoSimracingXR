#include "FrameHookSettings.h"

#include "D3D11MaskRenderer.h"
#include "D3D11PanelPicture.h"
#include "D3D12MaskRenderer.h"
#include "PanelShareWin.h"
#include "PipelineConfig.h"
#include "RunRecorder.h"
#include "WheelShareWin.h"

#include <cstdlib>
#include <system_error>

namespace srxr
{
namespace
{
std::filesystem::path localAppDataOrTemp()
{
#if defined(_WIN32)
    wchar_t* value = nullptr;
    size_t length = 0;
    if (_wdupenv_s(&value, &length, L"LOCALAPPDATA") == 0 && value != nullptr) {
        std::filesystem::path path(value);
        std::free(value);
        if (!path.empty()) {
            return path;
        }
    }
#endif
    // Never fall back to the working directory: inside a game that is the game's own folder.
    std::error_code error;
    std::filesystem::path temp = std::filesystem::temp_directory_path(error);
    return error ? std::filesystem::path() : temp;
}
}  // namespace

FrameHookSettings bootstrapFrameHookSettings()
{
    FrameHookSettings settings;
    settings.askGame = &openxr::askGameForThisProgram;
    const std::filesystem::path base = localAppDataOrTemp();
    if (!base.empty()) {  // empty: no log at all
        settings.logFile = base / "SimRacingXR" / "logs" / "SimRacingXR_Layer.log";
    }
    if (!base.empty()) {
        settings.recorderSetup = [folder = settings.logFile.parent_path()] { return systemRecorderSetup(folder); };
        settings.recorderThread = true;
        settings.startCrashReports = [folder = settings.logFile.parent_path()](const std::string& game, std::string& error) {
            return diagnostics::startCrashReporter(systemCrashSetup(folder, game), error);
        };
    }
    settings.logQueueLines = 64;              // half a minute of the lines written each second if the disk stalls
    settings.logMaxBytes = 32 * 1024 * 1024;  // some ten hours of racing
    settings.timingWindowNs = 1000000000;     // one summary a second
    settings.timingCapacityFrames = 256;      // covers a 1 s window up to 256 Hz
    settings.loadMaskSettings = &loadMaskSettingsFromSystem;
    settings.makeMaskRenderer = &makeD3D11MaskRenderer;
    settings.makeMaskRendererD3D12 = &makeD3D12MaskRenderer;
    settings.maskSettingsFile = &systemMaskSettingsFile;
    settings.maskReloadLogIntervalNs = 1000000000;  // one box line a second while a slider moves
    settings.rigMaskSource = &systemRigMaskSource;
    settings.maskUploadBytesPerFrame = 256 * 1024;  // a cap-sized mesh in about ten frames
    settings.menuRigCheckMs = 100;                  // as often as the launcher writes while a key is held
    settings.buttonCheckMs = 20;                    // about two frames; a check costs microseconds
    settings.maskWatcherThread = true;
    settings.recenterFile = &systemRecenterFile;
    settings.recenterPollMs = 250;            // quick enough for a key press; a check costs microseconds
    settings.recenterThread = true;
    settings.maskSwitchesFile = &systemMaskSwitchesFile;
    settings.maskSwitchPollMs = 250;          // as recenter
    settings.maskSwitchThread = true;
    settings.rigAnchorFile = &systemRigAnchorFile;
    settings.layerStateFile = &systemLayerStateFile;
    settings.stageWaitNs = 3000000000;
    settings.maskOffWaitNs = 3000000000;
    settings.rigAnchorThread = true;
    settings.makePanelShareOs = [](panel::PanelError& error) { return panel::makeWindowsPanelShareOs(error); };
    settings.makePanelPicture = &panel::makeD3D11PanelPicture;
    settings.makeWheelShareOs = [](panel::PanelError& error) { return wheel::makeWindowsWheelShareOs(error); };
    settings.wheelLookupIntervalNs = 1000000000;
    settings.wantHandTracking = [] {
        if (loadMaskSettingsFromSystem().settings.mode != LayerMode::Mask) {
            return false;
        }
        const RigMaskSource source = systemRigMaskSource();
        return source.available && config::loadPipeline(source.folder, source.read).config.hands;
    };
    settings.panelLookupIntervalNs = 1000000000;  // a launcher started after the game shows its menu within a second
    return settings;
}
}  // namespace srxr
