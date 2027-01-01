#include "RigAnchorStore.h"

#include "ConfigStore.h"
#include "CrashReporter.h"

#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace srxr
{
namespace
{
constexpr const char* kFileName = "rig-anchor.json";
constexpr const char* kStateFileName = "layer-state.json";

RigAnchorRead readAnchorFile(const std::filesystem::path& file)
{
    RigAnchorRead out;
    std::error_code error;
    const bool there = std::filesystem::exists(file, error);
    if (error) {
        out.status = RigAnchorRead::Status::Failed;
        out.error = "it can't be looked up, error " + std::to_string(error.value());
        return out;
    }
    if (!there) {
        return out;
    }
    std::ifstream in(file, std::ios::binary);
    std::string text(detection::kMaxAnchorTextLength + 1, '\0');
    if (in) {
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
    }
    if (!in.is_open() || in.bad()) {
        out.status = RigAnchorRead::Status::Failed;
        out.error = "it can't be read";
        return out;
    }
    text.resize(static_cast<std::size_t>(in.gcount()));
    out.status = RigAnchorRead::Status::Ok;
    out.text = std::move(text);
    return out;
}

#if defined(_WIN32)
std::string lastError(const char* what) { return std::string(what) + " failed, Windows error " + std::to_string(GetLastError()); }

// Writes a new file next to the old one, then renames it over it.
bool replaceFile(const std::filesystem::path& file, const std::string& text, std::string& error)
{
    std::error_code ignored;
    std::filesystem::create_directories(file.parent_path(), ignored);  // a failure shows in CreateFileW

    std::filesystem::path temp = file;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    const HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = lastError("creating the new file");
        return false;
    }
    DWORD written = 0;
    // Flushed before the rename, so a power cut can't leave the new name on an empty file.
    bool ok = WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0 && written == text.size() &&
              FlushFileBuffers(handle) != 0;
    if (!ok) {
        error = lastError("writing the new file");
    }
    CloseHandle(handle);
    // Another program (a virus scanner, an editor) may have the file open for a moment.
    constexpr int kTries = 5;
    constexpr DWORD kRetryMs = 20;
    for (int i = 0; ok; ++i) {
        if (MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
            return true;
        }
        const DWORD code = GetLastError();
        if (i + 1 >= kTries || (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED)) {
            error = "replacing the file failed, Windows error " + std::to_string(code);
            ok = false;
        } else {
            Sleep(kRetryMs);
        }
    }
    DeleteFileW(temp.c_str());
    return false;
}
#else
bool replaceFile(const std::filesystem::path& file, const std::string& text, std::string& error)
{
    std::filesystem::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out) {
            error = "writing the new file failed";
            return false;
        }
    }
    std::error_code code;
    std::filesystem::rename(temp, file, code);
    if (code) {
        error = "replacing the file failed: " + code.message();
        return false;
    }
    return true;
}
#endif

uint32_t thisProcessId()
{
#if defined(_WIN32)
    return GetCurrentProcessId();
#else
    return static_cast<uint32_t>(getpid());
#endif
}
}  // namespace

RigAnchorFile systemRigAnchorFile()
{
    RigAnchorFile out;
    const config::ConfigFolder folder = config::resolveConfigFolderFromSystem();
    if (!folder.ok) {
        out.pathForLog = kFileName;
        out.read = []() { return RigAnchorRead{}; };
        out.write = [why = folder.error](const std::string&, std::string& error) {
            error = why;
            return false;
        };
        return out;
    }
    const std::filesystem::path file = config::configFile(folder, kFileName);
    out.pathForLog = config::pathToUtf8(file);
    out.read = [file]() { return readAnchorFile(file); };
    out.write = [file](const std::string& text, std::string& error) { return replaceFile(file, text, error); };
    return out;
}

const char* toString(LayerState::Centre centre)
{
    switch (centre) {
    case LayerState::Centre::Restored:
        return "restored";
    case LayerState::Centre::Set:
        return "set";
    case LayerState::Centre::Needed:
        return "needed";
    case LayerState::Centre::Off:
        return "off";
    case LayerState::Centre::Default:
        break;
    }
    return "default";
}

namespace
{
// For a JSON string: a cause may quote a driver's text.
std::string escaped(const char* text)
{
    std::string out;
    for (; *text != '\0'; ++text) {
        if (*text == '"' || *text == '\\') {
            out += '\\';
            out += *text;
        } else {
            out += static_cast<unsigned char>(*text) < 0x20 ? ' ' : *text;
        }
    }
    return out;
}
}  // namespace

std::string layerStateText(const LayerState& state, uint32_t processId, const MenuState& menu)
{
    const bool explain = state.centre == LayerState::Centre::Needed || state.centre == LayerState::Centre::Off;
    return std::string("{\"version\": 1, \"session\": \"") + (state.running ? "running" : "ended") + "\", \"centre\": \"" + toString(state.centre) +
           "\", \"reason\": \"" + (explain ? escaped(state.reason) : "") + "\", \"menu\": \"" + (menu.on ? "on" : "off") + "\", \"menu_reason\": \"" +
           (menu.on ? "" : escaped(menu.reason)) + "\", \"process_id\": " + std::to_string(processId) + "}\n";
}

LayerStateFile systemLayerStateFile()
{
    LayerStateFile out;
    const config::ConfigFolder folder = config::resolveConfigFolderFromSystem();
    if (!folder.ok) {
        out.pathForLog = kStateFileName;
        out.write = [why = folder.error](const std::string&, std::string& error) {
            error = why;
            return false;
        };
        return out;
    }
    const std::filesystem::path file = folder.path.parent_path() / kStateFileName;
    out.pathForLog = config::pathToUtf8(file);
    out.write = [file](const std::string& text, std::string& error) { return replaceFile(file, text, error); };
    return out;
}

