#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>

#include "GameProfiles.h"
#include "Recorder.h"
#include "MaskRenderer.h"
#include "MaskSettings.h"
#include "RigMasks.h"
#include "MaskSwitchWatcher.h"
#include "PanelPicture.h"
#include "PanelShare.h"
#include "RigAnchorStore.h"
#include "ModulePin.h"
#include "RecenterWatcher.h"
#include "WheelShare.h"

namespace srxr
{
// Settings the frame hook reads once, when the game's OpenXR instance is created.
struct FrameHookSettings {
    // Whether the layer works in this program (GameProfiles.h, games.json; SR-09, IF-10). Asked once
    // at each instance creation, before anything else. Off, or an exception: the layer steps aside,
    // asks the runtime for nothing and writes no log, so the last game's log stays. Empty: on.
    std::function<openxr::GameAnswer()> askGame;

    std::filesystem::path logFile;  // the layer's text log, truncated at each instance creation; empty: no log
    uint32_t logQueueLines = 0;     // lines queued for the log writer before new ones are dropped
    uint64_t logMaxBytes = 0;       // a longer log starts over, the full one is kept beside it; 0: no cap
    int64_t timingWindowNs = 0;     // predicted display time one timing summary covers
    uint32_t timingCapacityFrames = 0;  // frames stored per timing window; a full window closes early

    // Called once when the game's instance is created: the layer mode and the test box
    // (MaskSettings.h). Empty: mode passthrough, no settings lines in the log, which is
    // M2's behaviour and what a test gets unless it sets one.
    std::function<MaskSettingsLoad()> loadMaskSettings;
    // Makes the mask renderer at session start in mode mask. Empty, or one that returns
    // nullptr: masking is unavailable and frames pass through (UT-15 puts a fake here).
    MaskRendererFactory makeMaskRenderer;
    // The same for a game that draws with D3D12 (M14). Empty: such a game passes through.
    MaskRendererFactory makeMaskRendererD3D12;

    // Live reload of the test box in mode mask (MaskSettingsWatcher.h): called once when
    // masking is configured, for the file and environment to watch. Empty: no live
    // reload, the box stays as loadMaskSettings gave it (what a test gets unless it sets one).
    // The period is MaskSettings::liveReloadMs (key live_reload_ms, 0 = off).
    std::function<MaskSettingsFile()> maskSettingsFile;
    // At most one "Mask box now" log line per this many nanoseconds while the box changes
    // (plus the last value once it is steady this long); 0 logs every change.
    int64_t maskReloadLogIntervalNs = 0;
    // The masks (M4): called once when masking is configured, for where rig.json lives
    // (RigMasks.h). The masks then come from rig.json, live: a RigMaskWatcher reloads it
    // every live_reload_ms, and test-mask.cfg's box_* keys are ignored. Empty, or a
    // source that is not available (no config folder): the M3 test box from the mask
    // settings, with its live box (what a test gets unless it sets one).
    std::function<RigMaskSource()> rigMaskSource;
    // A new mask mesh (rig.json changed) goes to the GPU in steps of at most this many
    // bytes, one step at the first mask draw of a frame, into buffers the draws don't
    // use; the draws switch to it when it is all in. Bounds the frame-path cost of an
    // edit (SR-07: layer CPU 0.3 ms): the largest mesh the cap allows (65536 vertices,
    // 393216 indices, about 2.6 MB) takes about ten frames at 256 KiB. 0: all in one
    // frame (what a test gets unless it sets one).
    uint32_t maskUploadBytesPerFrame = 0;
    // While the headset menu is shown, rig.json is checked this often if live_reload_ms is
    // longer, so a mask follows a held key. 0: never faster. live_reload_ms 0 stays off.
    uint32_t menuRigCheckMs = 0;
    // The same while a mask in use is lit by a button (M17).
    uint32_t buttonCheckMs = 0;
    // true: the watchers poll on their own threads every live_reload_ms. false: no thread;
    // FrameHookLayer::pollMaskSettings() and pollRigMasks() run one check (unit tests: no sleeps, the
    // layer's injected clock).
    bool maskWatcherThread = true;

    // The launcher's recenter requests (RecenterWatcher.h): called once when the game's
    // instance is created, for the request file to watch. Empty, or one without a stamp
    // function: no recenter (what a test gets unless it sets one).
    std::function<RecenterFile()> recenterFile;
    uint32_t recenterPollMs = 0;  // how often that file is checked; 0: recenter off
    // true: the watcher polls on its own thread. false: no thread; a test calls
    // FrameHookLayer::pollRecenter() for one check.
    bool recenterThread = true;

