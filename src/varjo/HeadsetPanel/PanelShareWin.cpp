#include "PanelShareWin.h"

#include <cwchar>
#include <new>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <sddl.h>

#include "PanelSecurityWin.h"
#endif

namespace srxr::panel
{
bool panelBlockName(const PanelName& sid, PanelName& name) noexcept
{
    return std::swprintf(name.text, kPanelNameChars, L"Local\\SimRacingXR.HeadsetPanel.%ls", sid.text) > 0;
}

bool panelTextureName(const PanelName& sid, uint32_t launcherPid, uint32_t textureId, PanelName& name) noexcept
{
    return std::swprintf(name.text, kPanelNameChars, L"Local\\SimRacingXR.HeadsetPanel.Texture.%ls.%lu.%lu", sid.text,
               static_cast<unsigned long>(launcherPid), static_cast<unsigned long>(textureId)) > 0;
}

#if !defined(_WIN32)

bool panelUserSid(PanelName&, PanelError& error) noexcept
{
    error.set("the headset menu needs Windows");
    return false;
}

std::unique_ptr<PanelShareOs> makeWindowsPanelShareOs(PanelError& error, const wchar_t*) noexcept
{
    error.set("the headset menu needs Windows");
    return nullptr;
}

#else

bool panelUserSid(PanelName& sid, PanelError& error) noexcept
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        error.set("OpenProcessToken failed (error %lu)", GetLastError());
        return false;
    }
    alignas(TOKEN_USER) unsigned char buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD bytes = 0;
    LPWSTR text = nullptr;
    const bool ok = GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &bytes) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &text);
    if (!ok) {
        error.set("reading the user's SID failed (error %lu)", GetLastError());
    }
    CloseHandle(token);
    if (!ok) {
        return false;
    }
    const bool fits = std::swprintf(sid.text, kPanelNameChars, L"%ls", text) > 0;
    LocalFree(text);
    if (!fits) {
        error.set("the user's SID is too long");
    }
    return fits;
}

PanelSecurity::PanelSecurity(const PanelName& sid) noexcept
{
    // Protected (nothing inherited), and full access for this user only. An elevated
    // launcher runs as the same user, so a game that isn't elevated can still read.
    wchar_t sddl[kPanelNameChars + 32];
    if (std::swprintf(sddl, kPanelNameChars + 32, L"D:P(A;;GA;;;%ls)", sid.text) <= 0 ||
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &m_descriptor, nullptr)) {
        m_descriptor = nullptr;
        return;
    }
    m_attributes.nLength = sizeof(m_attributes);
    m_attributes.lpSecurityDescriptor = m_descriptor;
}

PanelSecurity::~PanelSecurity()
{
    if (m_descriptor != nullptr) {
        LocalFree(m_descriptor);
    }
}

namespace
{
class WindowsPanelShareOs final : public PanelShareOs
{
public:
    WindowsPanelShareOs(const PanelName& sid, const PanelName& name) noexcept : m_sid(sid), m_name(name) {}
    ~WindowsPanelShareOs() override
    {
        closeBlock();
        stopWatching();
    }

    PanelShareBlock* createBlock(PanelError& error) noexcept override
    {
        closeBlock();
        PanelSecurity security(m_sid);
        if (security.attributes() == nullptr) {
            error.set("no security descriptor for the headset menu's shared memory (error %lu)", GetLastError());
            return nullptr;
        }
        // Opens the section that is there when one is.
        m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, security.attributes(), PAGE_READWRITE, 0, static_cast<DWORD>(kPanelMappingBytes), m_name.text);
        if (m_mapping == nullptr) {
            error.set("creating the headset menu's shared memory failed (error %lu)", GetLastError());
            return nullptr;
        }
        return static_cast<PanelShareBlock*>(map(FILE_MAP_READ | FILE_MAP_WRITE, error));
    }

    const PanelShareBlock* openBlock(PanelError& error) noexcept override
    {
        closeBlock();
        m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, m_name.text);
        if (m_mapping == nullptr) {
            const DWORD cause = GetLastError();
            if (cause != ERROR_FILE_NOT_FOUND) {
                error.set("opening the headset menu's shared memory failed (error %lu)", cause);
            }
            return nullptr;
        }
        return static_cast<const PanelShareBlock*>(map(FILE_MAP_READ, error));
    }

    void closeBlock() noexcept override
    {
        if (m_view != nullptr) {
            UnmapViewOfFile(m_view);
            m_view = nullptr;
        }
        // The handle is kept as long as the view: the name goes with the last handle, and a
        // new launcher must find this same section while a layer still reads it.
        if (m_mapping != nullptr) {
            CloseHandle(m_mapping);
            m_mapping = nullptr;
        }
    }

    PanelProcess currentProcess() noexcept override { return {GetCurrentProcessId(), startTimeOf(GetCurrentProcess())}; }

    bool watchProcess(const PanelProcess& process, PanelError& error) noexcept override
    {
        stopWatching();
        m_process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process.pid);
        if (m_process == nullptr) {
            error.set("OpenProcess failed (error %lu)", GetLastError());
            return false;
        }
        if (startTimeOf(m_process) != process.startTime || !watchedProcessRunning()) {
            error.set("it isn't running any more");
            stopWatching();
            return false;
        }
        return true;
    }

    bool watchedProcessRunning() noexcept override { return m_process != nullptr && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT; }

    void stopWatching() noexcept override
    {
        if (m_process != nullptr) {
            CloseHandle(m_process);
            m_process = nullptr;
        }
    }

private:
    static uint64_t startTimeOf(HANDLE process) noexcept
    {
        FILETIME created = {}, exited = {}, kernel = {}, user = {};
        if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) {
            return 0;
        }
        return (static_cast<uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }

    void* map(DWORD access, PanelError& error) noexcept
    {
        // Fails for a section smaller than this, so no read can go past its end.
        m_view = MapViewOfFile(m_mapping, access, 0, 0, kPanelMappingBytes);
        if (m_view == nullptr) {
            error.set("mapping the headset menu's shared memory failed (error %lu)", GetLastError());
            closeBlock();
        }
        return m_view;
    }

    const PanelName m_sid;
    const PanelName m_name;
    HANDLE m_mapping = nullptr;
    void* m_view = nullptr;
    HANDLE m_process = nullptr;
};
}  // namespace

std::unique_ptr<PanelShareOs> makeWindowsPanelShareOs(PanelError& error, const wchar_t* nameSuffix) noexcept
{
    PanelName sid;
    if (!panelUserSid(sid, error)) {
        return nullptr;
    }
    PanelName base;
    PanelName name;
    if (!panelBlockName(sid, base) || std::swprintf(name.text, kPanelNameChars, L"%ls%ls", base.text, nameSuffix != nullptr ? nameSuffix : L"") <= 0) {
        error.set("the name of the headset menu's shared memory is too long");
        return nullptr;
    }
    std::unique_ptr<PanelShareOs> os(new (std::nothrow) WindowsPanelShareOs(sid, name));
    if (!os) {
        error.set("out of memory");
    }
    return os;
}

#endif
}  // namespace srxr::panel
