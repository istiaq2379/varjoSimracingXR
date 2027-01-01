#include "RigMasks.h"

#include "ConfigStore.h"
#include "CrashReporter.h"

#include <limits>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <system_error>
#include <utility>

namespace srxr
{
namespace
{
bool blank(const std::string& text)
{
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

std::optional<MaskFileStamp> statFile(const std::filesystem::path& file)
{
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(file, error);
    if (error) {
        return std::nullopt;
    }
    const uintmax_t size = std::filesystem::file_size(file, error);
    if (error) {
        return std::nullopt;
    }
    MaskFileStamp stamp;
    stamp.modified = static_cast<int64_t>(modified.time_since_epoch().count());
    stamp.size = static_cast<uint64_t>(size);
    return stamp;
}
}  // namespace

RigMaskSource systemRigMaskSource()
{
    RigMaskSource source;
    try {
        const config::ConfigFolder folder = config::resolveConfigFolderFromSystem();
        if (!folder.ok) {
            source.why = folder.error;
            return source;
        }
        const std::filesystem::path file = config::configFile(folder, config::kRigFileName);
        source.available = true;
        source.folder = folder.path;
        source.read = &config::readFileFromDisk;
        source.stat = [file]() -> std::optional<MaskFileStamp> {
            try {
                return statFile(file);
            } catch (...) {
                return std::nullopt;
            }
        };
        source.pathForLog = config::pathToUtf8(file);
    } catch (const std::exception& e) {
        source = RigMaskSource{};
        source.why = std::string("resolving the config folder failed: ") + e.what();
    } catch (...) {
        source = RigMaskSource{};
        source.why = "resolving the config folder failed";
    }
    return source;
}

std::vector<LayerMask> layerMasksFromRig(const config::ActiveMasks& active)
{
    std::vector<LayerMask> masks;
    masks.reserve(active.masks.size());
    for (const config::ActiveMask& a : active.masks) {
        LayerMask mask;
        mask.name = std::string(config::toString(a.owner)) + " " + a.ownerId + "/" + a.id;
        switch (a.owner) {
        case config::MaskOwner::Rig:
            mask.group = MaskGroup::Cabin;
            break;
        case config::MaskOwner::Wheel:
            mask.group = MaskGroup::Wheel;
            break;
        case config::MaskOwner::ButtonBox:
            mask.group = MaskGroup::ButtonBox;
            break;
        }
        switch (a.shape) {
        case config::MaskShape::Box:
            mask.primitive = a.box;
            break;
        case config::MaskShape::Cylinder:
            mask.primitive = a.cylinder;
            mask.radialSegments = a.segments;
            break;
        case config::MaskShape::Torus:
            mask.primitive = a.torus;
            mask.majorSegments = a.majorSegments;
            mask.minorSegments = a.minorSegments;
            break;
        }
        mask.marginM = 0.0f;  // activeMasks already inflated the primitive by margin_m
        mask.softM = a.softM;
        mask.softSteps = a.edgeSteps;
        mask.realWorld = a.realWorld;
        if (a.turnsWithWheel) {
            mask.turnsAbout = active.hub;
        }
        if (a.button) {
            mask.buttonKey = wheel::buttonKey(a.button->device, a.button->button);
        }
        masks.push_back(std::move(mask));
    }
    return masks;
}

MaskOutline maskOutlineFromRig(const config::ActiveMasks& active)
{
    MaskOutline outline;
    outline.widthM = static_cast<float>(active.outline.widthM);
    for (std::size_t i = 0; i < 3; ++i) {
        outline.color[i] = static_cast<float>(active.outline.color[i]);
    }
    return outline;
}

static detection::HandMaskSettings handsFromRig(const config::ActiveMasks& active)
{
    const config::HandsConfig& c = active.hands;
    detection::HandMaskSettings hands;
    hands.enabled = true;
    hands.marginM = static_cast<float>(c.marginM);
    hands.softM = static_cast<float>(c.softM);
    hands.softSteps = static_cast<uint32_t>(c.steps);
    hands.realWorld = active.handsRealWorld;
    hands.holdS = static_cast<float>(c.holdS);
    hands.wheelGrowM = static_cast<float>(c.wheelGrowM);
    hands.stillMarginM = static_cast<float>(c.stillMarginM);
    hands.stillBelowMps = static_cast<float>(c.stillBelowMps);
    hands.widenS = static_cast<float>(c.widenS);
    hands.filter = {static_cast<float>(c.minCutoffHz), static_cast<float>(c.speedGain), static_cast<float>(c.speedCutoffHz)};
    hands.rim = active.rim;
    return hands;
}

RigMaskReader::RigMaskReader(const RigMaskSource& source)
    : m_source(source)
    , m_next(std::make_shared<config::FileRead>())
    , m_loader(source.folder, [next = m_next](const std::filesystem::path&) { return *next; })
{
    if (source.read) {
        config::PipelineLoad pipeline = config::loadPipeline(source.folder, source.read);
        m_pipeline = pipeline.config;
        m_pipelineLines = std::move(pipeline.load.logLines);
    }
}

RigMaskLoad RigMaskReader::load(const config::FileRead& text)
{
    *m_next = text;
    const config::RigLoad rig = config::loadRigConfig(m_loader);
    *m_next = config::FileRead{};
    RigMaskLoad out;
    out.accepted = rig.load.accepted;
    out.source = rig.load.source;
    out.error = rig.load.error;
    out.logLines = std::move(m_pipelineLines);
    m_pipelineLines.clear();
    out.logLines.insert(out.logLines.end(), rig.load.logLines.begin(), rig.load.logLines.end());
    if (!rig.ok) {
        return out;
    }
    const config::ActiveMasks active = config::activeMasks(rig.config);
    for (const std::string& problem : active.problems) {
        out.logLines.push_back("rig.json: " + problem);
    }
    if (!active.ok) {
        return out;
    }
    out.usable = true;
    out.masks = layerMasksFromRig(active);
    out.outline = maskOutlineFromRig(active);
    out.hands = handsFromRig(active);
    out.light = active.light;
    // Only what pipeline.json lists.
    const auto leftOut = [this](const LayerMask& mask) {
        return (mask.group == MaskGroup::Cabin && !m_pipeline.cabin) || (mask.group == MaskGroup::Wheel && !m_pipeline.wheel) ||
               (mask.group == MaskGroup::ButtonBox && !m_pipeline.buttonBox);
    };
    out.masks.erase(std::remove_if(out.masks.begin(), out.masks.end(), leftOut), out.masks.end());
    out.hands.enabled = m_pipeline.hands;
    if (!m_pipeline.wheel) {
        out.hands.rim.reset();
    }
    if (m_pipeline.handFilter == config::HandFilter::None) {
        out.hands.filter.minCutoffHz = std::numeric_limits<float>::infinity();  // every sample as it is
    }
    return out;
}

RigMaskLoad RigMaskReader::loadFromSource()
{
    config::FileRead text;
    if (m_source.read) {
        text = m_source.read(m_source.folder / config::kRigFileName);
    } else {
        text.status = config::FileRead::Status::Missing;
    }
    return load(text);
}

MaskMeshCounts buildLayerMesh(const std::vector<LayerMask>& masks, const MaskMeshLimits& limits, detection::Mesh& mesh, std::vector<float>& alphas,
    std::vector<std::string>& lines, const char* summaryPrefix, const MaskOutline* outline)
{
    MaskMeshReport report;
    buildMaskMesh(masks, limits, mesh, alphas, report, outline);
    lines.insert(lines.end(), report.lines.begin(), report.lines.end());
    char skipped[48] = "";
    if (report.skipped > 0) {
        std::snprintf(skipped, sizeof(skipped), ", %u skipped (real_world 0)", report.skipped);
    }
    char text[288];
    std::snprintf(text, sizeof(text), "%s: %u masks drawn (%u refused%s), %u shells, mesh %zu vertices %zu indices (cap %zu, %zu)", summaryPrefix,
        report.drawn, report.refused, skipped, report.shells, mesh.positions.size(), mesh.indices.size(), limits.maxVertices, limits.maxIndices);
    lines.emplace_back(text);
    MaskMeshCounts counts;
    counts.masks = report.drawn;
    counts.refused = report.refused;
    counts.shells = report.shells;
    counts.coreIndices = report.coreIndices;
    counts.skipped = report.skipped;
    counts.lineIndices = report.lineIndices;
    counts.turningVertices = report.turningVertices;
    counts.hub = report.hub;
    for (int i = 0; outline != nullptr && i < 3; ++i) {
        counts.lineColor[i] = outline->color[i];
    }
    return counts;
}

RigMaskWatcher::RigMaskWatcher(std::unique_ptr<RigMaskReader> reader, std::optional<MaskFileStamp> startStamp, MaskMeshStore& store, MaskMeshLimits limits,
    int64_t logIntervalNs)
    : m_reader(std::move(reader))
    , m_store(store)
    , m_limits(limits)
    , m_logIntervalNs(logIntervalNs)
    , m_lastStamp(startStamp)
{
}

RigMaskWatcher::~RigMaskWatcher() { stop(); }

void RigMaskWatcher::logApplied(std::vector<std::string>& logLines) const
{
    logLines.insert(logLines.end(), m_appliedLines.begin(), m_appliedLines.end());
}

void RigMaskWatcher::setMaskSwitches(SwitchBits switchBits, std::vector<LayerMask> allMasks, uint32_t builtWith, const MaskOutline& outline,
    const detection::HandMaskSettings& hands, const detection::GameLightSettings& light)
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    m_switchBits = std::move(switchBits);
    m_allMasks = std::move(allMasks);
    m_builtSwitches = builtWith;
    m_outline = outline;
    m_hands = hands;
    m_light = light;
    noteButtons();
}

void RigMaskWatcher::setButtons(Pressed pressed)
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    m_pressed = std::move(pressed);
    noteButtons();
}

