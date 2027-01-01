#pragma once

// CrashReporter: what is left behind when the layer or the bench crashes (M19; SR-16, IF-09;
// UT-33, ST-10). Owner: diagnostics-dev. Everything stays on this PC; nothing is sent.
//
// A fault in the layer's own work, inside a call from the game: one dump and one record are
// written, the fault becomes the C++ exception LayerFault, and the layer's catch-alls (which are
// around all of its own work) let the game's call go on. layerFaulted() is true from then on, and
// the layer passes every call straight through. This needs /EHa in the layer's own code, so that
// its locks are given back on the way out.
// A crash anywhere else in the game: a record only, and then the filter that was there before
// runs, as without the layer. In the bench every crash gets both files.
//
// At most one dump and one record per process. All memory is taken at the start; the handler
// allocates nothing and waits a bounded time. Only Windows has a handler; the rest is portable.

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>

namespace srxr::diagnostics
{
inline constexpr const char* kCrashPrefix = "SimRacingXR_Crash_";  // ..._<stamp>_<program>.txt and .dmp

struct CrashSetup {
    std::filesystem::path folder;
    std::string program;    // "iRacing", "bench"; part of the file names
    std::string fileStamp;  // local time, e.g. 20270101-120000
    std::string date;       // UTC, ISO 8601, of the start
    int keep = 10;          // crashes to keep, a new one included
    bool withData = false;  // a larger dump, with the memory the stacks point to
    bool wholeProgram = false;  // the bench: every crash is ours
};

// Removes old crashes and sets the handler. Once per process: later calls change nothing and are
// true. The code must stay loaded from here on (ModulePin.h). Not from DllMain.
bool startCrashReporter(const CrashSetup& setup, std::string& error);
// The handler is there; a dump or record was begun.
bool crashReporterOn() noexcept;
bool crashReported() noexcept;

// For the record, at any time, from any thread; the last text counts, cut when long.
enum class CrashFact { Runtime, State };
void setCrashFact(CrashFact fact, const char* text) noexcept;
// Keeps the last lines of the log. One thread at a time.
void keepLogLine(const char* line) noexcept;

// ---- The layer's guard ----

// What a fault in the layer's own work becomes. No message: nothing may be allocated.
struct LayerFault : std::exception {
    const char* what() const noexcept override { return "a fault in the layer"; }
};
// Called first in every call from the game; once per thread it does something.
void armCrashGuard() noexcept;
bool layerFaulted() noexcept;
// Around the game's call to the next layer or the runtime: a fault in there isn't the layer's.
class Downstream
{
public:
    Downstream() noexcept;
    ~Downstream();
    Downstream(const Downstream&) = delete;
    Downstream& operator=(const Downstream&) = delete;

private:
    bool m_before;
};

// ---- Parts, for the handler and the tests ----

struct CrashWhat {
    std::uint32_t code = 0;     // Windows' exception code
    std::uint64_t address = 0;
    const char* module = "";    // the file the address is in, without its folder
    std::uint64_t offset = 0;   // in that module
    std::uint32_t thread = 0;
    bool ours = false;
    const char* dump = "";      // the dump's file name, or why there is none
};
// The record as text, into out. Returns its length. Allocates nothing.
std::size_t formatCrashRecord(const CrashWhat& what, char* out, std::size_t size) noexcept;
// "SimRacingXR_Crash_20270101-120000_iRacing"; only letters, digits, - and . of program.
std::string crashFileStem(const CrashSetup& setup);
// Leaves the newest keep - 1 crashes, so that there is room for one more.
void removeOldCrashes(const std::filesystem::path& folder, int keep);

// Tests only: as if the layer had had a fault; and as at the start of a process.
void setLayerFaultedForTesting(bool faulted) noexcept;
void setCrashSetupForTesting(const CrashSetup& setup);

namespace detail
{
// Shared with CrashReporterWin.cpp.
bool startHandler(const CrashSetup& setup, const std::filesystem::path& stem, std::string& error);
void markFaulted() noexcept;
bool inDownstream() noexcept;
}  // namespace detail
}  // namespace srxr::diagnostics
