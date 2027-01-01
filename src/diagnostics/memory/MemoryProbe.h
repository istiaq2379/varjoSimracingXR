#pragma once

// MemoryProbe: what the process uses (memory-management-dev; SR-08, IF-09; M11). The layer
// asks once a second on the Recorder's own thread, never on the frame path.

#include <memory>
#include <optional>

namespace srxr::diagnostics
{
// In MB of 1024 * 1024 bytes; empty where the system doesn't say.
struct MemorySample {
    std::optional<double> cpuPrivateMb;
    std::optional<double> cpuWorkingSetMb;
    std::optional<double> gpuDedicatedMb;  // the whole process's, on the game's graphics card
};

class MemoryProbe
{
public:
    virtual ~MemoryProbe() = default;
    virtual MemorySample sample() noexcept = 0;
    // The game's ID3D11Device or ID3D12Device, whose card is asked from now on; nullptr: none. Another thread than sample's.
    virtual void useDevice(void* d3dDevice) noexcept = 0;
};

// GetProcessMemoryInfo and IDXGIAdapter3::QueryVideoMemoryInfo. nullptr on other systems.
std::unique_ptr<MemoryProbe> makeSystemMemoryProbe();
}  // namespace srxr::diagnostics
