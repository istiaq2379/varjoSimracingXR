#pragma once

// SpaceWatch: what the game's own OpenXR calls say about its reference spaces (M5; SR-04,
// SR-11, UT-15): the reference spaces it created, and the reference space changes (a
// recentre) the runtime announced. The hooks on xrCreateReferenceSpace and xrPollEvent
// write it from whatever thread the game calls them on; the frame path reads it.
//
// One mutex, held only to copy a few numbers. The readers only try it and never allocate;
// a miss means: ask again next frame.

#include <openxr/openxr.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>

#include "RigMath.h"

namespace srxr
{
inline detection::Pose toPose(const XrPosef& pose)
{
    return {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w}, {pose.position.x, pose.position.y, pose.position.z}};
}

// XrEventDataReferenceSpaceChangePending, without the chain.
struct SpaceChange {
    XrSession session = XR_NULL_HANDLE;
    XrReferenceSpaceType type = XR_REFERENCE_SPACE_TYPE_MAX_ENUM;
    XrTime changeTime = 0;
    bool poseValid = false;
    detection::Pose poseInPreviousSpace;  // the new origin, in the space as it was; only with poseValid
};

// A reference space the game created: its type, and the game's own offset in it.
struct GameSpace {
    XrReferenceSpaceType type = XR_REFERENCE_SPACE_TYPE_MAX_ENUM;
    detection::Pose poseInReferenceSpace;
};

class SpaceWatch
{
public:
    static constexpr uint32_t kChanges = 8;  // changes kept; a reader further behind than this misses the oldest
    static constexpr uint32_t kSpaces = 16;  // spaces kept; the oldest makes room (games create a handful)

    void noteCreated(XrSpace space, const GameSpace& info)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (Created& c : m_created) {
            if (c.space == space) {  // a handle value the runtime uses again
                c.info = info;
                m_createdCount.fetch_add(1, std::memory_order_release);
                return;
            }
        }
        m_created[m_nextCreated++ % kSpaces] = Created{space, info};
        m_createdCount.fetch_add(1, std::memory_order_release);
    }

    void noteChange(const SpaceChange& change)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const uint64_t n = m_changeCount.load(std::memory_order_relaxed);
        m_changes[n % kChanges] = change;
        m_changeCount.store(n + 1, std::memory_order_release);
    }

    // Changes announced so far. A new reader starts here.
    uint64_t changeCount() const noexcept { return m_changeCount.load(std::memory_order_acquire); }

    // Spaces created so far. When it went up, a handle may mean another space than before.
    uint64_t createdCount() const noexcept { return m_createdCount.load(std::memory_order_acquire); }

    // False: busy, ask again. True with info empty: the game never created this space as a
    // reference space.
    bool tryDescribe(XrSpace space, std::optional<GameSpace>& info)
    {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return false;
        }
        info.reset();
        for (const Created& c : m_created) {
            if (c.space != XR_NULL_HANDLE && c.space == space) {
                info = c.info;
            }
        }
        return true;
    }

    // The session's changes after `handled` that a frame shown at displayTime must respect,
    // in order; stops at the first one that isn't due. Moves handled past what it gave.
    uint32_t takeDue(uint64_t& handled, XrSession session, XrTime displayTime, SpaceChange (&out)[kChanges])
    {
        if (changeCount() == handled) {
            return 0;  // every ordinary frame: one atomic read
        }
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return 0;
        }
        const uint64_t count = m_changeCount.load(std::memory_order_relaxed);
        if (count - handled > kChanges) {
            handled = count - kChanges;
        }
        uint32_t taken = 0;
        for (; handled != count; ++handled) {
            const SpaceChange& change = m_changes[handled % kChanges];
            if (change.session != session) {
                continue;
            }
            if (change.changeTime > displayTime) {
                break;
            }
            out[taken++] = change;
        }
        return taken;
    }

private:
    struct Created {
        XrSpace space = XR_NULL_HANDLE;
        GameSpace info;
    };

    std::mutex m_mutex;
    SpaceChange m_changes[kChanges];
    std::atomic<uint64_t> m_changeCount{0};
    Created m_created[kSpaces];
    uint32_t m_nextCreated = 0;
    std::atomic<uint64_t> m_createdCount{0};
};
}  // namespace srxr
