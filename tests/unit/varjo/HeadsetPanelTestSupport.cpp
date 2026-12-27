// The allocation count of HeadsetPanelTestSupport.hpp. Apart from the fakes, because a test
// program can replace operator new only once.
#include "HeadsetPanelTestSupport.hpp"

#include <cstdlib>
#include <new>

namespace
{
thread_local bool t_counting = false;
thread_local uint64_t t_allocations = 0;

void* allocate(std::size_t size) noexcept
{
    if (t_counting) ++t_allocations;
    return std::malloc(size != 0 ? size : 1);
}
}  // namespace

// Global replacements so allocations can be counted. They behave like the defaults.
void* operator new(std::size_t size)
{
    if (void* p = allocate(size)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
    if (void* p = allocate(size)) return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return allocate(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return allocate(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

namespace panel_test
{
void startCountingAllocations()
{
    t_allocations = 0;
    t_counting = true;
}

uint64_t stopCountingAllocations()
{
    t_counting = false;
    return t_allocations;
}
}  // namespace panel_test
