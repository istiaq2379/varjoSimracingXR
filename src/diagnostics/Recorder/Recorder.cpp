// Recorder: a sample a second, the CSV and the run health summary (M11; SR-07, SR-08; UT-16).
#include "Recorder.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <system_error>
#include <utility>
#include <vector>

#ifndef SRXR_COMMIT
#define SRXR_COMMIT "unknown"
#endif

namespace srxr::diagnostics
{
namespace
{
constexpr uint64_t kSamplesPerHealthFile = 60;
constexpr const char* kCsvPrefix = "SimRacingXR_Run_";
constexpr const char* kTimesPrefix = "SimRacingXR_Times_";

// A game may have set a locale with a decimal comma.
std::string number(double value, int decimals)
{
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    std::string out = text;
    std::replace(out.begin(), out.end(), ',', '.');
    return out;
}

std::string number(const std::optional<double>& value, int decimals) { return value ? number(*value, decimals) : std::string(); }

double toMb(uint64_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); }

// The name without what would break a CSV row.
std::string plainName(std::string name)
{
    for (char& c : name) {
        if (c == ',' || c == '"' || static_cast<unsigned char>(c) < 0x20) {
            c = ' ';
        }
    }
    return name;
}

void merge(FrameWindow& into, const FrameWindow& next)
{
    into.frames += next.frames;
    into.missedFrames += next.missedFrames;
    into.maskedFrames += next.maskedFrames;
    into.hookP99Ms = (std::max)(into.hookP99Ms, next.hookP99Ms);
    if (next.maskGpuP99Ms) {
        into.maskGpuP99Ms = (std::max)(into.maskGpuP99Ms.value_or(0.0), *next.maskGpuP99Ms);
    }
    into.layerGpuBytes = next.layerGpuBytes;
    into.exceptionsTotal = next.exceptionsTotal;
}
}  // namespace

Recorder::Recorder(RecorderSetup setup)
    : m_setup(std::move(setup))
{
    m_setup.game = plainName(m_setup.game);
    m_startNs = m_setup.clockNs();
    m_countsBefore = countsNow();
    applySettings();
}

Recorder::~Recorder()
{
    stop();
    setDevelopmentMode(false);
}

double Recorder::seconds() const { return static_cast<double>(m_setup.clockNs() - m_startNs) / 1.0e9; }

void Recorder::window(const FrameWindow& window) noexcept
{
    if (m_havePending) {
        merge(m_pending, window);
    } else {
        m_pending = window;
        m_havePending = true;
    }
    std::unique_lock<std::mutex> lock(m_windowMutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        return;
    }
    if (m_haveWindow) {
        merge(m_window, m_pending);
    } else {
        m_window = m_pending;
        m_haveWindow = true;
    }
    m_havePending = false;
}

void Recorder::useDevice(void* d3dDevice) noexcept
{
    if (m_setup.probe) {
        m_setup.probe->useDevice(d3dDevice);
    }
}

void Recorder::applySettings()
{
    const std::optional<RecorderSettings> next = m_setup.settings ? m_setup.settings(m_setup.log) : std::nullopt;
    if (!next) {
        return;
    }
    if (next->sampleMs != m_settings.sampleMs) {
        m_lastRowS.reset();  // the gap to the next row is no longer one period
    }
    m_settings = *next;
    setDevelopmentMode(m_settings.csv);
    if (!m_settings.csv && m_csv.is_open()) {
        m_csv.close();
        m_setup.log("Diagnostics: production mode, the CSV is closed");
    }
    if (!m_settings.csv) {
        closeTimes();
    }
    m_csvFailed = false;
    m_timesDone = false;
}

// Only files of this name are ever deleted, the oldest first.
void Recorder::makeRoom(const char* prefix)
{
    namespace fs = std::filesystem;
    std::error_code error;
    fs::create_directories(m_setup.folder, error);
    std::vector<fs::path> old;
    for (fs::directory_iterator it(m_setup.folder, error), end; !error && it != end; it.increment(error)) {
        const std::string name = it->path().filename().u8string();
        if (name.rfind(prefix, 0) == 0 && it->path().extension() == ".csv") {
            old.push_back(it->path());
        }
    }
    std::sort(old.begin(), old.end());
    const std::size_t keep = static_cast<std::size_t>((std::max)(m_settings.keepCsv, 1)) - 1;
    for (std::size_t i = 0; i + keep < old.size(); ++i) {
        fs::remove(old[i], error);
    }
}

