// MemoryProbe on Windows (SR-08, IF-09; M11).
#include "MemoryProbe.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h.
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#include <mutex>

namespace srxr::diagnostics
{
namespace
{
double toMb(unsigned long long bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); }

// dxgi.dll is there already in a game that draws; the layer doesn't import it.
Microsoft::WRL::ComPtr<IDXGIAdapter3> adapterOf(LUID luid) noexcept
{
    Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter;
    const HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    const auto create =
        dxgi != nullptr ? reinterpret_cast<CreateFactory>(reinterpret_cast<void*>(GetProcAddress(dxgi, "CreateDXGIFactory1"))) : nullptr;
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    if (create != nullptr && SUCCEEDED(create(IID_PPV_ARGS(factory.GetAddressOf())))) {
        factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(adapter.GetAddressOf()));
    }
    return adapter;
}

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

    void useDevice(void* d3dDevice) noexcept override
    {
        Microsoft::WRL::ComPtr<IDXGIAdapter3> found;
        if (d3dDevice != nullptr) {
            auto* const unknown = static_cast<IUnknown*>(d3dDevice);  // a COM pointer of either kind starts with IUnknown
            Microsoft::WRL::ComPtr<IDXGIDevice> device;
            Microsoft::WRL::ComPtr<ID3D12Device> device12;
            Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
            if (SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(device.GetAddressOf())))) {
                if (SUCCEEDED(device->GetAdapter(adapter.GetAddressOf()))) {
                    adapter.As(&found);  // empty before Windows 10: no GPU number
                }
            } else if (SUCCEEDED(unknown->QueryInterface(IID_PPV_ARGS(device12.GetAddressOf())))) {
                found = adapterOf(device12->GetAdapterLuid());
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
