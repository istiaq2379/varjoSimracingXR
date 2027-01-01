#pragma once

// callNext: the game's own call, handed to the next layer or the runtime. A crash in there isn't
// the layer's, so the crash guard leaves it alone (CrashReporter.h, SR-16).

#include "CrashReporter.h"
#include "Profiler.h"

#include <openxr/openxr.h>

namespace srxr
{
template <typename Pfn, typename... Args>
XrResult callNext(Pfn next, Args... args)
{
    SRXR_ZONE("next layer or runtime");
    const diagnostics::Downstream downstream;
    return next(args...);
}
}  // namespace srxr
