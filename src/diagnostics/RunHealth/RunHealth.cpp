#include "RunHealth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace srxr::diagnostics
{
namespace
{
std::string fixed(double value, int decimals)
{
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    std::string out = text;
    std::replace(out.begin(), out.end(), ',', '.');  // in a game, the locale may have a decimal comma
    return out;
}

const char* verdictText(Verdict verdict)
{
    switch (verdict) {
    case Verdict::Pass:
        return "PASS";
    case Verdict::Fail:
        return "FAIL";
    case Verdict::NotApplicable:
        break;
    }
    return "n/a";
}

std::string orNa(const std::optional<double>& value, int decimals) { return value ? fixed(*value, decimals) : "n/a"; }
std::string orNa(const std::optional<uint64_t>& value) { return value ? std::to_string(*value) : "n/a"; }
std::string orNa(const std::optional<bool>& value) { return value ? (*value ? "yes" : "no") : "n/a"; }
std::string orNa(const std::string& value) { return value.empty() ? "n/a" : value; }

void appendText(std::string& out, const std::string& text, const char* emptyNote)
{
    if (text.empty()) {
        out += emptyNote;
        out += '\n';
        return;
    }
    out += text;
    if (out.back() != '\n') {
        out += '\n';
    }
}
}  // namespace

RunHealth evaluateRunHealth(const LayerSession& session, const RunHealthInput& input)
{
    RunHealth h;
    h.input = input;
    h.layerLoaded = session.startSeen;
    if (h.layerLoaded) {
        h.durationS = session.lastTimeS;
    }

    if (!h.layerLoaded) {
        h.state = "off";
    } else if (session.hooksLineSeen && session.endFrameHooked && !session.windows.empty()) {
        h.state = "passthrough";
        for (const LayerWindow& window : session.windows) {
            if (window.maskedFrames > 0) {
                h.state = "masking";
            }
        }
    } else {
        h.state = "loaded";
    }
    if (!session.mode.empty()) {
        h.mode = session.mode;
    }
    h.framesSeen = session.framesSeen;
    h.passthroughFallbacks = session.passthroughFallbacks;

    // Each exception has its own line only the first time per entry point, and every
    // exception is in the summary line's running total. The larger of the two is the
    // count; adding them would count the first ones twice. The total is the layer
    // process's, so it may include exceptions from an earlier instance in the same
    // process: conservative.
    uint64_t errors = session.exceptionLines.size();
    if (!session.windows.empty()) {
        errors = (std::max)(errors, session.windows.back().exceptionsTotal);
    }
    h.errors = errors;
    if (h.layerLoaded) {
        h.cleanShutdown = session.instanceDestroyedSeen && session.instanceDestroyedOk;
    }

    const RunTotals totals = runTotals(session, input.warmupS);
    judgeRunHealth(h, totals);
    if (h.layerLoaded && !session.instanceDestroyedSeen) {
        for (std::string& reason : h.failReasons) {
            if (reason.rfind("clean_shutdown=no", 0) == 0) {
                reason = "clean_shutdown=no: no \"OpenXR instance destroyed\" line";
            }
        }
    }
    return h;
}

void Trend::add(double timeS, double value)
{
    firstS = count == 0 ? timeS : firstS;
    lastS = timeS;
    ++count;
    const double t = timeS - firstS;
    sumS += t;
    sumSs += t * t;
    sum += value;
    sumProduct += t * value;
}

std::optional<double> Trend::mean() const { return count > 0 ? std::optional<double>(sum / static_cast<double>(count)) : std::nullopt; }

std::optional<double> Trend::perHour() const
{
    const double n = static_cast<double>(count), spread = n * sumSs - sumS * sumS;
    if (lastS - firstS < 60.0 || spread <= 0.0) {
        return std::nullopt;
    }
    return (n * sumProduct - sumS * sum) / spread * 3600.0;
}

std::optional<double> Trend::growth() const
{
    const std::optional<double> rate = perHour();
    return rate ? std::optional<double>(*rate * (lastS - firstS) / 3600.0) : std::nullopt;
}

void RunTotals::addWindow(double hookP99Ms, const std::optional<double>& maskGpuP99Ms, uint32_t missed)
{
    ++windows;
    // The highest per-window p99, not the p99 over the whole run. It is conservative for
    // SR-07: with nearest-rank p99, at most 1% of each window's samples lie above that
    // window's p99, so at most 1% of all samples lie above the highest one, and the run's
    // p99 is never above it.
    worstHookMs = (std::max)(worstHookMs, hookP99Ms);
    if (maskGpuP99Ms) {
        worstMaskGpuMs = (std::max)(worstMaskGpuMs.value_or(0.0), *maskGpuP99Ms);
    }
    missedFrames += missed;
}

void RunTotals::addMemory(double timeS, const std::optional<double>& cpuPrivate, const std::optional<double>& gpuDedicated)
{
    if (cpuPrivate) {
        cpuPrivateMb.add(timeS, *cpuPrivate);
    }
    if (gpuDedicated) {
        gpuDedicatedMb.add(timeS, *gpuDedicated);
    }
}

RunTotals runTotals(const LayerSession& session, double warmupS)
{
    RunTotals totals;
    for (const LayerWindow& window : session.windows) {
        if (window.timeS >= warmupS) {
            totals.addWindow(window.layerPerFrame.p99Ms, window.maskGpuP99Ms, window.missedFrames);
        }
    }
    for (const LayerMemory& memory : session.memory) {
        if (memory.timeS >= warmupS) {
            totals.addMemory(memory.timeS, memory.cpuPrivateMb, memory.gpuDedicatedMb);
        }
    }
    return totals;
}

std::optional<RunHealthInput::MemoryBaseline> memoryBaseline(const RunTotals& totals)
{
    const std::optional<double> cpu = totals.cpuPrivateMb.mean(), gpu = totals.gpuDedicatedMb.mean();
    const std::optional<double> cpuGrowth = totals.cpuPrivateMb.perHour(), gpuGrowth = totals.gpuDedicatedMb.growth();
    if (!cpu || !gpu || !cpuGrowth || !gpuGrowth) {
        return std::nullopt;
    }
    return RunHealthInput::MemoryBaseline{*cpu, *gpu, *cpuGrowth, *gpuGrowth};
}

void judgeRunHealth(RunHealth& h, const RunTotals& totals)
{
    const RunHealthInput& input = h.input;
    h.failReasons.clear();
    auto fail = [&h](const std::string& reason) { h.failReasons.push_back(reason); };
    const auto judge = [&fail](bool pass, const std::string& reason) {
        if (!pass) {
            fail(reason);
        }
        return pass ? Verdict::Pass : Verdict::Fail;
    };

    h.windowsAfterWarmup = totals.windows;
    if (!h.layerLoaded) {
        fail("layer not loaded: no layer start line in the log");
    } else if (totals.windows == 0) {
        fail("no summary window after the " + fixed(input.warmupS, 1) + " s warm-up");
    }
    if (h.errors && *h.errors > 0) {
        fail("errors=" + std::to_string(*h.errors) + ": the layer caught exceptions");
    }
    if (h.crash && *h.crash) {
        fail("crash=yes");
    }
    if (h.layerLoaded && h.cleanShutdown && !*h.cleanShutdown) {
        fail("clean_shutdown=no: the runtime returned an error from xrDestroyInstance");
    }

    if (totals.windows > 0) {
        h.hookCpuMsP99 = totals.worstHookMs;
        h.hookCpuVerdict = judge(totals.worstHookMs <= input.hookBudgetMs, "hook_cpu_ms_p99 over the " + fixed(input.hookBudgetMs, 2) + " ms budget");
        if (totals.worstMaskGpuMs) {
            h.maskGpuMsP99 = totals.worstMaskGpuMs;
            h.maskGpuVerdict = judge(*totals.worstMaskGpuMs <= input.maskGpuBudgetMs, "mask_gpu_ms_p99 over budget");
        }
        h.missedFrames = totals.missedFrames;
        if (input.baselineMissedFrames) {
            h.missedFramesVerdict = judge(totals.missedFrames <= *input.baselineMissedFrames, "missed_frames above the baseline");
        }
    }

    h.cpuPrivateGrowthMbPerH = totals.cpuPrivateMb.perHour();
    h.gpuDedicatedGrowthMb = totals.gpuDedicatedMb.growth();
    if (input.baselineMemory) {
        const RunHealthInput::MemoryBaseline& base = *input.baselineMemory;
        // Whole MB: the last digits are the game's own coming and going.
        const auto within = [](double value, double budget) { return std::round(value) <= budget; };
        if (h.cpuPrivateGrowthMbPerH) {
            h.cpuPrivateGrowthVerdict = judge(within(*h.cpuPrivateGrowthMbPerH - base.cpuPrivateGrowthMbPerH, input.cpuPrivateGrowthBudgetMbPerH),
                "cpu_private_growth_mb_per_h over budget, against the baseline");
        }
        if (h.gpuDedicatedGrowthMb) {
            h.gpuDedicatedGrowthVerdict = judge(within(*h.gpuDedicatedGrowthMb - base.gpuDedicatedGrowthMb, input.gpuDedicatedGrowthBudgetMb),
                "gpu_dedicated_growth_mb over budget, against the baseline");
        }
        if (const std::optional<double> mean = totals.cpuPrivateMb.mean()) {
            h.cpuPrivateAddedMb = *mean - base.cpuPrivateMb;
            h.cpuPrivateAddedVerdict = judge(within(*h.cpuPrivateAddedMb, input.cpuPrivateAddedBudgetMb), "cpu_private_added_mb over budget");
        }
        if (const std::optional<double> mean = totals.gpuDedicatedMb.mean()) {
            h.gpuDedicatedAddedMb = *mean - base.gpuDedicatedMb;
            h.gpuDedicatedAddedVerdict = judge(within(*h.gpuDedicatedAddedMb, input.gpuDedicatedAddedBudgetMb), "gpu_dedicated_added_mb over budget");
        }
    }
    if (totals.csvRows > 0) {
        h.csvRows = totals.csvRows;
        h.csvGaps = totals.csvGaps;
        h.csvVerdict = judge(totals.csvGaps == 0, "the CSV misses " + std::to_string(totals.csvGaps) + " rows");
    }
    h.result = h.failReasons.empty() ? Verdict::Pass : Verdict::Fail;
}

std::string formatRunHealth(const RunHealth& h)
{
    const RunHealthInput& in = h.input;
    const std::optional<double> duration = h.durationS ? std::optional<double>(std::round(*h.durationS)) : std::nullopt;
    std::string out;
    out += "=== SimRacingXR run health ===\n";
    out += "commit=" + orNa(in.commit) + " branch=" + orNa(in.branch) + " date=" + orNa(in.date) + "\n";
    out += "target=" + orNa(in.target) + " varjo_base=" + orNa(in.varjoBase) + " duration_s=" + orNa(duration, 0) +
           " warmup_s=" + fixed(in.warmupS, 0) + "\n";
    out += std::string("layer_loaded=") + (h.layerLoaded ? "yes" : "no") + " state=" + orNa(h.state) + "\n";
    out += "mode=" + orNa(h.mode) + " frames_seen=" + orNa(h.framesSeen) + "\n";
    out += "errors=" + orNa(h.errors) + " passthrough_fallbacks=" + orNa(h.passthroughFallbacks) + " crash=" + orNa(h.crash) +
           " clean_shutdown=" + orNa(h.cleanShutdown) + "\n";
    out += "hook_cpu_ms_p99=" + orNa(h.hookCpuMsP99, 4) + " budget=" + fixed(in.hookBudgetMs, 2) + " " + verdictText(h.hookCpuVerdict) + "\n";
    out += "mask_gpu_ms_p99=" + orNa(h.maskGpuMsP99, 4) + " budget=" + fixed(in.maskGpuBudgetMs, 2) + " " + verdictText(h.maskGpuVerdict) + "\n";
    out += "missed_frames=" + orNa(h.missedFrames) + " baseline=" + orNa(in.baselineMissedFrames) + " " + verdictText(h.missedFramesVerdict) + "\n";
    out += "cpu_private_growth_mb_per_h=" + orNa(h.cpuPrivateGrowthMbPerH, 1) + " budget=" + fixed(in.cpuPrivateGrowthBudgetMbPerH, 0) + " " +
           verdictText(h.cpuPrivateGrowthVerdict) + "\n";
    out += "gpu_dedicated_growth_mb=" + orNa(h.gpuDedicatedGrowthMb, 0) + " budget=" + fixed(in.gpuDedicatedGrowthBudgetMb, 0) + " " +
           verdictText(h.gpuDedicatedGrowthVerdict) + "\n";
    out += "cpu_private_added_mb=" + orNa(h.cpuPrivateAddedMb, 0) + " budget=" + fixed(in.cpuPrivateAddedBudgetMb, 0) + " " +
           verdictText(h.cpuPrivateAddedVerdict) + "\n";
    out += "gpu_dedicated_added_mb=" + orNa(h.gpuDedicatedAddedMb, 0) + " budget=" + fixed(in.gpuDedicatedAddedBudgetMb, 0) + " " +
           verdictText(h.gpuDedicatedAddedVerdict) + "\n";
    out += "csv_rows=" + orNa(h.csvRows) + " expected=" + orNa(h.csvRows ? std::optional<uint64_t>(*h.csvRows + h.csvGaps.value_or(0)) : std::nullopt) +
           " gaps=" + orNa(h.csvGaps) + " " + verdictText(h.csvVerdict) + "\n";
    out += "openxr_validation_errors=" + orNa(h.openxrValidationErrors) + "\n";
    out += std::string("result=") + (h.result == Verdict::Pass ? "PASS" : "FAIL") + "\n";
    return out;
}

std::string formatRunLog(const std::vector<std::string>& headerLines, const std::string& benchConsoleText, const std::string& layerLogText,
    const RunHealth& health)
{
    std::string out;
    for (const std::string& line : headerLines) {
        out += line;
        out += '\n';
    }
    out += "\n--- Bench console ---\n";
    appendText(out, benchConsoleText, "(none)");
    out += "\n--- Layer log ---\n";
    appendText(out, layerLogText, "(none)");
    out += '\n';
    out += formatRunHealth(health);
    return out;
}
}  // namespace srxr::diagnostics