std::string Recorder::fileName(const char* prefix, int& files) const
{
    ++files;
    return prefix + m_setup.fileStamp + (files == 1 ? std::string() : "-" + std::to_string(files)) + ".csv";
}

CountTable Recorder::counts() const
{
    CountTable now = countsNow();
    for (std::size_t i = 0; i < now.size(); ++i) {
        now[i] -= m_countsBefore[i];
    }
    return now;
}

void Recorder::logCounts()
{
    char text[640];
    formatCounts(counts(), text, sizeof(text));
    m_setup.log(std::string("counters mode=") + (m_settings.csv ? "development " : "production ") + text);
}

void Recorder::closeTimes()
{
    if (!m_times.is_open()) {
        return;
    }
    m_times.close();
    if (m_timesLost > 0) {
        m_setup.log("Diagnostics: " + std::to_string(m_timesLost) + " times were lost between two samples; a smaller sample_ms keeps them all");
        m_timesLost = 0;
    }
}

// Taken from the ring even when no file is written, so that a later file starts with its own.
void Recorder::writeTimes()
{
    if (!m_stamps) {
        m_stamps = std::make_unique<std::array<Stamped, kStampsKept>>();
    }
    const std::size_t taken = takeStamps(m_stamps->data(), m_stamps->size(), m_timesLost);
    if (m_timesDone || m_settings.timesMb <= 0 || taken == 0) {
        return;
    }
    if (!m_times.is_open()) {
        makeRoom(kTimesPrefix);
        const std::string name = fileName(kTimesPrefix, m_timesFiles);
        m_times.clear();
        m_times.open(m_setup.folder / name, std::ios::out | std::ios::trunc | std::ios::binary);
        m_times << kTimesHeader << '\n';
        m_timesBytes = 0;
        m_setup.log(m_times ? "Diagnostics: a time for each frame in " + name : "Diagnostics: " + name + " can't be written; no times");
    }
    std::string rows;
    for (std::size_t i = 0; i < taken; ++i) {
        const Stamped& at = (*m_stamps)[i];
        rows += number(static_cast<double>(at.ns - m_startNs) / 1.0e9, 6) + "," + std::to_string(at.frame) + "," + momentName(at.what) + "\n";
    }
    m_times << rows;
    m_times.flush();
    m_timesBytes += rows.size();
    const bool full = m_timesBytes >= static_cast<uint64_t>(m_settings.timesMb) * 1024 * 1024;
    if (!m_times || full) {
        m_timesDone = true;
        closeTimes();
        m_setup.log(full ? "Diagnostics: the file of times is full (times_mb); it ends here" : "Diagnostics: the file of times can't be written any more; it ends here");
    }
}

void Recorder::openCsv()
{
    makeRoom(kCsvPrefix);
    const std::string name = fileName(kCsvPrefix, m_csvFiles);
    m_csv.clear();
    m_csv.open(m_setup.folder / name, std::ios::out | std::ios::trunc | std::ios::binary);
    m_csv << kCsvHeader << '\n';
    m_csv.flush();
    m_csvFailed = !m_csv;
    m_lastRowS.reset();
    m_setup.log(m_csvFailed ? "Diagnostics: " + name + " can't be written; no CSV" : "Diagnostics: development mode, one row a sample in " + name);
}

