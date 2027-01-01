#include "Profiler.h"

namespace srxr::diagnostics
{
void setProfiling(bool on)
{
    if (on && !tracy::IsProfilerStarted()) {
        tracy::StartupProfiler();
    }
    detail::g_profiling.store(on, std::memory_order_release);
}
}  // namespace srxr::diagnostics
