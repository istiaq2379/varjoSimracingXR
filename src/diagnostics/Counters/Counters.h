#pragma once

// Counters: what shows that each part of the layer runs (SR-15, IF-09; UT-32). Owner:
// diagnostics-dev. Portable C++17.
//
// One table of counters for the whole process, in fixed memory. The core ones (frames seen,
// pass-through fallbacks, errors) always count; the rest, and the time stamps, only in
// development mode (diagnostics.json), behind one check. Everything here may be called from any
// thread, also on the frame path: no allocation, no lock, no waiting. A crash record reads the
// same table.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace srxr::diagnostics
{
enum class Count : std::uint32_t {
    // Core: always counted.
    EndFrame,  // frames seen
    Fallbacks,
    Errors,
    // Development mode: calls for each other hooked OpenXR function, and the masks drawn.
    GetInstanceProcAddr,
    DestroyInstance,
    CreateSession,
    DestroySession,
    CreateReferenceSpace,
    CreateSwapchain,
    DestroySwapchain,
    PollEvent,
    WaitFrame,
    LocateViews,
    AcquireSwapchainImage,
    WaitSwapchainImage,
    ReleaseSwapchainImage,
    MasksDrawn,
};
inline constexpr std::size_t kCounts = static_cast<std::size_t>(Count::MasksDrawn) + 1;
const char* countName(Count what) noexcept;  // "frames_seen", "xrWaitFrame", "masks_drawn"

// Moments with a time of their own.
enum class Moment : std::uint32_t {
    WaitFrameReturned,
    EndFrameEntered,
    EndFrameSubmitted,  // back from the runtime
    MaskDrawn,
    MaskFallback,
    Error,
    SpaceChanged,
};
const char* momentName(Moment what) noexcept;

namespace detail
{
extern std::array<std::atomic<std::uint64_t>, kCounts> g_counts;
extern std::atomic<bool> g_development;
void stampNow(Moment what, std::int64_t ns) noexcept;
}  // namespace detail

inline bool developmentMode() noexcept { return detail::g_development.load(std::memory_order_relaxed); }
void setDevelopmentMode(bool on) noexcept;

inline void count(Count what) noexcept
{
    if (what <= Count::Errors || developmentMode()) {
        detail::g_counts[static_cast<std::size_t>(what)].fetch_add(1, std::memory_order_relaxed);
    }
}
// ns: the layer's own clock, monotonic, in nanoseconds.
inline void stamp(Moment what, std::int64_t ns) noexcept
{
    if (developmentMode()) {
        detail::stampNow(what, ns);
    }
}

using CountTable = std::array<std::uint64_t, kCounts>;
CountTable countsNow() noexcept;  // since the process started
// "frames_seen=90 passthrough_fallbacks=0 errors=0 ...": the core ones, and the others that
// aren't 0. Returns its length. Allocates nothing.
std::size_t formatCounts(const CountTable& counts, char* out, std::size_t size) noexcept;

struct Stamped {
    std::int64_t ns = 0;
    Moment what = Moment::EndFrameEntered;
    std::uint32_t frame = 0;  // frames seen by then
};
inline constexpr std::size_t kStampsKept = 8192;
// The stamps since the last call, the oldest first, at most size. One thread at a time. Those
// overwritten before they were taken are added to lost.
std::size_t takeStamps(Stamped* out, std::size_t size, std::uint64_t& lost) noexcept;
}  // namespace srxr::diagnostics