void RigMaskWatcher::noteButtons()
{
    m_hasButtons = m_pressed && std::any_of(m_allMasks.begin(), m_allMasks.end(), [](const LayerMask& mask) { return mask.buttonKey != 0; });
}

namespace
{
// The buttons of these masks that are held, in the masks' order; the rest are 0.
wheel::PressedButtons litFor(const std::vector<LayerMask>& masks, const wheel::PressedButtons& pressed)
{
    wheel::PressedButtons lit{};
    std::size_t count = 0;
    for (const LayerMask& mask : masks) {
        const auto end = lit.begin() + static_cast<std::ptrdiff_t>(count);
        if (mask.buttonKey != 0 && count < lit.size() && std::find(pressed.begin(), pressed.end(), mask.buttonKey) != pressed.end() &&
            std::find(lit.begin(), end, mask.buttonKey) == end) {
            lit[count++] = mask.buttonKey;
        }
    }
    return lit;
}
}  // namespace

std::vector<LayerMask> RigMaskWatcher::wantedMasks(const std::vector<LayerMask>& all, uint32_t bits, const wheel::PressedButtons& lit, uint32_t* hidden) const
{
    std::vector<LayerMask> masks = m_switchBits ? switchedOnMasks(all, bits, hidden) : all;
    for (LayerMask& mask : masks) {
        if (mask.buttonKey != 0 && std::find(lit.begin(), lit.end(), mask.buttonKey) != lit.end()) {
            mask.realWorld = 1.0f;
        }
    }
    return masks;
}

