// Counters: the table and the ring of time stamps (SR-15; UT-32).
#include "Counters.h"

#include <algorithm>
#include <cstdio>

namespace srxr::diagnostics
{
namespace
{
// A slot is being written while its number is 0. Every field is atomic, so a reader that
// overlaps a writer gets a wrong number and drops the slot.
struct Slot {
    std::atomic<std::uint64_t> number{0};  // its place in the run, from 1
    std::atomic<std::int64_t> ns{0};
    std::atomic<std::uint32_t> what{0};
    std::atomic<std::uint32_t> frame{0};
};
std::array<Slot, kStampsKept> g_ring;
std::atomic<std::uint64_t> g_written{0};
std::uint64_t g_taken = 0;  // takeStamps' own
}  // namespace

namespace detail
{
std::array<std::atomic<std::uint64_t>, kCounts> g_counts{};
std::atomic<bool> g_development{false};

void stampNow(Moment what, std::int64_t ns) noexcept
{
    const std::uint64_t at = g_written.fetch_add(1, std::memory_order_relaxed);
    Slot& slot = g_ring[at % kStampsKept];
    slot.number.store(0, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot.ns.store(ns, std::memory_order_relaxed);
    slot.what.store(static_cast<std::uint32_t>(what), std::memory_order_relaxed);
    slot.frame.store(static_cast<std::uint32_t>(g_counts[static_cast<std::size_t>(Count::EndFrame)].load(std::memory_order_relaxed)), std::memory_order_relaxed);
    slot.number.store(at + 1, std::memory_order_release);
}
}  // namespace detail

const char* countName(Count what) noexcept
{
    static constexpr const char* kNames[kCounts] = {"frames_seen", "passthrough_fallbacks", "errors", "xrGetInstanceProcAddr", "xrDestroyInstance",
        "xrCreateSession", "xrDestroySession", "xrCreateReferenceSpace", "xrCreateSwapchain", "xrDestroySwapchain", "xrPollEvent", "xrWaitFrame",
        "xrLocateViews", "xrAcquireSwapchainImage", "xrWaitSwapchainImage", "xrReleaseSwapchainImage", "masks_drawn"};
    const std::size_t at = static_cast<std::size_t>(what);
    return at < kCounts ? kNames[at] : "?";
}

const char* momentName(Moment what) noexcept
{
    switch (what) {
    case Moment::WaitFrameReturned: return "wait_frame_returned";
    case Moment::EndFrameEntered: return "end_frame_entered";
    case Moment::EndFrameSubmitted: return "end_frame_submitted";
    case Moment::MaskDrawn: return "mask_drawn";
    case Moment::MaskFallback: return "mask_fallback";
    case Moment::Error: return "error";
    case Moment::SpaceChanged: return "space_changed";
    }
    return "?";
}

void setDevelopmentMode(bool on) noexcept { detail::g_development.store(on, std::memory_order_relaxed); }

CountTable countsNow() noexcept
{
    CountTable now{};
    for (std::size_t i = 0; i < kCounts; ++i) {
        now[i] = detail::g_counts[i].load(std::memory_order_relaxed);
    }
    return now;
}

std::size_t formatCounts(const CountTable& counts, char* out, std::size_t size) noexcept
{
    if (size == 0) {
        return 0;
    }
    out[0] = '\0';
    std::size_t used = 0;
    for (std::size_t i = 0; i < kCounts && used + 1 < size; ++i) {
        const Count what = static_cast<Count>(i);
        if (counts[i] == 0 && what > Count::Errors) {
            continue;
        }
        const int length = std::snprintf(out + used, size - used, "%s%s=%llu", used > 0 ? " " : "", countName(what), static_cast<unsigned long long>(counts[i]));
        used = length < 0 ? used : (std::min)(used + static_cast<std::size_t>(length), size - 1);
    }
    return used;
}

std::size_t takeStamps(Stamped* out, std::size_t size, std::uint64_t& lost) noexcept
{
    std::size_t count = 0;
    while (count < size) {
        const std::uint64_t written = g_written.load(std::memory_order_acquire);
        if (written - g_taken > kStampsKept) {
            lost += written - kStampsKept - g_taken;
            g_taken = written - kStampsKept;
        }
        if (g_taken == written) {
            break;
        }
        const Slot& slot = g_ring[g_taken % kStampsKept];
        const std::uint64_t number = slot.number.load(std::memory_order_acquire);
        if (number < g_taken + 1) {
            break;  // still being written: next time
        }
        Stamped taken;
        taken.ns = slot.ns.load(std::memory_order_relaxed);
        taken.what = static_cast<Moment>(slot.what.load(std::memory_order_relaxed));
        taken.frame = slot.frame.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        const bool whole = number == g_taken + 1 && slot.number.load(std::memory_order_relaxed) == number;
        ++g_taken;
        if (whole) {
            out[count++] = taken;
        } else {
            ++lost;
        }
    }
    return count;
}
}  // namespace srxr::diagnostics
