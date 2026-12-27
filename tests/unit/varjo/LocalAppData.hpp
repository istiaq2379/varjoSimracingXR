#pragma once

// LOCALAPPDATA pointed at a test's own folder, so the layer's real file functions
// (systemRigAnchorFile and the others) never touch %LOCALAPPDATA%\SimRacingXR of the person
// who runs the tests. For this process only; put back when the object goes. Windows only.

#if defined(_WIN32)
#include <cstdlib>
#include <string>

namespace srxr_test
{
class LocalAppData
{
public:
    // nullptr: unset.
    explicit LocalAppData(const wchar_t* value)
    {
        wchar_t* old = nullptr;
        size_t length = 0;
        if (_wdupenv_s(&old, &length, L"LOCALAPPDATA") == 0 && old != nullptr) {
            m_old = old;
            std::free(old);
        }
        _wputenv_s(L"LOCALAPPDATA", value != nullptr ? value : L"");  // an empty value removes it
    }
    ~LocalAppData() { _wputenv_s(L"LOCALAPPDATA", m_old.c_str()); }
    LocalAppData(const LocalAppData&) = delete;
    LocalAppData& operator=(const LocalAppData&) = delete;

private:
    std::wstring m_old;
};
}  // namespace srxr_test
#endif
