// RigMaskStore: one owner of rig.json for the window and the headset menu (SR-14, SR-19).
#include "RigMaskStore.h"

#include "ConfigStore.h"  // pathToUtf8

#include <utility>

namespace srxr::frontend::rigmask {

RigMaskStore::RigMaskStore(std::filesystem::path file, const RigLimits& limits, std::int64_t intervalMs, ReplaceFileFn replace,
                           config::FileReader reader)
    : file_(std::move(file)), replace_(std::move(replace)), reader_(std::move(reader)), editor_(limits), throttle_(intervalMs)
{
}

void RigMaskStore::reload()
{
    RigFileRead read = readRigFile(file_, checker_, reader_);
    ++readCount_;
    state_ = read.state;
    readError_ = std::move(read.error);
    hasComments_ = read.hasComments;
    disk_ = DiskState{read.state != FileState::Missing, std::move(read.text)};
    if (editable()) {
        editor_.load(std::move(read.config));
    }
    goneOnce_ = false;
    editPending_ = false;
    movePending_ = false;
    conflict_ = false;
    writeError_.clear();
    throttle_.discard();
}

bool RigMaskStore::refresh()
{
    if (throttle_.pending() || conflict_) {
        return false;
    }
    const config::FileRead now = reader_(file_);
    if (now.status == config::FileRead::Status::Failed) {
        return false;  // most likely open in another program for a moment; a write reports it
    }
    const bool exists = now.status == config::FileRead::Status::Ok;
    if (!exists && disk_.exists && !goneOnce_) {
        goneOnce_ = true;
        return false;
    }
    goneOnce_ = false;
    if (exists == disk_.exists && (!exists || now.text == disk_.text)) {
        return false;
    }
    reload();
    return true;
}

void RigMaskStore::edited()
{
    editPending_ = true;
    throttle_.changed();
}

bool RigMaskStore::readyToMove(std::string& error)
{
    if (conflict_) {
        error = "rig.json was changed outside the launcher; choose Reload or Overwrite in its window";
        return false;
    }
    refresh();
    if (!editable()) {
        error = state_ == FileState::Refused ? "rig.json has an error; see the launcher's window" : "rig.json can't be read";
        return false;
    }
    return true;
}

bool RigMaskStore::moveAll(int axis, double metres, std::string& error)
{
    if (!readyToMove(error) || !editor_.moveAll(axis, metres, error)) {
        return false;
    }
    movePending_ = true;
    throttle_.changed();
    return true;
}

MoveResult RigMaskStore::moveOne(const std::string& key, int axis, double metres, std::string& error)
{
    if (!readyToMove(error)) {
        return MoveResult::Failed;
    }
    return moved(editor_.moveOne(key, axis, metres, error));
}

MoveResult RigMaskStore::turnOne(const std::string& key, int angle, double degrees, std::string& error)
{
    return readyToMove(error) ? moved(editor_.turnOne(key, angle, degrees, error)) : MoveResult::Failed;
}

MoveResult RigMaskStore::moved(MoveResult result)
{
    if (result == MoveResult::Moved) {
        movePending_ = true;
        throttle_.changed();
    }
    return result;
}

RigWriteResult RigMaskStore::write(const DiskState* expected)
{
    RigWriteResult result = writeRigFile(file_, editor_.config(), checker_, replace_, expected, reader_);
    if (result.ok) {
        disk_ = DiskState{true, std::move(result.text)};
        state_ = FileState::Loaded;
        hasComments_ = false;
        goneOnce_ = false;
        editPending_ = false;
        movePending_ = false;
        conflict_ = false;
        writeError_.clear();
    }
    return result;
}

RigMaskStore::Outcome RigMaskStore::writeIfDue(std::int64_t nowMs, bool dragging)
{
    // A move counts as an edit going on: more may follow while the key repeats.
    if (conflict_ || !throttle_.shouldWrite(nowMs, dragging || movePending_)) {
        return Outcome::Nothing;
    }
    const RigWriteResult result = write(&disk_);
    if (result.ok) {
        throttle_.written(nowMs);
        return Outcome::Written;
    }
    if (result.conflict && !editPending_) {
        reload();
        return Outcome::ReadAgain;
    }
    throttle_.failed(nowMs);
    if (result.conflict) {
        conflict_ = true;
        writeError_ = result.error + ". Reload it (your unwritten changes are dropped) or overwrite it with the panel's values.";
        return Outcome::Conflict;
    }
    writeError_ = "Can't write " + config::pathToUtf8(file_) + ": " + result.error +
                  (result.refused ? "" : " (tried again after a moment)");
    return Outcome::Failed;
}

void RigMaskStore::flush()
{
    if (throttle_.pending() && !conflict_ && write(&disk_).ok) {
        throttle_.discard();
    }
}

bool RigMaskStore::overwrite()
{
    const RigWriteResult result = write(nullptr);
    if (!result.ok) {
        writeError_ = "Can't write " + config::pathToUtf8(file_) + ": " + result.error;
        return false;
    }
    throttle_.discard();
    return true;
}

}  // namespace srxr::frontend::rigmask
