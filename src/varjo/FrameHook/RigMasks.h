#pragma once

// RigMasks: the layer's masks from rig.json, at game start and live (M4 "Masks from a
// rig profile"; SR-01, SR-14, IF-06, IF-08; UT-15). Plain C++17 with no OpenXR or
// platform headers, so it is unit-tested anywhere.
//
// rig.json goes through srxr_config (src/config, frontend-dev): ConfigLoader reads it
// from the config folder, checks it against the embedded schema and RigConfig's extra
// check, and refuses a bad file with the field named, keeping the last good one (a
// missing file means the built-in default, which reproduces the M3 test box).
// activeMasks gives the enabled masks of the active rig, wheel and button box as
// MaskGeometry primitives already inflated by their margin_m; layerMasksFromRig turns
// them into LayerMasks with marginM 0, so nothing is inflated twice.
//
// RigMaskWatcher keeps the masks live: on its own thread, every live_reload_ms (more often
// while the headset menu is shown, setPeriod), it
// stats rig.json; when the stamp changed it reads the file (a file still being written
// is left for the next check), loads it through the same ConfigLoader, rebuilds the
// LayerMask list and the mesh with its alphas (buildMaskMesh) in its own storage, and
// publishes the mesh to the layer's MaskMeshStore (which checks it in full). The release
// hook uploads it on the render thread in steps, one at the first draw of each frame
// (MaskRenderer::beginMeshUpload and stepMeshUpload), and switches to it when it is all
// in. A refused file is logged once per distinct error and the masks in use stay; so do
// they when the file goes away or is empty. A file that can't be read is treated as not
// yet seen: read again at the next check, its cause logged once. Applied changes are logged at most once per logIntervalNs
// (plus the settled state once it has been steady that long), as M3's box watcher does.
//
// Threading and allocation as MaskSettingsWatcher: the thread touches only the file
// functions, its ConfigLoader, the MaskMeshStore and the log sink, never OpenXR, D3D or
// the layer's locks. It allocates (file text, the mesh, log lines); the frame path
// never does. poll() can be called directly with no thread (tests).

