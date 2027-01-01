// MemoryProbe on Windows (SR-08, IF-09; M11).
#include "MemoryProbe.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h.
#include <d3d11.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#include <mutex>

namespace srxr::diagnostics
{
namespace
{
double toMb(unsigned long long bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); }

class WindowsMemoryProbe final : public MemoryProbe
{
public:
    MemorySample sample() noexcept override
    {
        MemorySample out;
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) {
            out.cpuPrivateMb = toMb(counters.PrivateUsage);
            out.cpuWorkingSetMb = toMb(counters.WorkingSetSize);
        }
        Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter;
        try {
            std::lock_guard<std::mutex> lock(m_mutex);
            adapter = m_adapter;
        } catch (...) {
            return out;
        }
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if (adapter && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
            out.gpuDedicatedMb = toMb(info.CurrentUsage);
        }
        return out;
    }

    void useDevice(void* d3d11Device) noexcept override
    {
        Microsoft::WRL::ComPtr<IDXGIAdapter3> found;
        if (d3d11Device != nullptr) {
            Microsoft::WRL::ComPtr<IDXGIDevice> device;
            Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
            if (SUCCEEDED(static_cast<ID3D11Device*>(d3d11Device)->QueryInterface(IID_PPV_ARGS(device.GetAddressOf()))) &&
                SUCCEEDED(device->GetAdapter(adapter.GetAddressOf()))) {
                adapter.As(&found);  // empty before Windows 10: no GPU number
            }
        }
        try {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_adapter.Swap(found);
        } catch (...) {
        }
    }

private:
    std::mutex m_mutex;
    Microsoft::WRL::ComPtr<IDXGIAdapter3> m_adapter;
};
}  // namespace

std::unique_ptr<MemoryProbe> makeSystemMemoryProbe() { return std::make_unique<WindowsMemoryProbe>(); }
}  // namespace srxr::diagnostics
#else
namespace srxr::diagnostics
{
std::unique_ptr<MemoryProbe> makeSystemMemoryProbe() { return nullptr; }
}  // namespace srxr::diagnostics
#endif