void RigMaskWatcher::applySwitchesLocked(std::vector<std::string>& logLines)
{
    const uint32_t bits = m_switchBits ? m_switchBits() : m_builtSwitches;
    const wheel::PressedButtons lit = m_hasButtons ? litFor(m_allMasks, m_pressed()) : wheel::PressedButtons{};
    if (bits == m_builtSwitches && lit == m_builtLit) {
        return;
    }
    const bool switched = bits != m_builtSwitches;
    // Tried once per change of the switches: a publish that fails keeps the masks in use
    // and is not repeated every check.
    m_builtSwitches = bits;
    m_builtLit = lit;
    uint32_t hidden = 0;
    const std::vector<LayerMask> on = wantedMasks(m_allMasks, bits, lit, &hidden);
    std::vector<std::string> lines;  // the per-mask lines of a switch are left out: the masks didn't change
    MaskMeshCounts counts = buildLayerMesh(on, m_limits, m_mesh, m_alphas, lines, "Rig masks now (mask switches)", wantedOutline(m_outline, bits));
    counts.hands = wantedHands(m_hands, bits);
    counts.light = m_light;
    const std::string switches = describeMaskSwitches(unpackMaskSwitches(bits));
    std::string why;
    if (!m_store.publish(m_mesh, m_alphas, counts, &why)) {
        logLines.push_back("Mask switches now " + switches + ": the new mesh could not be handed to the renderer (" + why + "); the masks in use stay");
        return;
    }
    if (!switched) {
        if (m_lightChanges++ == 0) {
            logLines.push_back("A button lights its mask; later presses aren't logged");
        }
        return;
    }
    ++m_switchChanges;
    logLines.push_back("Mask switches now " + switches + ": " + std::to_string(hidden) + " of " + std::to_string(m_allMasks.size()) +
                       " rig.json masks hidden");
    if (!lines.empty()) {
        logLines.push_back(lines.back());
    }
}