#include "ConfigLoader.h"
#include "LayerMasks.h"
#include "MaskSettings.h"
#include "PipelineConfig.h"
#include "RigConfig.h"
#include "WheelShare.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace srxr
{
// Where rig.json comes from, as functions, so tests run without files.
struct RigMaskSource {
    bool available = false;        // false: no config folder (why says so); the layer then uses the M3 test box
    std::string why;
    std::filesystem::path folder;  // the absolute config folder (ConfigStore)
    config::FileReader read;       // reads a file of the folder (config::readFileFromDisk)
    std::function<std::optional<MaskFileStamp>()> stat;  // rig.json's stamp; nullopt: no file
    std::string pathForLog;        // rig.json's full path, for the log
};

// %LOCALAPPDATA%\SimRacingXR\config\rig.json (resolveConfigFolderFromSystem). Never throws.
RigMaskSource systemRigMaskSource();

// The active masks as LayerMasks, in activeMasks' order, named "<owner> <owner id>/<id>".
// marginM is 0: activeMasks already inflated each primitive by its margin_m.
std::vector<LayerMask> layerMasksFromRig(const config::ActiveMasks& active);

// The active rig's outline as the mesh takes it.
MaskOutline maskOutlineFromRig(const config::ActiveMasks& active);

// One rig.json load.
struct RigMaskLoad {
    bool accepted = false;  // the file was read and taken: masks are its masks
    bool usable = false;    // masks hold the masks in use (the file, the last good one or the built-in default)
    config::Source source = config::Source::None;
    std::vector<LayerMask> masks;
    MaskOutline outline;                // the rig's line for the outline view
    detection::HandMaskSettings hands;  // and its hands
    detection::GameLightSettings light;
    std::vector<std::string> logLines;  // ConfigLoader's lines and activeMasks' problems
    std::string error;                  // why the file was refused, when it was
};

// rig.json through one ConfigLoader. Not thread-safe: instance setup uses it first, then
// only the watcher thread. pipeline.json is read once, in the constructor: a mask source it
// leaves out is never in a load (M10, IF-07).
class RigMaskReader
{
public:
    explicit RigMaskReader(const RigMaskSource& source);

    // Loads text as rig.json's content (what the source's read returned; Missing for no file).
    RigMaskLoad load(const config::FileRead& text);
    // Reads rig.json through the source, then loads it.
    RigMaskLoad loadFromSource();

    const RigMaskSource& source() const { return m_source; }

private:
    RigMaskSource m_source;
    std::shared_ptr<config::FileRead> m_next;  // what the loader's reader hands back
    config::ConfigLoader m_loader;
    config::PipelineConfig m_pipeline;
    std::vector<std::string> m_pipelineLines;  // for the first load's log lines
};

class RigMaskWatcher
{
public:
    using ClockNs = std::function<int64_t()>;
    using LogSink = std::function<void(const std::string&)>;

    // reader: the reader instance setup loaded rig.json with (the watcher owns it from
    // now on). startStamp: rig.json's stamp before that load (nullopt: no file then), so
    // an unchanged file isn't loaded again. store receives every applied mesh.
    RigMaskWatcher(std::unique_ptr<RigMaskReader> reader, std::optional<MaskFileStamp> startStamp, MaskMeshStore& store, MaskMeshLimits limits,
        int64_t logIntervalNs);
    ~RigMaskWatcher();  // stop()

    RigMaskWatcher(const RigMaskWatcher&) = delete;
    RigMaskWatcher& operator=(const RigMaskWatcher&) = delete;

    // The launcher's mask switches (MaskSwitches.h, FrameHookLayer::maskSwitches). switchBits
    // returns packMaskSwitches' word, read without a lock; allMasks are the masks the mesh in
    // use was built from, before any switch; builtWith is the word that mesh was built with.
    // From then on each poll compares the word with the one the mesh in use was built with
    // and, when it differs, builds the mesh again from the last accepted masks with only the
    // groups switched on (switchedOnMasks) and publishes it, with rig.json unchanged too. A
    // rig.json change is built with the switches of that moment. Every mask off gives an
    // empty mesh (no_masks), not a fallback. With kMaskOutlineOn in the word, the mesh is the
    // outline view's, with the line of outline (from then on rig.json's). Call before
    // start(). Without it, every mask is drawn and no line.
    using SwitchBits = std::function<uint32_t()>;
    void setMaskSwitches(SwitchBits switchBits, std::vector<LayerMask> allMasks, uint32_t builtWith, const MaskOutline& outline = {},
        const detection::HandMaskSettings& hands = {}, const detection::GameLightSettings& light = {});

    // The buttons that light masks (M17, IF-05): pressed returns those held now. While one of
    // a mask's is held, the mesh has that mask with real_world 1. Such a press is a mesh like
    // any other change's, so it shows a check and an upload later. Only the first is logged.
    // Call before start(), from no other thread after it.
    using Pressed = std::function<wheel::PressedButtons()>;
    void setButtons(Pressed pressed);

    // One check at time nowNs (monotonic). Log lines are appended to logLines.
    void poll(int64_t nowNs, std::vector<std::string>& logLines);

    // How often the thread polls: every periodMs, or every fastMs while wantFast says so and
    // that is shorter (fastMs 0: never). The thread asks wantFast itself, at least every
    // fastMs, so whoever changes its answer needn't wake the thread; it must not wait.
    // buttonMs: the same while a mask in use has a button (0: never).
    // Call before start().
    void setPeriod(uint32_t periodMs, uint32_t fastMs, std::function<bool()> wantFast, uint32_t buttonMs = 0);
    uint32_t periodMs() const;  // the one that holds now

    // Runs poll every periodMs() on a thread, lines to sink. False, with the cause, when the
    // thread can't start (the masks then stay as loaded). The period must be > 0.
    bool start(ClockNs clock, LogSink sink, std::string& error);
    // The same with one fixed period.
    bool start(uint32_t periodMs, ClockNs clock, LogSink sink, std::string& error);
    void stop() noexcept;  // wakes and joins the thread; safe when not started and twice

    uint64_t appliedChanges() const;  // meshes published by poll for a rig.json change
    uint64_t switchChanges() const;   // meshes published by poll for a change of the mask switches
    uint64_t lightChanges() const;    // meshes published by poll for a button
    uint64_t checks() const;

private:
    std::vector<LayerMask> wantedMasks(const std::vector<LayerMask>& all, uint32_t bits, const wheel::PressedButtons& lit, uint32_t* hidden) const;
    void noteButtons();  // after a change of m_allMasks
    uint32_t shortestLookMs() const;
    void pollLocked(int64_t nowNs, std::vector<std::string>& logLines);
    void logApplied(std::vector<std::string>& logLines) const;
    void applySwitchesLocked(std::vector<std::string>& logLines);

    std::unique_ptr<RigMaskReader> m_reader;
    MaskMeshStore& m_store;
    const MaskMeshLimits m_limits;
    const int64_t m_logIntervalNs;

    mutable std::mutex m_pollMutex;  // the poll state below; never taken on the frame path
    std::optional<MaskFileStamp> m_lastStamp;
    bool m_reportedMissing = false;
    bool m_reportedEmpty = false;
    std::string m_lastError;
    detection::Mesh m_mesh;          // the watcher's own build storage
    std::vector<float> m_alphas;
    std::vector<std::string> m_appliedLines;  // the last applied change, for the log
    bool m_loggedAny = false;
    int64_t m_lastLogNs = 0;
    bool m_pendingLog = false;
    uint64_t m_applied = 0;
    SwitchBits m_switchBits;           // empty: no switches, every mask drawn
    std::vector<LayerMask> m_allMasks;  // the last accepted masks, every group
    MaskOutline m_outline;              // and their line
    detection::HandMaskSettings m_hands;  // the same for the hands
    detection::GameLightSettings m_light;  // and the shade
    uint32_t m_builtSwitches = 0;       // the switch word the mesh in use was built with
    uint64_t m_switchChanges = 0;
    Pressed m_pressed;                  // empty: no buttons
    wheel::PressedButtons m_builtLit{};  // the buttons the mesh in use is lit for, in the masks' order
    uint64_t m_lightChanges = 0;
    std::atomic<bool> m_hasButtons{false};  // a mask in m_allMasks has one
    uint64_t m_checks = 0;

    // Set before start(), then only read.
    uint32_t m_periodMs = 0;
    uint32_t m_fastMs = 0;
    uint32_t m_buttonMs = 0;
    std::function<bool()> m_wantFast;

    std::mutex m_threadMutex;
    std::condition_variable m_wake;
    bool m_stopping = false;
    std::thread m_thread;
};

// The mesh for a mask list as the layer logs and publishes it: buildMaskMesh within
// limits, then one summary line after the per-mask lines in lines. Returns the counts;
// mesh and alphas hold the mesh (empty when no mask could be drawn). outline: as in
// buildMaskMesh.
MaskMeshCounts buildLayerMesh(const std::vector<LayerMask>& masks, const MaskMeshLimits& limits, detection::Mesh& mesh, std::vector<float>& alphas,
    std::vector<std::string>& lines, const char* summaryPrefix, const MaskOutline* outline = nullptr);

// outline when switchBits asks for the outline view, else nullptr.
// The hands with these switches: none with hands off, and no wider ring with the wheel off.
inline detection::HandMaskSettings wantedHands(detection::HandMaskSettings hands, uint32_t switchBits)
{
    hands.enabled = hands.enabled && (switchBits & kMaskSwitchHandsOff) == 0;
    if ((switchBits & kMaskSwitchWheelOff) != 0) {
        hands.rim.reset();
    }
    return hands;
}

inline const MaskOutline* wantedOutline(const MaskOutline& outline, uint32_t switchBits)
{
    return (switchBits & kMaskOutlineOn) != 0 ? &outline : nullptr;
}
}  // namespace srxr
