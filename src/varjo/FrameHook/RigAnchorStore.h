#pragma once

// RigAnchorStore: keeps the rig's centre in rig-anchor.json, so it is still there after a
// restart (M5; SR-04, SR-11, UT-12, UT-15). The text form is RigAnchor.h's; only the layer
// writes the file.
//
// The frame path hands a new centre over with trySave: a copy under a lock it only tries,
// never a wait, an allocation or a file. The writer thread turns it into text and replaces
// the file in one step. Two centres in quick succession may become one write, of the last.
//
// A file that can't be used (damaged, unreadable) is refused with a log line and left as it
// is; the next centre replaces it. A write that fails is logged and that centre is lost at
// the next restart; the session goes on with it.
//
// The same thread writes layer-state.json, where the launcher reads whether the masks have
// their place (LayerState) and whether the headset menu can be shown (MenuState). Only when
// it differs from what was last written; a write that fails is logged, and the next change
// tries again. In mode passthrough the store is there for this file alone.
//
// Threading: start() runs the writer; stop() writes what is still waiting, then joins it.
// Without start (tests, FrameHookSettings::rigAnchorThread false) poll() writes. The thread
// touches only the file functions and the log sink: never OpenXR, D3D or the layer's locks.

#include "RigAnchor.h"

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace srxr
{
struct RigAnchorRead {
    enum class Status { Ok, Missing, Failed };
    Status status = Status::Missing;
    std::string text;   // Ok only; may be cut after kMaxAnchorTextLength + 1 bytes, enough to refuse it
    std::string error;  // Failed only
};

// The file, as functions, so a test hands FrameHookSettings::rigAnchorFile its own.
struct RigAnchorFile {
    std::string pathForLog;
    std::function<RigAnchorRead()> read;
    // Replaces the whole file in one step: a reader sees the old text or the new.
    std::function<bool(const std::string& text, std::string& error)> write;
};

// rig-anchor.json in the folder rig.json is read from (resolveConfigFolderFromSystem).
// Without that folder there is no file to read (Missing) and write fails and says why.
RigAnchorFile systemRigAnchorFile();

// What the launcher is told about the rig's centre in this session.
struct LayerState {
    enum class Centre {
        Restored,  // the saved centre is in use
        Set,       // the recenter key set it in this session
        Needed,    // the saved centre or STAGE can't be used now: no masks; reason says why
        Off,       // no frame can be masked, so a recenter wouldn't help; reason says why
        Default,   // none was ever saved, but STAGE is there: the masks are where box_anchor says
    };
    bool running = false;  // false: the session has ended
    Centre centre = Centre::Default;
    // Plain text for the driver; Needed and Off only. It must live until the state is written:
    // a literal, or a buffer that isn't changed before the poll() at the session's end.
    const char* reason = "";
};
const char* toString(LayerState::Centre centre);

// Whether the layer can show the launcher's menu in this session.
struct MenuState {
    bool on = true;
    char reason[256] = {};  // a full sentence for the driver; off only
};

// {"version": 1, "session": "running", "centre": "needed", "reason": "...", "menu": "on",
//  "menu_reason": "", "process_id": 1234}, in one line.
std::string layerStateText(const LayerState& state, uint32_t processId, const MenuState& menu = {});

struct LayerStateFile {
    std::string pathForLog;
    std::function<bool(const std::string& text, std::string& error)> write;  // as RigAnchorFile::write
};

// %LOCALAPPDATA%\SimRacingXR\layer-state.json. Without LOCALAPPDATA write fails and says why.
LayerStateFile systemLayerStateFile();

class RigAnchorStore
{
public:
    using LogSink = std::function<void(const std::string&)>;

    // Both of file's functions are needed; without state's the launcher is told nothing.
    RigAnchorStore(RigAnchorFile file, LayerStateFile state, LogSink sink);
    ~RigAnchorStore();  // stop()
    RigAnchorStore(const RigAnchorStore&) = delete;
    RigAnchorStore& operator=(const RigAnchorStore&) = delete;

    // Session start, never the frame path: writes what is still waiting, then reads the
    // file. The log says what came of it.
    struct Loaded {
        std::optional<detection::Pose> anchor;
        bool unusable = false;  // there is a file, but no anchor could be read from it
    };
    Loaded load();

    // Frame path. False: busy, try again next frame.
    bool trySave(const detection::Pose& anchor) noexcept;
    // The same off the frame path: waits for the lock.
    void save(const detection::Pose& anchor) noexcept;

    // What the launcher should read. The first two as trySave and save.
    bool tryReport(const LayerState& state) noexcept;
    void report(const LayerState& state) noexcept;
    // The headset menu's part of the same file. Written with the session's first report, or
    // at once while a session is reported as running.
    bool tryReportMenu(const MenuState& menu) noexcept;
    void reportMenu(const MenuState& menu) noexcept;

    void poll();  // writes what is waiting now, on this thread

    bool start(std::string& error);
    void stop() noexcept;  // safe when not started and twice

    const std::string& pathForLog() const { return m_file.pathForLog; }

private:
    const RigAnchorFile m_file;
    const LayerStateFile m_stateFile;
    const LogSink m_sink;

    std::mutex m_fileMutex;  // one file operation at a time; never taken on the frame path

    void writeAnchor(const detection::Pose& anchor);  // both under m_fileMutex
    void writeState(const LayerState& state, const MenuState& menu);
    void takeMenu(const MenuState& menu);  // under m_mutex
    std::string m_stateWritten;  // under m_fileMutex; empty: nothing yet, or the last write failed

    std::mutex m_mutex;  // the next five
    std::optional<detection::Pose> m_waiting;
    std::optional<LayerState> m_waitingState;
    LayerState m_lastState;  // the latest report
    MenuState m_menu;
    bool m_stopping = false;
    std::condition_variable m_wake;
    std::thread m_thread;
};
}  // namespace srxr