void RigMaskWatcher::poll(int64_t nowNs, std::vector<std::string>& logLines)
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    ++m_checks;
    pollLocked(nowNs, logLines);
    applySwitchesLocked(logLines);  // after a rig.json change too: it was built with the switches then
    // The rate limit's tail: a change held back is logged once the interval has passed.
    if (m_pendingLog && (!m_loggedAny || nowNs - m_lastLogNs >= m_logIntervalNs)) {
        logApplied(logLines);
        m_loggedAny = true;
        m_lastLogNs = nowNs;
        m_pendingLog = false;
    }
}

void RigMaskWatcher::pollLocked(int64_t nowNs, std::vector<std::string>& logLines)
{
    const RigMaskSource& source = m_reader->source();
    const std::optional<MaskFileStamp> stamp = source.stat ? source.stat() : std::nullopt;
    if (!stamp.has_value()) {
        if (m_lastStamp.has_value() && !m_reportedMissing) {
            logLines.push_back("rig.json: " + source.pathForLog + " is gone; the masks in use stay until it is back");
            m_reportedMissing = true;
        }
        m_lastStamp.reset();  // re-read whatever comes back, even with the old stamp
        return;
    }
    m_reportedMissing = false;
    if (m_lastStamp.has_value() && *m_lastStamp == *stamp) {
        return;  // unchanged since the last read
    }
    config::FileRead text;
    if (source.read) {
        text = source.read(source.folder / config::kRigFileName);
    } else {
        text.status = config::FileRead::Status::Missing;
    }
    const std::optional<MaskFileStamp> after = source.stat ? source.stat() : std::nullopt;
    if (text.status == config::FileRead::Status::Missing || !after.has_value() || *after != *stamp) {
        return;  // gone again, or still being written: the next check tries again
    }
    if (text.status == config::FileRead::Status::Failed) {
        // Like a file not yet seen: the stamp is not recorded, so the next check reads it
        // again (a sharing violation or a file still locked by the editor clears by itself).
        // Logged once per distinct cause.
        const std::string error = "could not be read (" + (text.error.empty() ? std::string("no cause given") : text.error) + ")";
        if (error != m_lastError) {
            logLines.push_back("rig.json: " + source.pathForLog + " " + error + "; the masks in use stay, it is read again at the next check");
            m_lastError = error;
        }
        return;
    }
    m_lastStamp = stamp;
    if (text.status == config::FileRead::Status::Ok && blank(text.text)) {
        if (!m_reportedEmpty) {
            logLines.push_back("rig.json: " + source.pathForLog + " is empty; ignored, the masks in use stay");
            m_reportedEmpty = true;
        }
        return;
    }
    m_reportedEmpty = false;

    const RigMaskLoad load = m_reader->load(text);
    if (!load.accepted || !load.usable) {
        const std::string error = load.error.empty() ? std::string("no usable active rig") : load.error;
        if (error != m_lastError) {
            for (const std::string& line : load.logLines) {
                logLines.push_back(line);
            }
            logLines.push_back("rig.json: change not applied (" + error + "); the masks in use stay");
            m_lastError = error;
        }
        return;
    }
    m_lastError.clear();

    std::vector<std::string> lines = load.logLines;
    const uint32_t bits = m_switchBits ? m_switchBits() : 0u;
    uint32_t hidden = 0;
    const wheel::PressedButtons lit = m_pressed ? litFor(load.masks, m_pressed()) : wheel::PressedButtons{};
    const std::vector<LayerMask> on = wantedMasks(load.masks, bits, lit, &hidden);
    if (hidden > 0) {
        lines.push_back("Rig masks: " + std::to_string(hidden) + " of " + std::to_string(load.masks.size()) + " hidden by the mask switches (" +
                        describeMaskSwitches(unpackMaskSwitches(bits)) + ")");
    }
    MaskMeshCounts counts = buildLayerMesh(on, m_limits, m_mesh, m_alphas, lines, "Rig masks now (live)", wantedOutline(load.outline, bits));
    counts.hands = wantedHands(load.hands, bits);
    counts.light = load.light;
    std::string why;
    if (!m_store.publish(m_mesh, m_alphas, counts, &why)) {
        logLines.push_back("rig.json: the new mesh could not be handed to the renderer (" + why + "); the masks in use stay");
        return;
    }
    m_allMasks = load.masks;
    noteButtons();
    m_outline = load.outline;
    m_hands = load.hands;
    m_builtSwitches = bits;
    m_builtLit = lit;
    ++m_applied;
    m_appliedLines = std::move(lines);
    if (!m_loggedAny || nowNs - m_lastLogNs >= m_logIntervalNs) {
        logApplied(logLines);
        m_loggedAny = true;
        m_lastLogNs = nowNs;
        m_pendingLog = false;
    } else {
        m_pendingLog = true;
    }
}

