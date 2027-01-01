// Profiler: where the layer's processor time goes, call by call, for the Tracy program
// (SR-15, IF-09; IT-09, IT-16). Only in a build with SRXR_PROFILING; in every other build,
// the shipped one among them, the macros are empty and there is no Tracy.
//
// In a profiling build nothing starts until diagnostics.json has mode "development" and
// tracy true. Then Tracy listens on this PC only (localhost) and records while its program
// is connected.
#pragma once

#if defined(SRXR_TRACY)

#include <tracy/Tracy.hpp>

#include <atomic>

namespace srxr::diagnostics
{
namespace detail
{
inline std::atomic<bool> g_profiling{false};
}
inline bool profiling() noexcept { return detail::g_profiling.load(std::memory_order_acquire); }
// Not on the frame path: the first true starts Tracy's threads. They run until the program
// ends, so the code must stay loaded (ModulePin.h). One thread at a time.
void setProfiling(bool on);
}  // namespace srxr::diagnostics

// The time from here to the end of the block. name: a string literal.
#define SRXR_ZONE(name) ZoneNamedN(srxrZone, name, ::srxr::diagnostics::profiling())
// A frame ends here.
#define SRXR_FRAME()                              \
    do {                                          \
        if (::srxr::diagnostics::profiling()) {   \
            FrameMark;                            \
        }                                         \
    } while (false)
// A value over time. name: a string literal.
#define SRXR_PLOT(name, value)                    \
    do {                                          \
        if (::srxr::diagnostics::profiling()) {   \
            TracyPlot(name, value);               \
        }                                         \
    } while (false)

#else

namespace srxr::diagnostics
{
constexpr bool profiling() noexcept { return false; }
inline void setProfiling(bool) noexcept {}
}  // namespace srxr::diagnostics

#define SRXR_ZONE(name) static_cast<void>(0)
#define SRXR_FRAME() static_cast<void>(0)
#define SRXR_PLOT(name, value) static_cast<void>(0)

#endif
