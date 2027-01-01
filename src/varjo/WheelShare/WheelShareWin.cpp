#include "WheelShareWin.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "PanelSecurityWin.h"

#include <cwchar>
#include <new>
#endif

namespace srxr::wheel
{
#if !defined(_WIN32)

std::unique_ptr<WheelShareOs> makeWindowsWheelShareOs(PanelError& error, const wchar_t*) noexcept
{
    error.set("sharing the steering angle needs Windows");
    return nullptr;
}

#else

namespace
{
class WindowsWheelShareOs final : public WheelShareOs
{
public:
    WindowsWheelShareOs(const panel::PanelName& sid, const panel::PanelName& name) noexcept : m_sid(sid), m_name(name) {}
    ~WindowsWheelShareOs() override { closeBlock(); }

    WheelShareBlock* createBlock(PanelError& error) noexcept override
    {
        closeBlock();
        panel::PanelSecurity security(m_sid);
        if (security.attributes() == nullptr) {
            error.set("no security descriptor for the steering angle's shared memory (error %lu)", GetLastError());
            return nullptr;
        }
        m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, security.attributes(), PAGE_READWRITE, 0, static_cast<DWORD>(kWheelMappingBytes), m_name.text);
        WheelShareBlock* block = m_mapping != nullptr ? static_cast<WheelShareBlock*>(map(FILE_MAP_READ | FILE_MAP_WRITE)) : nullptr;
        if (block == nullptr) {
            error.set("creating the steering angle's shared memory failed (error %lu)", GetLastError());
            closeBlock();
        }
        return block;
    }

    const WheelShareBlock* openBlock() noexcept override
    {
        closeBlock();
        m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, m_name.text);
        const WheelShareBlock* block = m_mapping != nullptr ? static_cast<const WheelShareBlock*>(map(FILE_MAP_READ)) : nullptr;
        if (block == nullptr) {
            closeBlock();
        }
        return block;
    }

    void closeBlock() noexcept override
    {
        if (m_view != nullptr) {
            UnmapViewOfFile(m_view);
            m_view = nullptr;
        }
        if (m_mapping != nullptr) {
            CloseHandle(m_mapping);
            m_mapping = nullptr;
        }
    }

private:
    // Fails for a section smaller than this, so no read can go past its end.
    void* map(DWORD access) noexcept { return m_view = MapViewOfFile(m_mapping, access, 0, 0, kWheelMappingBytes); }

    const panel::PanelName m_sid;
    const panel::PanelName m_name;
    HANDLE m_mapping = nullptr;
    void* m_view = nullptr;
};
}  // namespace

std::unique_ptr<WheelShareOs> makeWindowsWheelShareOs(PanelError& error, const wchar_t* nameSuffix) noexcept
{
    panel::PanelName sid;
    if (!panel::panelUserSid(sid, error)) {
        return nullptr;
    }
    panel::PanelName name;
    if (std::swprintf(name.text, panel::kPanelNameChars, L"Local\\SimRacingXR.Wheel.%ls%ls", sid.text, nameSuffix != nullptr ? nameSuffix : L"") <= 0) {
        error.set("the name of the steering angle's shared memory is too long");
        return nullptr;
    }
    std::unique_ptr<WheelShareOs> os(new (std::nothrow) WindowsWheelShareOs(sid, name));
    if (!os) {
        error.set("out of memory");
    }
    return os;
}

#endif
}  // namespace srxr::wheel
