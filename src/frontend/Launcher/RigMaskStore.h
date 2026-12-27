// RigMaskStore: rig.json as the launcher holds it, shared by the Masks panel in the window
// and the headset menu (M4, M5; SR-14, SR-19, IF-06, IF-08). Owner: frontend-dev.
//
// Portable C++17 with no ImGui or platform headers. One editor, one write throttle and one
// record of what the file held last, so the two can't overwrite each other:
//
//  - an edit made in the window and a move made in the menu go into the same config and
//    are written together, at most once per interval while they keep coming, and the last
//    state always (a due write is made by writeIfDue, whichever part asked for it);
//  - when the file was changed outside the launcher and an edit from the window isn't
//    written yet, nothing is written or dropped until the person chooses Reload or
//    Overwrite in the window. When only menu moves are unwritten, the file wins: it is
//    read again, since nobody in a headset can press those buttons.
#pragma once

#include "RigMaskEditor.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::rigmask {

class RigMaskStore {
public:
    // Reads nothing yet: call reload. intervalMs: rigMaskPanel.writeIntervalMs.
    RigMaskStore(std::filesystem::path file, const RigLimits& limits, std::int64_t intervalMs, ReplaceFileFn replace,
                 config::FileReader reader = config::readFileFromDisk);

    // Can't check rig.json: nothing works then.
    bool ok() const { return checker_.ok(); }
    const std::string& checkerError() const { return checker_.error(); }

    // ---- Reading ----

    // Reads the file into the editor, dropping what isn't written yet and any conflict.
    void reload();
    // Picks up a change made outside the launcher. Does nothing while something isn't
    // written yet. A file that has just gone counts as gone at the second look: an editor
    // may be replacing it. True when the file was read again.
    bool refresh();

    // Goes up at each read into the editor, which drops moves that weren't written.
    std::uint32_t readCount() const { return readCount_; }

    // What the last read found. The editor holds the file's config, or the default when
    // there is no file, only while editable().
    FileState state() const { return state_; }
    const std::string& readError() const { return readError_; }
    bool hasComments() const { return hasComments_; }
    bool editable() const { return state_ == FileState::Loaded || state_ == FileState::Missing; }

    const std::filesystem::path& file() const { return file_; }
    RigMaskEditor& editor() { return editor_; }
    const RigMaskEditor& editor() const { return editor_; }

    // position_m of layoutMask, with what isn't written yet; nullopt when not editable or
    // the rig has no masks.
    std::optional<std::array<double, 3>> position() const;

    // ---- Changing ----

    // The window changed the config through editor().
    void edited();
    // The menu: moves every mask of the active rig (moveActiveRigMasks). Reads a file that
    // was changed outside first. False, with error set, when nothing moved.
    bool moveAll(int axis, double metres, std::string& error);
    // The same for one mask, named by MaskListEntry::key (moveRigMask).
    MoveResult moveOne(const std::string& key, int axis, double metres, std::string& error);

    // ---- Writing ----

    enum class Outcome {
        Nothing,    // nothing to write, not due yet, or waiting for Reload or Overwrite
        Written,
        Failed,     // writeError says why; tried again after the interval
        Conflict,   // changed outside with an unwritten edit: waits for Reload or Overwrite
        ReadAgain,  // changed outside with only moves unwritten: they were dropped
    };
    // Writes when a write is due. dragging: a slider in the window is held. Call it often,
    // also while the window is minimised.
    Outcome writeIfDue(std::int64_t nowMs, bool dragging);
    // Writes at once what is pending, e.g. when the launcher ends. Not during a conflict.
    void flush();
    // The window's Overwrite button: writes whatever the file holds now.
    bool overwrite();

    bool pending() const { return throttle_.pending(); }
    bool conflict() const { return conflict_; }
    const std::string& writeError() const { return writeError_; }  // of the last write; empty when it worked

private:
    bool readyToMove(std::string& error);
    RigWriteResult write(const DiskState* expected);

    std::filesystem::path file_;
    ReplaceFileFn replace_;
    config::FileReader reader_;
    RigFileChecker checker_;
    RigMaskEditor editor_;
    testmask::WriteThrottle throttle_;

    FileState state_ = FileState::Unreadable;
    std::string readError_;
    std::uint32_t readCount_ = 0;
    bool hasComments_ = false;
    DiskState disk_;             // the file as last read or written
    bool goneOnce_ = false;      // refresh didn't find the file the last time
    bool editPending_ = false;   // an edit from the window isn't written yet
    bool movePending_ = false;   // a move from the menu isn't written yet
    bool conflict_ = false;
    std::string writeError_;
};

}  // namespace srxr::frontend::rigmask