RigAnchorStore::RigAnchorStore(RigAnchorFile file, LayerStateFile state, LogSink sink)
    : m_file(std::move(file))
    , m_stateFile(std::move(state))
    , m_sink(std::move(sink))
{
}

RigAnchorStore::~RigAnchorStore() { stop(); }

RigAnchorStore::Loaded RigAnchorStore::load()
{
    poll();
    RigAnchorRead read;
    {
        std::lock_guard<std::mutex> lock(m_fileMutex);
        read = m_file.read();
    }
    if (read.status == RigAnchorRead::Status::Missing) {
        m_sink("Rig centre: none saved yet (" + m_file.pathForLog + "); the recenter key sets it");
        return {};
    }
    std::string why = read.error;
    if (read.status == RigAnchorRead::Status::Ok) {
        const detection::AnchorParse parsed = detection::anchorFromText(read.text);
        if (parsed.anchor) {
            m_sink("Rig centre: read from " + m_file.pathForLog);
            return {parsed.anchor, false};
        }
        why = parsed.error;
    }
    m_sink("Rig centre: " + m_file.pathForLog + " refused (" + why + "); it is left as it is until the recenter key sets a new centre");
    return {std::nullopt, true};
}

bool RigAnchorStore::trySave(const detection::Pose& anchor) noexcept
{
    try {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return false;
        }
        m_waiting = anchor;
        lock.unlock();
        m_wake.notify_one();
        return true;
    } catch (...) {
        return false;
    }
}

void RigAnchorStore::save(const detection::Pose& anchor) noexcept
{
    try {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_waiting = anchor;
        }
        m_wake.notify_one();
    } catch (...) {
        // Locking failed: this centre isn't kept.
    }
}

bool RigAnchorStore::tryReport(const LayerState& state) noexcept
{
    try {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return false;
        }
        m_waitingState = state;
        m_lastState = state;
        lock.unlock();
        m_wake.notify_one();
        return true;
    } catch (...) {
        return false;
    }
}

void RigAnchorStore::report(const LayerState& state) noexcept
{
    try {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_waitingState = state;
            m_lastState = state;
        }
        m_wake.notify_one();
    } catch (...) {
        // Locking failed: the launcher keeps the last state.
    }
}

void RigAnchorStore::takeMenu(const MenuState& menu)
{
    m_menu = menu;
    if (m_lastState.running) {
        m_waitingState = m_lastState;
    }
}

bool RigAnchorStore::tryReportMenu(const MenuState& menu) noexcept
{
    try {
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            return false;
        }
        takeMenu(menu);
        lock.unlock();
        m_wake.notify_one();
        return true;
    } catch (...) {
        return false;
    }
}

void RigAnchorStore::reportMenu(const MenuState& menu) noexcept
{
    try {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            takeMenu(menu);
        }
        m_wake.notify_one();
    } catch (...) {
        // Locking failed: the launcher keeps the last state.
    }
}

void RigAnchorStore::poll()
{
    std::lock_guard<std::mutex> file(m_fileMutex);
    std::optional<detection::Pose> anchor;
    std::optional<LayerState> state;
    MenuState menu;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        anchor.swap(m_waiting);
        state.swap(m_waitingState);
        menu = m_menu;
    }
    if (anchor) {
        writeAnchor(*anchor);
    }
    if (state) {
        writeState(*state, menu);
    }
}

void RigAnchorStore::writeState(const LayerState& state, const MenuState& menu)
{
    if (!m_stateFile.write) {
        return;
    }
    std::string text = layerStateText(state, thisProcessId(), menu);
    if (text == m_stateWritten) {
        return;
    }
    std::string error;
    if (m_stateFile.write(text, error)) {
        m_stateWritten = std::move(text);
        return;
    }
    m_stateWritten.clear();
    m_sink("The launcher isn't told about the rig centre and the headset menu: " + m_stateFile.pathForLog + " not written (" + error + ")");
}

void RigAnchorStore::writeAnchor(const detection::Pose& anchor)
{
    std::string error = "it has no text form";
    const std::optional<std::string> text = detection::anchorToText(anchor);
    if (text && m_file.write(*text, error)) {
        m_sink("Rig centre saved to " + m_file.pathForLog);
    } else {
        m_sink("Rig centre not saved to " + m_file.pathForLog + " (" + error + "); it holds until the game closes, then press the recenter key again");
    }
}

bool RigAnchorStore::start(std::string& error)
{
    stop();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping = false;
    }
    try {
        m_thread = std::thread([this]() {
            diagnostics::armCrashGuard();  // a fault on this thread is reported too
            for (;;) {
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_wake.wait(lock, [this]() { return m_waiting.has_value() || m_waitingState.has_value() || m_stopping; });
                    if (m_stopping) {
                        return;  // stop() writes what is left
                    }
                }
                try {
                    poll();
                } catch (...) {
                    // Out of memory, say: this centre isn't kept; the next one is tried.
                }
            }
        });
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

void RigAnchorStore::stop() noexcept
{
    try {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
        }
        m_wake.notify_all();
        if (m_thread.joinable()) {
            m_thread.join();
        }
        poll();
    } catch (...) {
        // Nothing more to do: at worst the last centre isn't kept.
    }
}
}  // namespace srxr
