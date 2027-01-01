// CrashReporter on Windows: the filter, the guard's translator and the thread that writes
// (SR-16; UT-33, ST-10). Built with /EHa.
#include "CrashReporter.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dbghelp.h>
#include <eh.h>

#include <atomic>
#include <cstdio>
#include <cwchar>
#include <iterator>
#include <cstring>

namespace srxr::diagnostics
{
namespace
{
using WriteDump = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION,
    PMINIDUMP_CALLBACK_INFORMATION);

// How long a crashed thread waits for the files. A dump takes well under a second; the limit
// is for a process whose loader lock or heap is gone.
constexpr DWORD kWriteWaitMs = 10000;

WriteDump g_writeDump = nullptr;
wchar_t g_dumpFile[1024] = L"";
wchar_t g_recordFile[1024] = L"";
char g_dumpName[160] = "";
char g_record[32 * 1024] = "";
bool g_withData = false;
bool g_wholeProgram = false;
HMODULE g_self = nullptr;
LPTOP_LEVEL_EXCEPTION_FILTER g_before = nullptr;
HANDLE g_ask = nullptr;
HANDLE g_written = nullptr;
std::atomic<bool> g_taken{false};

// For the writer thread; set before g_ask.
EXCEPTION_POINTERS* g_pointers = nullptr;
DWORD g_thread = 0;
bool g_ours = false;

HMODULE moduleOf(const void* address) noexcept
{
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &module);
    return module;
}

void writeFiles() noexcept
{
    const EXCEPTION_RECORD& fault = *g_pointers->ExceptionRecord;
    CrashWhat what;
    what.code = fault.ExceptionCode;
    what.address = reinterpret_cast<std::uint64_t>(fault.ExceptionAddress);
    what.thread = g_thread;
    what.ours = g_ours;

    const HMODULE module = moduleOf(fault.ExceptionAddress);
    static wchar_t path[1024];
    static char name[256];
    if (module != nullptr && GetModuleFileNameW(module, path, 1024) > 0) {
        path[1023] = L'\0';
        const wchar_t* const slash = std::wcsrchr(path, L'\\');
        WideCharToMultiByte(CP_UTF8, 0, slash != nullptr ? slash + 1 : path, -1, name, sizeof(name) - 1, nullptr, nullptr);
        what.module = name;
        what.offset = what.address - reinterpret_cast<std::uint64_t>(module);
    } else {
        what.module = "unknown";
    }

    what.dump = "none, the fault isn't in SimRacingXR";
    if (g_ours && _stricmp(what.module, "ntdll.dll") == 0) {
        // Windows' own heap or loader: the crashed thread may hold their locks. Writing a dump
        // stops every other thread and then needs those locks, and the game would hang.
        what.dump = "none, the fault is in Windows' heap or loader";
    } else if (g_ours) {
        what.dump = "none, it can't be written";
        const HANDLE file = CreateFileW(g_dumpFile, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION exception{g_thread, g_pointers, FALSE};
            const int type = g_withData ? MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithDataSegs | MiniDumpWithThreadInfo : MiniDumpNormal;
            if (g_writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, static_cast<MINIDUMP_TYPE>(type), &exception, nullptr, nullptr)) {
                what.dump = g_dumpName;
            }
            CloseHandle(file);
        }
    }

    const std::size_t length = formatCrashRecord(what, g_record, sizeof(g_record));
    const HANDLE file = CreateFileW(g_recordFile, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(file, g_record, static_cast<DWORD>(length), &written, nullptr);
        CloseHandle(file);
    }
}

DWORD WINAPI writerThread(void*)
{
    WaitForSingleObject(g_ask, INFINITE);
    writeFiles();
    SetEvent(g_written);
    return 0;
}

// The first fault of the process only.
void report(EXCEPTION_POINTERS* pointers, bool ours) noexcept
{
    if (g_ask == nullptr || g_taken.exchange(true)) {
        return;
    }
    g_pointers = pointers;
    g_thread = GetCurrentThreadId();
    g_ours = ours;
    SetEvent(g_ask);
    WaitForSingleObject(g_written, kWriteWaitMs);
}

LONG WINAPI unhandled(EXCEPTION_POINTERS* pointers)
{
    if (pointers != nullptr && pointers->ExceptionRecord != nullptr) {
        report(pointers, g_wholeProgram || moduleOf(pointers->ExceptionRecord->ExceptionAddress) == g_self);
    }
    return g_before != nullptr ? g_before(pointers) : EXCEPTION_CONTINUE_SEARCH;
}

// Called by this module's own C++ runtime, before any catch of this module is looked at, for
// an exception that isn't a C++ one. Returning leaves it as it is.
void translate(unsigned int code, EXCEPTION_POINTERS* pointers)
{
    if (detail::inDownstream()) {
        return;
    }
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_INT_OVERFLOW:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case EXCEPTION_DATATYPE_MISALIGNMENT:
    case EXCEPTION_FLT_DENORMAL_OPERAND:
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_INEXACT_RESULT:
    case EXCEPTION_FLT_INVALID_OPERATION:
    case EXCEPTION_FLT_OVERFLOW:
    case EXCEPTION_FLT_STACK_CHECK:
    case EXCEPTION_FLT_UNDERFLOW:
        break;
    case EXCEPTION_STACK_OVERFLOW:
        detail::markFaulted();  // no room to report it, and a catch of ours may still take it
        return;
    default:
        return;
    }
    report(pointers, true);
    detail::markFaulted();
    throw LayerFault{};
}
}  // namespace

bool crashReported() noexcept { return g_taken.load(std::memory_order_acquire); }

void armCrashGuard() noexcept
{
    thread_local bool armed = false;
    if (!armed) {
        _set_se_translator(&translate);  // this module's own runtime and this thread only
        armed = true;
    }
}

namespace detail
{
bool startHandler(const CrashSetup& setup, const std::filesystem::path& stem, std::string& error)
{
    const std::wstring base = stem.wstring();
    if (base.size() + 5 > std::size(g_dumpFile)) {
        error = "its folder's name is too long";
        return false;
    }
    std::swprintf(g_dumpFile, std::size(g_dumpFile), L"%ls.dmp", base.c_str());
    std::swprintf(g_recordFile, std::size(g_recordFile), L"%ls.txt", base.c_str());
    std::snprintf(g_dumpName, sizeof(g_dumpName), "%s.dmp", stem.filename().string().c_str());
    g_withData = setup.withData;
    g_wholeProgram = setup.wholeProgram;
    g_self = moduleOf(&writerThread);

    // Windows' own copy, never one beside the game.
    const HMODULE help = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    g_writeDump = help != nullptr ? reinterpret_cast<WriteDump>(GetProcAddress(help, "MiniDumpWriteDump")) : nullptr;
    if (g_writeDump == nullptr) {
        error = "dbghelp.dll can't be used";
        return false;
    }
    g_written = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE ask = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_ask = ask;
    const HANDLE thread = ask != nullptr && g_written != nullptr ? CreateThread(nullptr, 256 * 1024, &writerThread, nullptr, 0, nullptr) : nullptr;
    if (thread == nullptr) {
        g_ask = nullptr;
        error = "Windows gives no thread for it";
        return false;
    }
    CloseHandle(thread);
    g_before = SetUnhandledExceptionFilter(&unhandled);
    return true;
}
}  // namespace detail
}  // namespace srxr::diagnostics