void Recorder::sample()
{
    applySettings();
    FrameWindow window;
    bool haveWindow = false;
    {
        std::lock_guard<std::mutex> lock(m_windowMutex);
        std::swap(haveWindow, m_haveWindow);
        window = m_window;
    }
    const double now = seconds();
    const MemorySample memory = m_setup.probe ? m_setup.probe->sample() : MemorySample{};
    if (haveWindow) {
        m_exceptions = window.exceptionsTotal;
        m_layerGpuBytes = window.layerGpuBytes;
        m_masked = m_masked || window.maskedFrames > 0;
    }
    if (now >= m_settings.health.warmupS) {
        if (haveWindow) {
            m_totals.addWindow(window.hookP99Ms, window.maskGpuP99Ms, window.missedFrames);
        }
        m_totals.addMemory(now, memory.cpuPrivateMb, memory.gpuDedicatedMb);
    }
    const auto orDash = [](const std::optional<double>& value) { return value ? number(*value, 1) : std::string("-"); };
    m_setup.log("memory cpu private " + orDash(memory.cpuPrivateMb) + " MB, working set " + orDash(memory.cpuWorkingSetMb) + " MB | gpu dedicated " +
                orDash(memory.gpuDedicatedMb) + " MB, layer " + number(toMb(m_layerGpuBytes), 1) + " MB");

    if (m_samples++ % kSamplesPerHealthFile == 0) {
        writeHealth(false);
    }
    if (!m_settings.csv) {
        return;
    }
    logCounts();
    writeTimes();
    if (m_csvFailed) {
        return;
    }
    if (!m_csv.is_open()) {
        openCsv();
    }
    m_csv << number(now, 3) << ',' << SRXR_COMMIT << ',' << m_setup.game << ',' << (m_setup.layerOn ? 1 : 0) << ',' << number(memory.cpuPrivateMb, 1) << ','
          << number(memory.cpuWorkingSetMb, 1) << ',' << number(memory.gpuDedicatedMb, 1) << ',' << number(toMb(m_layerGpuBytes), 1) << ','
          << (haveWindow ? number(window.hookP99Ms, 4) : std::string()) << ',' << (haveWindow ? number(window.maskGpuP99Ms, 4) : std::string()) << ','
          << (haveWindow ? std::to_string(window.missedFrames) : std::string()) << '\n';
    m_csv.flush();
    if (!m_csv) {
        m_csvFailed = true;
        m_csv.close();
        m_setup.log("Diagnostics: the CSV can't be written any more; it ends here");
        return;
    }
    ++m_totals.csvRows;
    if (m_lastRowS) {
        const double periods = std::round((now - *m_lastRowS) * 1000.0 / m_settings.sampleMs);
        m_totals.csvGaps += periods > 1.0 ? static_cast<uint64_t>(periods) - 1 : 0;
    }
    m_lastRowS = now;
}

bool Recorder::start(std::string& error, void (*onThread)())
{
    try {
        m_thread = std::thread([this, onThread] {
            if (onThread != nullptr) {
                onThread();
            }
            auto next = std::chrono::steady_clock::now();
            std::unique_lock<std::mutex> lock(m_threadMutex);
            while (!m_stopping) {
                next += std::chrono::milliseconds((std::max)(m_settings.sampleMs, 1));
                if (m_wake.wait_until(lock, next, [this] { return m_stopping; })) {
                    break;
                }
                lock.unlock();
                try {
                    sample();
                } catch (...) {
                    // One sample less; the game goes on.
                }
                // After a long stall, one sample and not all the ones missed.
                next = (std::max)(next, std::chrono::steady_clock::now() - std::chrono::milliseconds((std::max)(m_settings.sampleMs, 1)));
                lock.lock();
            }
        });
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

void Recorder::stop() noexcept
{
    if (!m_thread.joinable()) {
        return;
    }
    try {
        {
            std::lock_guard<std::mutex> lock(m_threadMutex);
            m_stopping = true;
        }
        m_wake.notify_all();
        m_thread.join();
    } catch (...) {
    }
}

RunHealth Recorder::finish(bool cleanShutdown)
{
    stop();
    if (m_settings.csv) {
        writeTimes();
        closeTimes();
    }
    if (m_csv.is_open()) {
        m_csv.close();
    }
    logCounts();
    return writeHealth(cleanShutdown);
}

RunHealth Recorder::writeHealth(bool cleanShutdown)
{
    RunHealth health;
    health.input = m_settings.health;
    health.input.commit = SRXR_COMMIT;
    health.input.date = m_setup.date;
    health.input.target = m_setup.game;
    health.layerLoaded = true;
    health.state = m_masked ? "masking" : "passthrough";
    health.durationS = seconds();
    const CountTable counted = counts();
    health.mode = m_settings.csv ? "development" : "production";
    health.framesSeen = counted[static_cast<std::size_t>(Count::EndFrame)];
    health.passthroughFallbacks = counted[static_cast<std::size_t>(Count::Fallbacks)];
    health.errors = m_exceptions;
    health.cleanShutdown = cleanShutdown;
    health.crash = m_setup.crash ? m_setup.crash() : std::nullopt;
    judgeRunHealth(health, m_totals);
    const std::string text = formatRunHealth(health);
    std::error_code ignored;
    std::filesystem::create_directories(m_setup.folder, ignored);
    std::ofstream out(m_setup.folder / kHealthFileName, std::ios::out | std::ios::trunc | std::ios::binary);
    out << text;
    for (const std::string& reason : health.failReasons) {
        out << "FAIL: " << reason << '\n';
    }
    return health;
}
}  // namespace srxr::diagnostics
