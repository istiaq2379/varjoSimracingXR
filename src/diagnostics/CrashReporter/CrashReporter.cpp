// CrashReporter, the portable part: the record, the files to keep, the state (SR-16; UT-33).
#include "CrashReporter.h"
#include "Counters.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <set>
#include <system_error>

#ifndef SRXR_COMMIT
#define SRXR_COMMIT "local"
#endif

namespace srxr::diagnostics
{
namespace
{
constexpr std::size_t kFactBytes = 200;
constexpr std::size_t kLineBytes = 384;  // as LayerLog
constexpr std::size_t kLines = 40;

// Plain memory, so the handler can read it whatever state the process is in.
char g_program[kFactBytes] = "";
char g_date[40] = "";
char g_facts[2][kFactBytes] = {"unknown", "unknown"};
char g_lines[kLines][kLineBytes] = {};
std::atomic<std::uint32_t> g_nextLine{0};
std::atomic<bool> g_on{false};
std::atomic<bool> g_faulted{false};
thread_local bool t_downstream = false;

void copy(char* to, std::size_t size, const char* from) noexcept
{
    const std::size_t length = (std::min)(std::strlen(from), size - 1);
    std::memcpy(to, from, length);
    to[length] = '\0';
}
}  // namespace

bool startCrashReporter(const CrashSetup& setup, std::string& error)
{
    if (g_on.load(std::memory_order_acquire)) {
        return true;
    }
    std::error_code ec;
    std::filesystem::create_directories(setup.folder, ec);
    if (setup.folder.empty() || ec) {
        error = "its folder can't be made";
        return false;
    }
    removeOldCrashes(setup.folder, setup.keep);
    copy(g_program, sizeof(g_program), setup.program.c_str());
    copy(g_date, sizeof(g_date), setup.date.c_str());
    if (!detail::startHandler(setup, setup.folder / crashFileStem(setup), error)) {
        return false;
    }
    g_on.store(true, std::memory_order_release);
    return true;
}

bool crashReporterOn() noexcept { return g_on.load(std::memory_order_acquire); }

void setCrashFact(CrashFact fact, const char* text) noexcept { copy(g_facts[fact == CrashFact::Runtime ? 0 : 1], kFactBytes, text); }

void keepLogLine(const char* line) noexcept
{
    const std::uint32_t at = g_nextLine.load(std::memory_order_relaxed);
    copy(g_lines[at % kLines], kLineBytes, line);
    g_nextLine.store(at + 1, std::memory_order_release);
}

bool layerFaulted() noexcept { return g_faulted.load(std::memory_order_acquire); }

Downstream::Downstream() noexcept : m_before(t_downstream) { t_downstream = true; }
Downstream::~Downstream() { t_downstream = m_before; }

std::size_t formatCrashRecord(const CrashWhat& what, char* out, std::size_t size) noexcept
{
    std::size_t used = 0;
    const auto add = [&](const char* format, auto... values) {
        if (used + 1 < size) {
            const int length = std::snprintf(out + used, size - used, format, values...);
            used = length < 0 ? used : (std::min)(used + static_cast<std::size_t>(length), size - 1);
        }
    };
    if (size > 0) {
        out[0] = '\0';
    }
    add("%s", "SimRacingXR crash record. It stays on this PC; send it by hand if you want it looked at.\n");
    add("commit=%s\nprogram=%s\nstarted=%s\n", SRXR_COMMIT, g_program, g_date);
    add("fault_in=%s\n", what.ours ? "SimRacingXR" : "the game or another program part");
    add("exception=0x%08X\naddress=0x%016llX\nmodule=%s+0x%llX\nthread=%u\n", static_cast<unsigned>(what.code),
        static_cast<unsigned long long>(what.address), what.module, static_cast<unsigned long long>(what.offset), static_cast<unsigned>(what.thread));
    add("openxr_runtime=%s\nstate=%s\ndump=%s\n", g_facts[0], g_facts[1], what.dump);
    if (used + 1 < size) {
        add("%s", "counters: ");
        used += formatCounts(countsNow(), out + used, size - used);
        add("%s", "\n");
    }
    const std::uint32_t next = g_nextLine.load(std::memory_order_acquire);
    add("%s", "last log lines:\n");
    for (std::uint32_t i = next > kLines ? next - static_cast<std::uint32_t>(kLines) : 0; i < next; ++i) {
        add("  %s\n", g_lines[i % kLines]);
    }
    return used;
}

std::string crashFileStem(const CrashSetup& setup)
{
    std::string program;
    for (const char c : setup.program) {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
        if (keep && program.size() < 40) {
            program += c;
        }
    }
    return kCrashPrefix + setup.fileStamp + "_" + (program.empty() ? "unknown" : program);
}

void removeOldCrashes(const std::filesystem::path& folder, int keep)
{
    namespace fs = std::filesystem;
    std::set<std::string> crashes;  // by name, so by time
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& file = it->path();
        const std::string extension = file.extension().string();
        if (file.filename().string().rfind(kCrashPrefix, 0) == 0 && (extension == ".txt" || extension == ".dmp")) {
            crashes.insert(file.stem().string());
        }
    }
    const std::size_t left = static_cast<std::size_t>((std::max)(keep, 1)) - 1;
    for (auto it = crashes.begin(); crashes.size() > left; it = crashes.erase(it)) {
        fs::remove(folder / (*it + ".txt"), ec);
        fs::remove(folder / (*it + ".dmp"), ec);
    }
}

void setLayerFaultedForTesting(bool faulted) noexcept { g_faulted.store(faulted, std::memory_order_release); }

void setCrashSetupForTesting(const CrashSetup& setup)
{
    copy(g_program, sizeof(g_program), setup.program.c_str());
    copy(g_date, sizeof(g_date), setup.date.c_str());
    g_nextLine.store(0, std::memory_order_release);
}

namespace detail
{
void markFaulted() noexcept { g_faulted.store(true, std::memory_order_release); }
bool inDownstream() noexcept { return t_downstream; }

#if !defined(_WIN32)
bool startHandler(const CrashSetup&, const std::filesystem::path&, std::string& error)
{
    error = "crash reports need Windows";
    return false;
}
#endif
}  // namespace detail

#if !defined(_WIN32)
void armCrashGuard() noexcept {}
bool crashReported() noexcept { return false; }
#endif
}  // namespace srxr::diagnostics
