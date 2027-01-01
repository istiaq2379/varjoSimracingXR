// WinUtil: the Windows calls of SimRacingXR_Launcher (Windows only). Owner: frontend-dev.
// UTF-8 inside the launcher, UTF-16 at every Windows API call.
#pragma once

#include "LauncherLogic.h"
#include "RecenterHotkey.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::win {

// Lenient: an invalid sequence becomes U+FFFD (for messages, titles and paths shown).
std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring& utf16);
std::string narrow(const wchar_t* utf16, std::size_t length);

// Strict (MB_ERR_INVALID_CHARS, WC_ERR_INVALID_CHARS): nullopt when the text isn't
// valid UTF-8 or UTF-16, for what must reach a child process unchanged.
std::optional<std::wstring> widenStrict(const std::string& utf8);
std::optional<std::string> narrowStrict(const wchar_t* utf16, std::size_t length);

// "<message> (error <code>)" for a Win32 error code.
std::string errorText(unsigned long code);

std::filesystem::path launcherExePath();
// %LOCALAPPDATA%, or the temp folder when it is unset (as the layer does). Empty if neither.
std::filesystem::path dataRoot();

// The launcher's environment, one "NAME=value" (UTF-8) per entry. An entry that isn't
// valid UTF-16 can't be passed on unchanged: it is left out, and its name (with U+FFFD
// for the bad part) is added to invalidNames when given. A caller that starts a child
// refuses the start when invalidNames isn't empty (invalidEnvironmentError).
std::vector<std::string> currentEnvironment(std::vector<std::string>* invalidNames = nullptr);
// The message for those names; empty when there are none.
std::string invalidEnvironmentError(const std::vector<std::string>& invalidNames);
// A CREATE_UNICODE_ENVIRONMENT block: each entry, a NUL, and a final NUL. Empty
// entries are skipped (an empty one would end the block early). False, with error
// naming the variable, when an entry isn't valid UTF-8: the child must never get a
// cut or changed environment.
bool environmentBlock(const std::vector<std::string>& entries, std::wstring& block, std::string& error);

// Last write time of a file in Unix seconds; nullopt when it doesn't exist.
std::optional<std::int64_t> fileWriteUnixS(const std::filesystem::path& file);

// Warnings when the layer's variables are set user-wide or machine-wide (HKCU\Environment,
// HKLM\...\Session Manager\Environment), as installer/dev/LayerRegistration.ps1 warns.
std::vector<std::string> globalEnvironmentWarnings(const LayerVariables& variables);

// Replaces `to` with `from` in one step, `to` existing or not; both on the same volume. Writes
// `from` through to the disk first, so a power cut leaves the old file or the new one.
// Works while the layer reads `to` (a rename with POSIX semantics; MoveFileExW where the
// drive doesn't have it). A sharing violation or access denied (a program that doesn't
// share deleting) is tried again, 3 tries 10 ms apart. The ReplaceFileFn (FileAccess.h) for the files the layer watches.
bool replaceFile(const std::filesystem::path& from, const std::filesystem::path& to, std::string& error);

// Waits (Sleep). For a few milliseconds at most on the UI thread.
void pauseMs(unsigned int milliseconds);

// Registers a system-wide hotkey (RegisterHotKey): Windows then posts WM_HOTKEY with this
// id to hwnd, whichever program has focus; repeats: again and again while the key is
// held (else MOD_NOREPEAT). Call both on the thread that owns hwnd. The error says when
// the combination is already taken.
bool registerHotkey(void* hwnd, int id, const recenter::Hotkey& hotkey, std::string& error, bool repeats = false);
void unregisterHotkey(void* hwnd, int id);
// Whether this key is held down now, whichever window has the focus.
bool isKeyDown(std::uint32_t virtualKey);
// The window, or one it opened such as a file window, is the one in use.
bool isInFront(void* hwnd);

// The exe file name of a running process, e.g. "iRacingSim64DX11.exe"; empty when there is
// none with this id. A process that doesn't let itself be opened (a game's anti-cheat) is
// looked up in the process list.
std::string processExeName(unsigned long processId);

// Posts kWakeMessage to the window, from any thread: its procedure then takes what another
// thread has for it, also while the window is dragged.
inline constexpr unsigned int kWakeMessage = 0x8001;  // WM_APP + 1
void postWake(void* hwnd);

// Lets the thread sleep until a message comes or the time is over.
void waitForMessage(unsigned int milliseconds);

// Windows' own window to choose a .json file to open, or to save under. nullopt: cancelled, or
// error says why not. Blocks until it is closed; the thread's messages still run.
std::optional<std::filesystem::path> chooseJsonFile(void* hwnd, bool save, const std::string& suggestedName, std::string& error);

// Opens a folder in Explorer. Returns false and sets error on failure.
bool openFolder(const std::filesystem::path& folder, std::string& error);
// Puts UTF-8 text on the clipboard as Unicode text.
bool copyToClipboard(void* hwnd, const std::string& text, std::string& error);

}  // namespace srxr::frontend::win