void RigMaskWatcher::setPeriod(uint32_t periodMs, uint32_t fastMs, std::function<bool()> wantFast, uint32_t buttonMs)
{
    m_periodMs = periodMs;
    m_fastMs = wantFast ? fastMs : 0;
    m_wantFast = std::move(wantFast);
    m_buttonMs = buttonMs;
}

uint32_t RigMaskWatcher::shortestLookMs() const
{
    uint32_t ms = m_periodMs;
    for (const uint32_t other : {m_fastMs, m_buttonMs}) {
        ms = other > 0 ? std::min(ms, other) : ms;
    }
    return ms;
}

uint32_t RigMaskWatcher::periodMs() const
{
    uint32_t ms = m_periodMs;
    if (m_fastMs > 0 && m_fastMs < ms && m_wantFast()) {
        ms = m_fastMs;
    }
    if (m_buttonMs > 0 && m_buttonMs < ms && m_hasButtons) {
        ms = m_buttonMs;
    }
    return ms;
}

bool RigMaskWatcher::start(uint32_t periodMs, ClockNs clock, LogSink sink, std::string& error)
{
    stop();
    setPeriod(periodMs, 0, nullptr);
    return start(std::move(clock), std::move(sink), error);
}

bool RigMaskWatcher::start(ClockNs clock, LogSink sink, std::string& error)
{
    stop();
    if (m_periodMs == 0 || !clock) {
        error = "no period or no clock";
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(m_threadMutex);
        m_stopping = false;
    }
    try {
        m_thread = std::thread([this, clock = std::move(clock), sink = std::move(sink)]() {
            diagnostics::armCrashGuard();  // a fault on this thread is reported too
            using Steady = std::chrono::steady_clock;
            using Ms = std::chrono::milliseconds;
            const Ms look(shortestLookMs());
            Steady::time_point last = Steady::now();
            std::vector<std::string> lines;
            std::unique_lock<std::mutex> lock(m_threadMutex);
            while (!m_stopping) {
                // In pieces of at most `look`, so a menu that opens shortens the wait under way.
                const Steady::duration left = last + Ms(periodMs()) - Steady::now();
                if (left > Steady::duration::zero()) {
                    m_wake.wait_for(lock, std::min<Steady::duration>(left, look), [this]() { return m_stopping; });
                    continue;
                }
                lock.unlock();
                try {
                    lines.clear();
                    poll(clock(), lines);
                    for (const std::string& line : lines) {
                        if (sink) {
                            sink(line);
                        }
                    }
                } catch (...) {
                    // A failed check (out of memory, say) leaves the masks as they are; the next one tries again.
                }
                last = Steady::now();
                lock.lock();
            }
        });
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    return true;
}

void RigMaskWatcher::stop() noexcept
{
    try {
        {
            std::lock_guard<std::mutex> lock(m_threadMutex);
            m_stopping = true;
        }
        m_wake.notify_all();
        if (m_thread.joinable()) {
            m_thread.join();
        }
    } catch (...) {
        // join can only fail on a thread that isn't joinable or is this one; neither happens here.
    }
}

uint64_t RigMaskWatcher::appliedChanges() const
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    return m_applied;
}

uint64_t RigMaskWatcher::switchChanges() const
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    return m_switchChanges;
}

uint64_t RigMaskWatcher::lightChanges() const
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    return m_lightChanges;
}

uint64_t RigMaskWatcher::checks() const
{
    std::lock_guard<std::mutex> lock(m_pollMutex);
    return m_checks;
}
}  // namespace srxr