    // The launcher's mask switches (MaskSwitchWatcher.h): called once when the game's
    // instance is created, for the switches file to read and watch. Empty, or one without
    // both functions: every mask on (what a test gets unless it sets one).
    std::function<MaskSwitchesFile()> maskSwitchesFile;
    uint32_t maskSwitchPollMs = 0;  // how often that file is checked; 0: never read, every mask on
    // true: the watcher polls on its own thread. false: no thread; a test calls
    // FrameHookLayer::pollMaskSwitches() for one check.
    bool maskSwitchThread = true;

    // Where the rig's centre is kept between runs (RigAnchorStore.h): called once when the
    // game's instance is created; only mode mask reads or writes it. Empty, or one without both functions: the
    // centre isn't kept (what a test gets unless it sets one).
    std::function<RigAnchorFile()> rigAnchorFile;
    // Where the launcher reads whether the masks have their place and the headset menu can be
    // shown (LayerState, MenuState), in every mode but off. Called with rigAnchorFile and
    // only when that gave a file. Empty: it isn't told.
    std::function<LayerStateFile()> layerStateFile;
    // How long the runtime may leave a STAGE space unlocated before the launcher is told
    // that the centre is needed, and a recenter request is taken in the game's space instead.
    int64_t stageWaitNs = 0;
    // How long no frame may be maskable (quad views, say) before the launcher is told that
    // masking is off. 0: only when masking falls back for the session.
    int64_t maskOffWaitNs = 0;
    // true: a thread writes each new centre. false: no thread; a test calls
    // FrameHookLayer::pollRigAnchor().
    bool rigAnchorThread = true;

    // The headset menu (HeadsetPanel.h, SR-19), in every mode but off. Each is called once,
    // when the first instance is created. Either one empty: no menu, and none of its hooks
    // (what a test gets unless it sets both).
    std::function<std::unique_ptr<panel::PanelShareOs>(panel::PanelError& error)> makePanelShareOs;
    std::function<std::unique_ptr<panel::PanelPicture>()> makePanelPicture;
    // The least time between two looks for the launcher while there is none; 0: every frame.
    int64_t panelLookupIntervalNs = 0;

    // The launcher's steering angle (WheelShare.h, SR-03), in mode mask. Called once, when
    // the first instance is created. Empty: the wheel's masks stay straight.
    std::function<std::unique_ptr<wheel::WheelShareOs>(panel::PanelError& error)> makeWheelShareOs;
    int64_t wheelLookupIntervalNs = 0;  // as panelLookupIntervalNs

    // The person's hands (HandTracking.h, SR-05), for masks from rig.json. Called at each
    // instance creation; true: ask the runtime for XR_EXT_hand_tracking too. Empty: no hand
    // masks, and the game's instance is created exactly as it asked.
    std::function<bool()> wantHandTracking;

    // Sets up the dump and record of a crash (CrashReporter.h, SR-16), with the game's name.
    // Called at each instance creation, modes passthrough and mask. Empty: none.
    std::function<bool(const std::string& game, std::string& error)> startCrashReports;

    // What records the run once a second (RunRecorder.h; SR-07, SR-08). Called once at instance
    // creation, modes passthrough and mask. Empty: nothing is recorded.
    std::function<diagnostics::RecorderSetup()> recorderSetup;
    bool recorderThread = false;  // false: a test calls sampleRunForTesting

    // Called before a watcher thread starts (run recorder, recenter, mask switches, live box, rig centre); false: it
    // doesn't start (ModulePin.h).
    // Not called for a watcher without a thread. A test sets its own to make it fail.
    bool (*pinModule)() noexcept = &pinThisModule;
};

// BOOTSTRAP ONLY. ConfigLoader and diagnostics.json don't exist yet (build step 2).
// Until they do, these values stand in for diagnostics.json: the log goes to
// %LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log (the system temp folder
// when LOCALAPPDATA is unset, and on other platforms; no log if neither exists,
// never the working directory), and timing is summarised
// once a second, the plan's diagnostics row rate. Recenter requests come from
// systemRecenterFile (%LOCALAPPDATA%\SimRacingXR\config\recenter.request), checked four
// times a second, and the mask switches from systemMaskSwitchesFile (mask-switches.cfg in
// the same folder), checked as often. Replace with values read
// through IF-06 once frontend-dev's ConfigLoader lands.
// The headset menu is the Windows one, and the launcher is looked for once a second.
// The rig's centre is kept in rig-anchor.json beside rig.json (systemRigAnchorFile).
// The mask settings come from loadMaskSettingsFromSystem (MaskSettings.h), the live
// reload watches systemMaskSettingsFile with one box log line a second at most, and
// the renderer comes from makeD3D11MaskRenderer or makeD3D12MaskRenderer (nullptr off Windows), and the masks
// from rig.json in the config folder (systemRigMaskSource).
FrameHookSettings bootstrapFrameHookSettings();
}  // namespace srxr
