#pragma once

// Recorder: one sample a second of a run inside the game (M11; SR-07, SR-08, SR-15, IF-09;
// UT-16). Portable C++17.
//
// On its own thread it takes the process's memory (MemoryProbe) and what the frame path left
// since the last sample (window), writes one line to the layer's log and, in development mode,
// one row to a CSV and the time of each frame (Counters.h) to a second file. It writes the run health summary to a file once a minute, for a game that
// never ends its OpenXR instance, and at the end. The frame path only
// calls window, once a second: no allocation, no waiting. Totals are kept in fixed memory, so a
// long run costs no more than a short one.

#include "Counters.h"
#include "MemoryProbe.h"
#include "RunHealth.h"

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace srxr::diagnostics
{
// One timing window of the layer.
struct FrameWindow {
    uint32_t frames = 0;
    uint32_t missedFrames = 0;
    uint32_t maskedFrames = 0;
    double hookP99Ms = 0.0;              // the layer's own time per frame
    std::optional<double> maskGpuP99Ms;  // the mask draw, both eyes; empty: none measured
    uint64_t layerGpuBytes = 0;          // buffers and textures the layer made
    uint64_t exceptionsTotal = 0;        // running total
};

// diagnostics.json as the Recorder uses it.
struct RecorderSettings {
    bool csv = false;  // development mode: the counters, the CSV and the times too
    int sampleMs = 1000;
    int keepCsv = 10;  // files, the one being written included; as many files of times
    int timesMb = 50;  // the largest file of times; 0: none
    RunHealthInput health;  // the budgets and the warm-up
};

struct RecorderSetup {
    std::string game;
    bool layerOn = false;  // masks on, not only passing through
    std::filesystem::path folder;  // for the CSV and the summary
    std::unique_ptr<MemoryProbe> probe;  // may be empty
    std::function<void(const std::string&)> log;
    // The settings when they changed since the last call; it logs a file it refuses.
    std::function<std::optional<RecorderSettings>(const std::function<void(const std::string&)>& log)> settings;
    std::function<int64_t()> clockNs;  // monotonic
    std::function<std::optional<bool>()> crash;  // whether a crash was reported; empty: not known
    std::string date;      // UTC now, ISO 8601, for the summary
    std::string fileStamp;  // and for the CSV's name, e.g. 20270101-120000
};

inline constexpr const char* kCsvHeader =
    "time_s,commit,game,layer_on,cpu_private_mb,cpu_working_set_mb,gpu_dedicated_mb,gpu_layer_alloc_mb,hook_cpu_ms,mask_gpu_ms,missed_frames";
inline constexpr const char* kTimesHeader = "time_s,frame,moment";  // time_s as in the CSV
inline constexpr const char* kHealthFileName = "SimRacingXR_Health.txt";

class Recorder
{
public:
    explicit Recorder(RecorderSetup setup);
    ~Recorder();  // stops the thread; writes nothing more
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // The frame path, one thread. A busy lock keeps the window for the next call.
    void window(const FrameWindow& window) noexcept;
    void useDevice(void* d3dDevice) noexcept;

    // The thread: sample every sampleMs. onThread is called on it first (the layer's crash guard).
    bool start(std::string& error, void (*onThread)() = nullptr);
    void sample();                   // one sample; the thread's, or a test's without a thread
    // Stops the thread and writes the summary file. Returns the summary.
    RunHealth finish(bool cleanShutdown);

private:
    void stop() noexcept;
    void applySettings();
    void openCsv();
    void makeRoom(const char* prefix);
    std::string fileName(const char* prefix, int& files) const;
    void writeTimes();
    void closeTimes();
    CountTable counts() const;  // of this run
    void logCounts();
    RunHealth writeHealth(bool cleanShutdown);
    double seconds() const;

    RecorderSetup m_setup;
    RecorderSettings m_settings;
    int64_t m_startNs = 0;

    FrameWindow m_pending;  // the frame path's own
    bool m_havePending = false;
    std::mutex m_windowMutex;  // the two below
    FrameWindow m_window;
    bool m_haveWindow = false;

    // The sampling thread's.
    RunTotals m_totals;
    uint64_t m_exceptions = 0;
    uint64_t m_samples = 0;
    bool m_masked = false;  // some frame was
    uint64_t m_layerGpuBytes = 0;
    std::ofstream m_csv;
    bool m_csvFailed = false;
    int m_csvFiles = 0;
    std::ofstream m_times;
    int m_timesFiles = 0;
    uint64_t m_timesBytes = 0;
    bool m_timesDone = false;  // full, or it can't be written
    uint64_t m_timesLost = 0;
    std::unique_ptr<std::array<Stamped, kStampsKept>> m_stamps;
    CountTable m_countsBefore{};  // the process's, when this run started
    std::optional<double> m_lastRowS;

    std::mutex m_threadMutex;
    std::condition_variable m_wake;
    bool m_stopping = false;
    std::thread m_thread;
};
}  // namespace srxr::diagnostics
