#pragma once

// A cause for the log, in a fixed buffer so the per-frame path never allocates.

#include <cstdarg>
#include <cstdio>

namespace srxr::panel
{
struct PanelError {
    char text[256] = {};  // longer causes are cut; empty: no cause

    void set(const char* format, ...) noexcept
#if defined(__GNUC__) || defined(__clang__)
        __attribute__((format(printf, 2, 3)))
#endif
        ;
};

inline void PanelError::set(const char* format, ...) noexcept
{
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
}
}  // namespace srxr::panel
