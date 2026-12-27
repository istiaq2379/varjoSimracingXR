#pragma once

// ReleaseWatch: which thread the game last released each swapchain's image on (M5; SR-11,
// SR-19, UT-15, IT-18). The headset menu is copied on the game's immediate context inside
// xrEndFrame, and D3D11 allows one thread at a time there. The thread that releases the eye
// images is taken as the one that draws them, so when xrEndFrame runs on another one, the
// layer leaves the menu out.
//
// One mutex, held only to copy a few numbers; the reader only tries it. Never allocates.

#include <openxr/openxr.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>

namespace srxr
{
class ReleaseWatch
{
public:
    static constexpr uint32_t kSwapchains = 32;  // kept; the oldest makes room

    // On the thread that releases.
    void note(XrSwapchain swapchain)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (Entry& entry : m_entries) {
            if (entry.swapchain == swapchain && swapchain != XR_NULL_HANDLE) {
                entry.thread = std::this_thread::get_id();
                return;
            }
        }
        m_entries[m_next++ % kSwapchains] = Entry{swapchain, std::this_thread::get_id()};
    }

    // False: busy, ask again. True with thread empty: no release of it was seen.
    bool tryFind(XrSwapchain swapchain, std::optional<std::thread::id>& thread)
    {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return false;
        }
        thread.reset();
        for (const Entry& entry : m_entries) {
            if (entry.swapchain == swapchain && swapchain != XR_NULL_HANDLE) {
                thread = entry.thread;
            }
        }
        return true;
    }

private:
    struct Entry {
        XrSwapchain swapchain = XR_NULL_HANDLE;
        std::thread::id thread;
    };

    std::mutex m_mutex;
    Entry m_entries[kSwapchains];
    uint32_t m_next = 0;
};
}  // namespace srxr
