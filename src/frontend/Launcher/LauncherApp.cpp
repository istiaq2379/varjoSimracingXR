// LauncherApp: the one window of SimRacingXR_Launcher (Windows only).
#include "LauncherApp.h"

#include "ButtonInputsWin.h"
#include "WheelDeviceWin.h"
#include "WheelShareWin.h"
#include "WinUtil.h"

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>

#ifndef SRXR_LAUNCHER_VERSION
#define SRXR_LAUNCHER_VERSION "0.0.0"
#endif
#ifndef SRXR_BUILD_COMMIT
#define SRXR_BUILD_COMMIT "local"
#endif
#ifndef SRXR_BUILD_BRANCH
#define SRXR_BUILD_BRANCH "local"
#endif

namespace srxr::frontend {

namespace {

namespace dg = srxr::diagnostics;

const ImVec4 kGreen(0.25f, 0.78f, 0.35f, 1.0f);
const ImVec4 kAmber(0.96f, 0.70f, 0.12f, 1.0f);
const ImVec4 kRed(0.92f, 0.28f, 0.24f, 1.0f);
const ImVec4 kGrey(0.62f, 0.62f, 0.62f, 1.0f);

ImVec4 levelColor(dg::StatusLevel level)
{
    switch (level) {
    case dg::StatusLevel::Green:
        return kGreen;
    case dg::StatusLevel::Amber:
        return kAmber;
    case dg::StatusLevel::Red:
        return kRed;
    }
    return kAmber;
}

// A filled dot the height of a text line, then the cursor stays on the same line.
void dot(const ImVec4& color, float scale = 1.0f)
{
    const float h = ImGui::GetTextLineHeight();
    const float r = h * 0.32f * scale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r + 1.0f, p.y + h * 0.5f), r, ImGui::GetColorU32(color));
    ImGui::Dummy(ImVec2(2.0f * r + 4.0f, h));
    ImGui::SameLine();
}

void wrappedColored(const ImVec4& color, const std::string& text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

void wrapped(const std::string& text)
{
    ImGui::TextWrapped("%s", text.c_str());
}

// A read-only box with the last lines of a log, kept scrolled to the end.
void logBox(const char* id, const std::string& text, bool exists, const std::filesystem::path& file)
{
    ImGui::TextUnformatted(id);
    ImGui::SameLine();
    ImGui::TextColored(kGrey, "%s", pathToUtf8(file).c_str());
    const float height = ImGui::GetTextLineHeightWithSpacing() * 10.0f;
    if (ImGui::BeginChild(id, ImVec2(0.0f, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        if (!exists) {
            ImGui::TextColored(kGrey, "(no file yet)");
        } else if (text.empty()) {
            ImGui::TextColored(kGrey, "(empty)");
        } else {
            ImGui::TextUnformatted(text.c_str(), text.c_str() + text.size());
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
}

// How long a mask-switches.cfg that has just gone gets to come back: an editor may be
// replacing it. Fixed mechanics, not a setting; it runs on the UI thread, so it is short.
constexpr unsigned int kMaskFileRecheckMs = 20;

std::int64_t steadyMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string localTimeText(std::time_t time)
{
    std::tm local{};
    char text[16] = {};
    if (localtime_s(&local, &time) != 0 || std::strftime(text, sizeof(text), "%H:%M:%S", &local) == 0) {
        return "unknown time";
    }
    return text;
}

bool writeFile(const std::filesystem::path& file, const std::string& text)
{
    std::ofstream out(file, std::ios::out | std::ios::trunc | std::ios::binary);
    out << text;
    out.close();
    return static_cast<bool>(out);
}

}  // namespace

BuildIdentity buildIdentity()
{
    return {SRXR_LAUNCHER_VERSION, SRXR_BUILD_COMMIT, SRXR_BUILD_BRANCH};
}

LauncherApp::LauncherApp(void* hwnd, LauncherPaths paths)
    : hwnd_(hwnd),
      paths_(paths),
      build_(buildIdentity()),
      manifestText_(pathToUtf8(paths.layerManifest)),
      benchExeText_(pathToUtf8(paths.benchExe)),
      worker_(StatusInputs{paths.layerManifest, paths.benchConsoleLog, paths.layerLog}),
      // One byte more than the limit, so a file that is too large is seen as such.
      maskStore_(maskswitch::switchesFilePath(win::dataRoot()), fileStateStd,
                 [](const std::filesystem::path& file) { return readTextFileUpTo(file, maskswitch::kMaxBytes + 1); },
                 win::replaceFile, [] { win::pauseMs(kMaskFileRecheckMs); }),
      layerState_(menu::layerStatePath(win::dataRoot()), readWholeFile,
                  [](std::uint32_t processId) { return !win::processExeName(processId).empty(); })
{
    applyPaths();

    const std::filesystem::path root = win::dataRoot();
    testMaskConfig_ = testmask::loadPanelConfig(root, paths_.launcherDir, isFileStd, readTextFileStd);
    testMaskFile_ = testmask::testMaskFilePath(root);
    if (testMaskConfig_.ok) {
        testMaskThrottle_.setInterval(testMaskConfig_.config.writeIntervalMs);
        readTestMaskFile();
    }

    // Masks (rig.json): the folder the layer reads (no temp fallback, unlike test-mask.cfg).
    rigLimits_ = rigmask::embeddedRigLimits();
    if (rigLimits_.ok) {
        rigPanel_ = rigmask::loadRigPanelConfig(root, paths_.launcherDir, isFileStd, readTextFileStd,
                                                rigLimits_.limits);
    }
    rigFolder_ = config::resolveConfigFolderFromSystem();
    if (rigLimits_.ok && rigPanel_.ok && rigFolder_.ok) {
        rigStore_.emplace(config::configFile(rigFolder_, config::kRigFileName), rigLimits_.limits, rigPanel_.config.writeIntervalMs,
                          win::replaceFile);
        reloadRigFile();
    }

    if (rigFolder_.ok) {
        pipeline_ = config::loadPipeline(rigFolder_.path);
        wheelStore_.emplace(rigFolder_.path, win::replaceFile);
        updateWheel();
    }

    if (rigFolder_.ok) {
        settings_.emplace(rigFolder_.path, win::replaceFile);
    }
    picturePanel_ = std::make_unique<picture::PicturePanel>(
        hwnd_, root, paths_.launcherDir, [this](detection::PartKind kind, double widthM, double heightM, std::string& error) {
            return useSizeFromPicture(kind, widthM, heightM, error);
        });

    recenterFile_ = recenter::requestFilePath(root);
    recenterConfig_ = recenter::loadRecenterConfig(root, paths_.launcherDir, isFileStd, readTextFileStd);
    if (!recenterConfig_.ok) {
        recenterHotkeyError_ = "No recenter hotkey: " + recenterConfig_.error;
    } else {
        std::string error;
        recenterHotkeyActive_ = win::registerHotkey(hwnd_, kRecenterHotkeyId, recenterConfig_.hotkey, error);
        if (!recenterHotkeyActive_) {
            recenterHotkeyError_ = "Can't use the recenter hotkey " + recenter::toString(recenterConfig_.hotkey) + ": " + error +
                                   ". Change recenter.hotkey in " + pathToUtf8(recenterConfig_.source) +
                                   " and start the launcher again.";
        }
    }

    maskStore_.refresh();  // what it finds wrong is shown; no file is created
    registerMaskHotkeys(root);
}

LauncherApp::~LauncherApp()
{
    releaseHotkeys();
    wheel_.reset();
    menu_.reset();
    if (rigStore_) {
        rigStore_->flush();
    }
}

// One by one: a key that can't be used turns off only itself.
void LauncherApp::registerMaskHotkeys(const std::filesystem::path& dataRoot)
{
    maskHotkeys_ = maskswitch::loadMaskHotkeys(dataRoot, paths_.launcherDir, isFileStd, readTextFileStd);
    maskswitch::refuseRepeatedHotkeys(maskHotkeys_, recenterConfig_.ok ? std::optional(recenterConfig_.hotkey) : std::nullopt);
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        maskswitch::GroupHotkey& key = maskHotkeys_[group];
        if (!key.hotkey) {
            continue;
        }
        std::string error;
        bool& active = maskHotkeyActive_[static_cast<std::size_t>(group)];
        active = win::registerHotkey(hwnd_, maskHotkeyId(group), *key.hotkey, error);
        if (!active) {
            key.error = "can't use " + recenter::toString(*key.hotkey) + ": " + error + ". Set another one as " +
                        maskswitch::kHotkeysSection + "." + maskswitch::hotkeyField(group) +
                        " in launcher.json and start the launcher again.";
        }
    }
}

void LauncherApp::applyPaths()
{
    paths_.layerManifest = utf8ToPath(manifestText_);
    paths_.benchExe = utf8ToPath(benchExeText_);
    std::error_code ec;
    benchExeFound_ = std::filesystem::is_regular_file(paths_.benchExe, ec);
    worker_.setInputs(StatusInputs{paths_.layerManifest, paths_.benchConsoleLog, paths_.layerLog});
}

void LauncherApp::draw()
{
    rigDragging_ = false;  // drawRigMasks says so again
    bench_.poll();
    const std::shared_ptr<const StatusSnapshot> snapshot = worker_.snapshot();
    const StatusSnapshot& s = *snapshot;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("SimRacingXR Launcher", nullptr, flags);

    if (menu::centreNeeded(layerState_.state())) {  // first, so it can't be missed
        if (headlineFont_) {
            ImGui::PushFont(headlineFont_);
        }
        wrappedColored(kAmber, menu::centreText(layerState_.state(), activeRecenterKey()));
        if (headlineFont_) {
            ImGui::PopFont();
        }
    } else if (menu::maskingOff(layerState_.state())) {
        wrappedColored(kAmber, menu::centreText(layerState_.state(), activeRecenterKey()));
    }
    if (menu_ && menu::menuOff(layerState_.state())) {
        wrappedColored(kAmber, menu::menuOffText(layerState_.state()));
    }
    drawSetup();
    drawStatus(s);
    drawRegistration(s);
    drawBench(s);
    drawRecenter();
    drawMasks();
    drawTestMask();
    drawRigMasks();
    drawWheel();
    drawGames();
    drawButtons();
    picturePanel_->draw();
    drawHeadsetMenu();
    drawSettings();
    drawRunLog(s);

    ImGui::Separator();
    ImGui::TextColored(kGrey, "SimRacingXR Launcher %s | commit %s | branch %s | %s", build_.version.c_str(),
                       build_.commit.c_str(), build_.branch.c_str(), pathToUtf8(paths_.launcherDir).c_str());
    ImGui::End();
}

// ---- 1. Status ----------------------------------------------------------------

void LauncherApp::drawStatus(const StatusSnapshot& s)
{
    if (!ImGui::CollapsingHeader("Status", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!s.valid) {
        ImGui::TextColored(kGrey, "Checking the system...");
        return;
    }
    const Headline varjo = varjoHeadline(s.status);
    const Headline app = applicationHeadline(s.status);
    for (const Headline* h : {&varjo, &app}) {
        if (headlineFont_) {
            ImGui::PushFont(headlineFont_);
        }
        dot(levelColor(h->level));
        ImGui::TextColored(levelColor(h->level), "%s", h->text.c_str());
        if (headlineFont_) {
            ImGui::PopFont();
        }
        ImGui::Indent();
        ImGui::PushStyleColor(ImGuiCol_Text, kGrey);
        wrapped(h->detail);
        ImGui::PopStyleColor();
        ImGui::Unindent();
    }
    ImGui::Spacing();

    for (const dg::StatusLine& line : s.status.lines()) {
        dot(levelColor(line.level));
        ImGui::Text("%s: %s.", line.name.c_str(), line.state.c_str());
        ImGui::SameLine();
        wrapped(line.sentence);
    }
    ImGui::Text("Varjo Base version: %s (%s)", s.status.varjoBaseVersion.c_str(),
                s.varjoBaseVersionSource.empty() ? "no source found" : s.varjoBaseVersionSource.c_str());
    if (s.status.layerActivity && s.status.layer.state == "Active") {
        const dg::LayerActivity& a = *s.status.layerActivity;
        ImGui::Text("Layer timing: %.1f fps, wait p99 %.2f ms, layer p99 %.3f ms, missed %u", a.fps, a.waitP99Ms, a.layerP99Ms,
                    a.missedFrames);
    }
    ImGui::TextColored(kGrey, "Checked every second without opening an OpenXR session (last check took %.0f ms).", s.queryMs);
}

// ---- 2. Layer registration -------------------------------------------------------

void LauncherApp::drawRegistration(const StatusSnapshot& s)
{
    if (!ImGui::CollapsingHeader("Layer registration", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::SetNextItemWidth(-160.0f);
    ImGui::InputText("Layer manifest", &manifestText_);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        applyPaths();
    }
    if (!s.valid) {
        return;
    }
    const openxr::RegistrationState state = s.registration.state;
    const ImVec4 stateColor = state == openxr::RegistrationState::RegisteredHere ? kGreen
                              : state == openxr::RegistrationState::NotRegistered ? kRed
                                                                                   : kAmber;
    dot(stateColor);
    ImGui::Text("State: %s (HKCU implicit API layers)", openxr::toString(state));
    if (state == openxr::RegistrationState::RegisteredHere || state == openxr::RegistrationState::RegisteredDisabled) {
        ImGui::Text("Registered manifest: %s", pathToUtf8(s.registeredPath).c_str());
    }
    if (!s.registration.error.empty()) {
        wrappedColored(kRed, s.registration.error);
    }
    if (!s.registration.otherSimRacingXREntries.empty()) {
        ImGui::TextColored(kAmber, "Other SimRacingXR entries:");
        for (const std::filesystem::path& other : s.registration.otherSimRacingXREntries) {
            ImGui::BulletText("%s", pathToUtf8(other).c_str());
        }
    }
    if (s.manifest.valid) {
        ImGui::TextColored(kGrey, "Layer %s %s; enable %s; disable %s", s.manifest.name.c_str(),
                           s.manifest.implementationVersion.c_str(),
                           s.manifest.enableEnvironment.empty() ? "(none)" : s.manifest.enableEnvironment.c_str(),
                           s.manifest.disableEnvironment.c_str());
    }
    for (const std::string& w : s.manifestWarnings) {
        wrappedColored(kAmber, w);
    }
    for (const std::string& w : s.environmentWarnings) {
        wrappedColored(kAmber, w);
    }

    if (ImGui::Button("Register layer")) {
        registrationError_.clear();
        registrationInfo_.clear();
        openxr::WindowsRegistryStore store;
        std::string error;
        if (openxr::registerLayer(store, paths_.layerManifest, error)) {
            registrationInfo_ = "Registered " + pathToUtf8(openxr::registrationPath(paths_.layerManifest)) +
                                "; other SimRacingXR entries were removed.";
        } else {
            registrationError_ = error;
        }
        worker_.refreshNow();
    }
    ImGui::SameLine();
    if (ImGui::Button("Unregister")) {
        registrationError_.clear();
        registrationInfo_.clear();
        openxr::WindowsRegistryStore store;
        std::string error;
        if (openxr::unregisterLayer(store, paths_.layerManifest, error)) {
            registrationInfo_ = "Unregistered this manifest.";
        } else {
            registrationError_ = error;
        }
        worker_.refreshNow();
    }
    if (!s.registration.otherSimRacingXREntries.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Unregister all copies")) {
            registrationError_.clear();
            registrationInfo_.clear();
            openxr::WindowsRegistryStore store;
            std::string error;
            if (openxr::unregisterLayer(store, paths_.layerManifest, error, true)) {
                registrationInfo_ = "Unregistered every SimRacingXR_Layer.json entry.";
            } else {
                registrationError_ = error;
            }
            worker_.refreshNow();
        }
    }
    if (!registrationInfo_.empty()) {
        wrappedColored(kGreen, registrationInfo_);
    }
    if (!registrationError_.empty()) {
        wrappedColored(kRed, registrationError_);
    }
}

// ---- 3. Bench -----------------------------------------------------------------

void LauncherApp::startBench(const StatusSnapshot& s, LayerMode mode)
{
    benchError_.clear();
    benchWarnings_.clear();
    benchInfo_.clear();
    if (mode == LayerMode::WithLayer && s.valid) {
        switch (s.registration.state) {
        case openxr::RegistrationState::RegisteredHere:
            break;
        case openxr::RegistrationState::RegisteredElsewhere:
            benchWarnings_.push_back("Another copy of the layer is registered, not this one: if it is enabled, the bench "
                                     "gets that copy. Press Register layer.");
            break;
        case openxr::RegistrationState::QueryFailed:
            benchWarnings_.push_back("Can't read the layer registration: " + s.registration.error);
            break;
        default:
            benchWarnings_.push_back(std::string("The layer is ") + openxr::toString(s.registration.state) +
                                     ", so the loader won't load it. Press Register layer first.");
            break;
        }
    }
    for (const std::string& w : s.environmentWarnings) {
        benchWarnings_.push_back(w);
    }
    BenchStartRequest r;
    r.benchExe = paths_.benchExe;
    r.arguments = benchArguments_;
    r.workDir = paths_.benchWorkDir;
    r.manifest = paths_.layerManifest;
    r.consoleLog = paths_.benchConsoleLog;
    r.consolePrevLog = paths_.benchConsolePrevLog;
    r.mode = mode;
    r.loaderDebug = loaderDebug_;
    std::string error;
    if (bench_.start(r, error, benchWarnings_)) {
        benchInfo_ = "Started the bench " + std::string(toString(mode)) + " (pid " + std::to_string(bench_.processId()) + ").";
        pendingRunLogWarnings_.clear();
        runLog_.reset();
    } else {
        benchError_ = error;
    }
    worker_.refreshNow();
}

void LauncherApp::drawBench(const StatusSnapshot& s)
{
    if (!ImGui::CollapsingHeader("Bench", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::SetNextItemWidth(-160.0f);
    ImGui::InputText("Bench app", &benchExeText_);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        applyPaths();
    }
    if (!benchExeFound_) {
        ImGui::TextColored(kRed, "No bench app at this path.");
    }
    ImGui::SetNextItemWidth(-160.0f);
    ImGui::InputTextWithHint("Bench arguments", "e.g. --use-hands", &benchArguments_);
    ImGui::TextColored(kGrey, "Working folder %s", pathToUtf8(paths_.benchWorkDir).c_str());

    const bool running = bench_.running();
    ImGui::BeginDisabled(running);
    if (ImGui::Button("Start with layer")) {
        startBench(s, LayerMode::WithLayer);
    }
    ImGui::SameLine();
    if (ImGui::Button("Start without layer")) {
        startBench(s, LayerMode::WithoutLayer);
    }
    ImGui::SameLine();
    ImGui::Checkbox("Loader debug log", &loaderDebug_);
    ImGui::SetItemTooltip("Sets XR_LOADER_DEBUG=info for the bench only: the OpenXR loader writes which API layers it loads, in order, into the bench console log.");
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!running);
    if (ImGui::Button("Quit bench (send Esc)")) {
        benchError_.clear();
        std::string error;
        if (!bench_.sendEscape(error)) {
            benchError_ = error;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Force stop (no clean shutdown)")) {
        benchError_.clear();
        std::string error;
        if (!bench_.forceStop(error)) {
            benchError_ = error;
        }
    }
    // The bench owns the mask state; it prints the result to its log, shown below.
    struct MaskButton {
        const char* label;
        char key;
        const char* tooltip;
    };
    static constexpr MaskButton kMaskButtons[] = {
        {"All masks (M)", 'm', "Switches between see-through masks and solid shapes."},
        {"Cabin (1)", '1', "Switches the cabin mask on or off. The bench log below shows the result."},
        {"Wheel (2)", '2', "Switches the wheel mask on or off. The bench log below shows the result."},
        {"Button box (3)", '3', "Switches the button box mask on or off. The bench log below shows the result."},
    };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Masks:");
    for (const MaskButton& b : kMaskButtons) {
        ImGui::SameLine();
        if (ImGui::Button(b.label)) {
            benchError_.clear();
            std::string error;
            if (!bench_.sendKey(b.key, error)) {
                benchError_ = error;
            }
        }
        ImGui::SetItemTooltip("%s", b.tooltip);
    }
    ImGui::EndDisabled();
    ImGui::TextColored(kGrey, "Quit the bench with Esc in its console window for a clean run.");

    if (running) {
        dot(kGreen);
        ImGui::Text("The launcher's bench runs %s (pid %lu).", bench_.lastStartMode() ? toString(*bench_.lastStartMode()) : "",
                    bench_.processId());
    } else if (!bench_.lastExit().empty()) {
        dot(kGrey);
        ImGui::Text("The bench ended: %s.", bench_.lastExit().c_str());
    }
    if (!benchInfo_.empty() && running) {
        wrappedColored(kGreen, benchInfo_);
    }
    for (const std::string& w : benchWarnings_) {
        wrappedColored(kAmber, w);
    }
    if (!benchError_.empty()) {
        wrappedColored(kRed, benchError_);
    }

    logBox("Bench console", s.benchConsoleTail, s.benchConsoleExists, paths_.benchConsoleLog);
    logBox("Layer log", s.layerLogTail, s.layerLogExists, paths_.layerLog);
}

// ---- 4. Recenter ----------------------------------------------------------------
//
// SimRacingXR's own recenter, separate from the game's. The launcher only sends requests:
// recenter.request for the layer, and the recentre key for a bench it started. It can't
// see whether either was applied.

bool LauncherApp::onHotkey(int id)
{
    if (menu::HeadsetMenuWin::isMenuHotkey(id)) {
        if (menu_) {
            if (!menu_->isOpen()) {
                readLayerState();    // whether this game can show the menu
                refreshMenuFiles();  // the first picture shows what the files hold
            }
            menu_->onHotkey(id);
        }
        return true;
    }
    switch (id) {
    case kRecenterHotkeyId:
        requestRecenter();
        return true;
    default:
        break;
    }
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        if (id == maskHotkeyId(group)) {
            toggleMaskGroup(group);
            return true;
        }
    }
    return false;
}

void LauncherApp::requestRecenter()
{
    constexpr char kBenchRecentreKey = 'c';  // the bench's own key (varjo-openxr/simracingxr/main.cpp)

    const std::time_t now = std::time(nullptr);
    const std::string at = localTimeText(now);
    ++recenterCounter_;
    recenterWriteError_.clear();
    recenterBenchError_.clear();
    std::string sentTo;

    // The layer. A failed write is not tried again later: a recenter long after the key
    // press would surprise.
    std::string error;
    if (recenterFile_.empty()) {
        recenterWriteError_ = "Recenter request at " + at + " not written for the layer: LOCALAPPDATA and the temp folder are both unset.";
    } else if (!writeFileAtomic(recenterFile_, recenter::requestText(now, recenterCounter_), win::replaceFile, error)) {
        recenterWriteError_ = "Recenter request at " + at + " not written for the layer (" + pathToUtf8(recenterFile_) + "): " +
                              error + ". Try again.";
    } else {
        sentTo = "request file written for the layer";
    }

    // The bench, when this launcher started one and it still runs.
    bench_.poll();
    if (bench_.running()) {
        std::string benchError;
        if (!bench_.sendKey(kBenchRecentreKey, benchError)) {
            recenterBenchError_ = "Recenter request at " + at + " not sent to the bench: " + benchError;
        } else {
            sentTo += std::string(sentTo.empty() ? "" : "; ") + "C sent to the bench (the bench console shows the result)";
        }
    }
    if (!sentTo.empty()) {
        recenterInfo_ = "Last request at " + at + ": " + sentTo + ".";
    }
}

void LauncherApp::releaseHotkeys()
{
    buttons_.reset();  // no press is taken without the window
    if (menu_) {
        menu_->release();
    }
    if (recenterHotkeyActive_) {
        win::unregisterHotkey(hwnd_, kRecenterHotkeyId);
        recenterHotkeyActive_ = false;
    }
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        bool& active = maskHotkeyActive_[static_cast<std::size_t>(group)];
        if (active) {
            win::unregisterHotkey(hwnd_, maskHotkeyId(group));
            active = false;
        }
    }
}

void LauncherApp::drawRecenter()
{
    if (!ImGui::CollapsingHeader("Recenter", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (ImGui::Button("Recenter now")) {
        requestRecenter();
    }
    if (recenterHotkeyActive_) {
        ImGui::SameLine();
        ImGui::Text("Hotkey: %s", recenter::toString(recenterConfig_.hotkey).c_str());
    } else if (!recenterHotkeyError_.empty()) {
        wrappedColored(kRed, recenterHotkeyError_);
        for (const std::string& note : recenterConfig_.notes) {
            wrappedColored(kGrey, note);
        }
    }
    wrapped(menu::centreText(layerState_.state(), activeRecenterKey()));
    if (!recenterInfo_.empty()) {
        wrapped(recenterInfo_);
    }
    if (!recenterWriteError_.empty()) {
        wrappedColored(kRed, recenterWriteError_);
    }
    if (!recenterBenchError_.empty()) {
        wrappedColored(kRed, recenterBenchError_);
    }
    wrappedColored(kGrey, "The launcher must stay open (minimised is fine). In a bench started from this launcher: look straight "
                          "ahead, and the rig moves to your head. In a game with mode mask on (Layer mode below), "
                          "the masks of rig.json move in front of you.");
}

// ---- 5. Masks in games -----------------------------------------------------------
//
// The switches the game layer reads from mask-switches.cfg. The bench doesn't take its
// masks from that file: it has its own on/off state, switched by its keys 1, 2 and 3.

void LauncherApp::toggleMaskGroup(maskswitch::MaskGroup group)
{
    switchMaskGroup(group, std::nullopt);
}

void LauncherApp::switchMaskGroup(maskswitch::MaskGroup group, std::optional<bool> on)
{
    const std::string name = maskswitch::displayName(group);
    const std::string at = localTimeText(std::time(nullptr));
    maskInfo_.clear();
    maskWriteError_.clear();
    maskBenchError_.clear();

    std::string error;
    bool changed = true;
    if (on ? maskStore_.set(group, *on, changed, error) : maskStore_.toggle(group, error)) {
        maskInfo_ = name + " switched " + (maskswitch::isOn(maskStore_.switches(), group) ? "on" : "off") + " for games at " + at + ".";
    } else {
        maskWriteError_ = name + " not switched for games at " + at + ". " + pathToUtf8(maskStore_.file()) + ": " + error + ".";
    }

    // The bench, when this launcher started one and it still runs: its own key for this mask.
    if (on && !changed) {
        return;
    }
    bench_.poll();
    if (bench_.running()) {
        const char key = static_cast<char>('1' + static_cast<int>(group));
        std::string benchError;
        if (bench_.sendKey(key, benchError)) {
            maskInfo_ += std::string(maskInfo_.empty() ? "" : " ") + "Key " + key + " sent to the bench at " + at +
                         ": it switches its own mask (the bench console shows the result).";
        } else {
            maskBenchError_ = name + ": key " + key + " not sent to the bench at " + at + ": " + benchError;
        }
    }
}

void LauncherApp::switchHands(bool on)
{
    const std::string at = localTimeText(std::time(nullptr));
    maskInfo_.clear();
    maskWriteError_.clear();
    maskBenchError_.clear();
    std::string error;
    bool changed = false;
    if (maskStore_.setHands(on, changed, error)) {
        maskInfo_ = std::string("Hands switched ") + (on ? "on" : "off") + " for games at " + at + ".";
    } else {
        maskWriteError_ = "Hands not switched for games at " + at + ". " + pathToUtf8(maskStore_.file()) + ": " + error + ".";
    }
}

void LauncherApp::switchOutlines(bool on)
{
    const std::string at = localTimeText(std::time(nullptr));
    maskInfo_.clear();
    maskWriteError_.clear();
    maskBenchError_.clear();
    std::string error;
    bool changed = false;
    if (maskStore_.setOutline(on, changed, error)) {
        maskInfo_ = std::string("Outlines switched ") + (on ? "on" : "off") + " for games at " + at + ".";
    } else {
        maskWriteError_ = "Outlines not switched for games at " + at + ". " + pathToUtf8(maskStore_.file()) + ": " + error + ".";
    }
}

void LauncherApp::drawMasks()
{
    if (!ImGui::CollapsingHeader("Masks in games", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    // A change made by hand shows up here too.
    constexpr double kRefreshPeriodS = 1.0;
    if (ImGui::GetTime() >= maskRefreshS_) {
        maskRefreshS_ = ImGui::GetTime() + kRefreshPeriodS;
        maskStore_.refresh();
    }

    const bool known = maskStore_.known();
    if (!known) {
        wrappedColored(kRed, "Which masks are on in games is unknown: " + pathToUtf8(maskStore_.file()) +
                                 " can't be used. Fix or delete it; the switches work again then.");
    }
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        const maskswitch::GroupHotkey& key = maskHotkeys_[group];
        bool on = known && maskswitch::isOn(maskStore_.switches(), group);
        const std::string label = std::string(maskswitch::displayName(group)) + (known ? "" : " (unknown)");
        ImGui::BeginDisabled(!known);
        const bool clicked = ImGui::Checkbox(label.c_str(), &on);
        ImGui::EndDisabled();
        if (clicked) {
            toggleMaskGroup(group);  // the next frame shows what the file holds then
        }
        ImGui::SameLine();
        if (maskHotkeyActive_[static_cast<std::size_t>(group)]) {
            ImGui::Text("Hotkey: %s", recenter::toString(*key.hotkey).c_str());
        } else {
            wrappedColored(kRed, "No hotkey" + (key.error.empty() ? std::string() : ": " + key.error));
        }
    }
    bool hands = known && maskStore_.switches().hands;
    ImGui::BeginDisabled(!known);
    const bool handsClicked = ImGui::Checkbox(known ? "Show my hands" : "Show my hands (unknown)", &hands);
    ImGui::EndDisabled();
    if (handsClicked) {
        switchHands(hands);
    }
    ImGui::SameLine();
    wrappedColored(kGrey, "Your hands show wherever they are. While the headset doesn't see one, a wider ring shows around the wheel.");
    bool outlines = known && maskStore_.switches().outline;
    ImGui::BeginDisabled(!known);
    const bool outlinesClicked = ImGui::Checkbox(known ? "Show outlines" : "Show outlines (unknown)", &outlines);
    ImGui::EndDisabled();
    if (outlinesClicked) {
        switchOutlines(outlines);
    }
    ImGui::SameLine();
    wrappedColored(kGrey, "A coloured line around each mask, to check that it fits. Masks have no soft edge meanwhile.");
    for (const std::string& problem : maskHotkeys_.problems) {
        wrappedColored(kRed, "Mask hotkeys: " + problem);
    }
    for (const std::string& problem : maskStore_.problems()) {
        wrappedColored(kAmber, pathToUtf8(maskStore_.file()) + ": " + problem);
    }
    if (!maskInfo_.empty()) {
        wrapped(maskInfo_);
    }
    if (!maskWriteError_.empty()) {
        wrappedColored(kRed, maskWriteError_);
    }
    if (!maskBenchError_.empty()) {
        wrappedColored(kRed, maskBenchError_);
    }
    wrappedColored(kGrey, "The launcher must stay open (minimised is fine). In a game with mode mask on, a switch hides or shows the rig.json masks "
                          "of its group within about a quarter of a second (never the test box). A bench started from this launcher gets the key too, but "
                          "keeps its own on/off state, so it may not match the boxes.");
}

// ---- 6. Layer mode (test-mask.cfg, M3) -----------------------------------------------
//
// Writes the layer's test-mask.cfg (TestMaskFile.h). Since M4 the panel shows only the
// mode key (needs a game restart): the layer ignores the box_* keys while rig.json holds
// the masks, so their sliders are gone. The box values read from the file are written
// back unchanged.

void LauncherApp::readTestMaskFile()
{
    const testmask::LoadResult r =
        testmask::loadTestMaskFile(testMaskFile_, testMaskConfig_.config.defaults, testMaskConfig_.config.maxBoxSizeM);
    testMaskFileExists_ = r.exists;
    testMaskReadError_ = r.ok ? std::string() : (r.error.empty() ? std::string("unknown error") : r.error);
    testMaskReadWarnings_ = r.warnings;
    testMask_ = testmask::PanelState::fromValues(r.values);
    testMaskThrottle_.discard();
    testMaskWriteError_.clear();
    testMaskInfo_.clear();
}

bool LauncherApp::writeTestMaskFile()
{
    const testmask::WriteResult r = testmask::writeTestMaskFile(testMaskFile_, testMask_.toValues(), win::replaceFile,
                                                                testMaskConfig_.config.maxBoxSizeM);
    if (!r.ok) {
        testMaskWriteError_ = "Can't write " + pathToUtf8(testMaskFile_) + ": " + r.error + " (tried again after a moment)";
        return false;
    }
    testMaskWriteError_.clear();
    testMaskFileExists_ = true;
    if (r.replacedUnreadable) {
        testMaskInfo_ = "Replaced the unreadable test-mask.cfg with a new one; the old one is kept as " + pathToUtf8(r.backup) + ".";
    }
    testMaskReadError_.clear();
    return true;
}

void LauncherApp::drawTestMask()
{
    if (!ImGui::CollapsingHeader("Layer mode (test-mask.cfg)", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!testMaskConfig_.ok) {
        wrappedColored(kRed, "Layer mode unavailable: " + testMaskConfig_.error);
        for (const std::string& note : testMaskConfig_.notes) {
            wrappedColored(kGrey, note);
        }
        return;
    }
    if (testMaskFile_.empty()) {
        wrappedColored(kRed, "No config folder: LOCALAPPDATA and the temp folder are both unset.");
        return;
    }
    ImGui::PushID("testmask");

    ImGui::Text("File:");
    ImGui::SameLine();
    ImGui::TextColored(kGrey, "%s", pathToUtf8(testMaskFile_).c_str());
    if (!testMaskReadError_.empty()) {
        wrappedColored(kAmber, "test-mask.cfg can't be read: " + testMaskReadError_ +
                                   ". The mode shown is the default. The file is left as it is until you change the mode; "
                                   "then it is replaced by a new one and the old one is kept as test-mask.cfg.bak.");
    } else if (!testMaskFileExists_) {
        wrappedColored(kGrey, "No test-mask.cfg yet: the layer uses its defaults (shown). Changing the mode creates the file.");
    }
    for (const std::string& w : testMaskReadWarnings_) {
        wrappedColored(kAmber, w);
    }

    bool changed = false;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    // Mode: the order of testmask::Mode.
    int mode = static_cast<int>(testMask_.mode);
    if (ImGui::Combo("Mode", &mode, "off\0passthrough\0mask\0")) {
        testMask_.mode = static_cast<testmask::Mode>(mode);
        changed = true;
    }
    ImGui::SameLine();
    ImGui::TextColored(kAmber, "needs a game restart");
    ImGui::SameLine();
    if (ImGui::Button("Reload from file")) {
        readTestMaskFile();
        changed = false;
    }
    wrappedColored(kGrey, "mask cuts the masks of rig.json (below) into the game's frames; passthrough leaves the frames alone. "
                          "The layer's other keys (box_anchor, near_m, far_m, live_reload_ms, ...) stay as written in the file. "
                          "Its box_* keys are ignored while rig.json holds the masks, so the M3 box sliders are gone.");

    // A mode change is one click: written at once (the throttle only delays while editing).
    if (changed) {
        testMaskThrottle_.changed();
    }
    const std::int64_t nowMs = steadyMs();
    // A failed write stays pending and is tried again after the interval (the error stays shown).
    if (testMaskThrottle_.shouldWrite(nowMs, false)) {
        if (writeTestMaskFile()) {
            testMaskThrottle_.written(nowMs);
        } else {
            testMaskThrottle_.failed(nowMs);
        }
    }
    if (!testMaskWriteError_.empty()) {
        wrappedColored(kRed, testMaskWriteError_);
    }
    if (!testMaskInfo_.empty()) {
        wrappedColored(kAmber, testMaskInfo_);
    }
    ImGui::PopID();
}

// ---- 7. Masks (rig.json, M4) --------------------------------------------------------------
//
// Edits %LOCALAPPDATA%\SimRacingXR\config\rig.json through RigMaskStore and its
// RigMaskEditor (all decisions there), which the headset menu uses too. The layer watches the file and applies a change while the game runs (its
// live_reload_ms). Every write is the whole RigConfig, checked as the layer checks it.

void LauncherApp::reloadRigFile()
{
    rigStore_->reload();
    rigNotices_ = rigStore_->editable() ? rigStore_->editor().notices() : std::vector<std::string>();
    rigError_.clear();
    rigInfo_.clear();
}

menu::MenuMessage LauncherApp::writeRigIfDue()
{
    using Outcome = rigmask::RigMaskStore::Outcome;
    const bool failedBefore = !rigStore_->writeError().empty();
    switch (rigStore_->writeIfDue(steadyMs(), rigDragging_)) {
    case Outcome::Nothing:
        break;
    case Outcome::Written:
        return failedBefore ? menu::MenuMessage{"The mask positions are saved now.", false} : menu::MenuMessage{};
    case Outcome::Failed:
        return {"The mask positions are not saved yet. See Masks (rig.json) in the launcher's window.", true};
    case Outcome::Conflict:
        return {"Not saved: rig.json was changed outside the launcher. Choose Reload or Overwrite in its window.", true};
    case Outcome::ReadAgain:
        rigNotices_.clear();
        return {"rig.json was changed outside the launcher and has been read again. Press the key again.", true};
    }
    return {};
}

void LauncherApp::drawRigMasks()
{
    if (!ImGui::CollapsingHeader("Masks (rig.json)", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!rigLimits_.ok) {
        wrappedColored(kRed, "Masks panel unavailable: " + rigLimits_.error);
        return;
    }
    if (!rigPanel_.ok) {
        wrappedColored(kRed, "Masks panel unavailable: " + rigPanel_.error);
        for (const std::string& note : rigPanel_.notes) {
            wrappedColored(kGrey, note);
        }
        return;
    }
    if (rigStore_ && !rigStore_->ok()) {
        wrappedColored(kRed, "Masks panel unavailable: can't check rig.json: " + rigStore_->checkerError());
        return;
    }
    if (!rigFolder_.ok || !rigStore_) {
        wrappedColored(kRed, "Masks panel unavailable: no config folder (" + rigFolder_.error +
                                 "). The layer has none either and cuts the M3 test box from test-mask.cfg.");
        return;
    }
    rigmask::RigMaskStore& store = *rigStore_;
    ImGui::PushID("rigmasks");

    ImGui::Text("File:");
    ImGui::SameLine();
    ImGui::TextColored(kGrey, "%s", pathToUtf8(store.file()).c_str());
    wrappedColored(kGrey, "The layer applies a change while the game runs, at its next check of the file (live_reload_ms), when "
                          "Mode is mask. The panel writes the whole file: comments in rig.json are lost. "
                          "Ranges: " + pathToUtf8(rigPanel_.source) + " (rigMaskPanel); limits: rig.schema.json.");

    if (!store.editable()) {
        if (store.state() == rigmask::FileState::Unreadable) {
            wrappedColored(kRed, "rig.json can't be read: " + store.readError());
        } else {
            wrappedColored(kRed, "rig.json is refused: " + store.readError());
            wrappedColored(kGrey, "The layer refuses it too and keeps the masks it had (at game start: the built-in default). "
                                  "Fix the field in an editor and press Reload, or replace the file with the default.");
            if (ImGui::Button("Replace with defaults")) {
                const rigmask::RigReplaceResult r = rigmask::replaceRigWithDefaults(store.file(), win::replaceFile);
                if (r.ok) {
                    reloadRigFile();
                    rigInfo_ = "Replaced rig.json with the default" +
                               (r.backup.empty() ? std::string(".") : "; the old one is kept as " + pathToUtf8(r.backup) + ".");
                } else {
                    rigError_ = "Can't replace rig.json: " + r.error;
                }
            }
            ImGui::SetItemTooltip("Keeps the current file as rig.json.bak, then writes the shipped default.");
            ImGui::SameLine();
        }
        if (ImGui::Button("Reload from file")) {
            reloadRigFile();
        }
        if (!rigError_.empty()) {
            wrappedColored(kRed, rigError_);
        }
        ImGui::PopID();
        return;
    }
    if (store.state() == rigmask::FileState::Missing) {
        wrappedColored(kGrey, "No rig.json yet: the layer uses the built-in default (shown). Changing a value creates the file.");
    } else if (store.hasComments()) {
        wrappedColored(kAmber, "This rig.json has comments: they are lost at the first change written from here.");
    }

    rigmask::RigMaskEditor& ed = store.editor();
    const rigmask::RigLimits& lim = rigLimits_.limits;
    const rigmask::RigPanelConfig& c = rigPanel_.config;
    const config::RigProfile* rig = ed.activeRig();
    if (rig == nullptr) {
        wrappedColored(kRed, "active_rig names no rig.");
        ImGui::PopID();
        return;
    }

    bool changed = false;
    bool editing = false;
    auto noteEdit = [&](bool configChanged) {
        if (configChanged) {
            changed = true;
            rigNotices_ = ed.notices();  // the clamps of this edit; none clears the old ones
        }
    };
    // A double slider; returns the new value when moved.
    auto slider = [&](const char* label, double value, double lo, double hi, const char* format, double& out) {
        double v = value;
        const bool moved = ImGui::SliderScalar(label, ImGuiDataType_Double, &v, &lo, &hi, format, ImGuiSliderFlags_AlwaysClamp);
        editing |= ImGui::IsItemActive();
        if (moved) {
            out = v;
        }
        return moved;
    };
    auto sliderInt = [&](const char* label, int value, int lo, int hi, int& out) {
        int v = value;
        const bool moved = ImGui::SliderInt(label, &v, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp);
        editing |= ImGui::IsItemActive();
        if (moved) {
            out = v;
        }
        return moved;
    };

    ImGui::PushItemWidth(ImGui::GetFontSize() * 22.0f);
    const auto shownName = [](const std::string& name, const std::string& id) { return name.empty() ? id : name; };
    if (ImGui::BeginCombo("Rig", shownName(rig->name, rig->id).c_str())) {
        std::optional<std::string> pick;
        for (const config::RigProfile& r : ed.config().rigs) {
            ImGui::PushID(r.id.c_str());
            if (ImGui::Selectable(shownName(r.name, r.id).c_str(), r.id == rig->id)) {
                pick = r.id;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
        if (pick) {
            config::RigConfig next = ed.config();
            if (profiles::useRig(next, *pick).ok()) {
                noteEdit(ed.replace(std::move(next)));
            }
        }
    }
    rig = ed.activeRig();
    drawProfileButtons(ProfileKind::Rig, rig->id, rig->name);

    // Fitted wheel and button box, "(none)" first.
    auto deviceCombo = [&](const char* label, const std::vector<config::DeviceConfig>& devices,
                           const std::optional<std::string>& active, bool wheel) {
        std::string preview = "(none)";
        for (const config::DeviceConfig& d : devices) {
            if (active && d.id == *active) {
                preview = d.name.empty() ? d.id : d.name + " (" + d.id + ")";
            }
        }
        if (ImGui::BeginCombo(label, preview.c_str())) {
            std::optional<std::optional<std::string>> pick;
            if (ImGui::Selectable("(none)", !active)) {
                pick = std::optional<std::string>();
            }
            for (const config::DeviceConfig& d : devices) {
                const std::string text = d.name.empty() ? d.id : d.name + " (" + d.id + ")";
                const bool isActive = active && d.id == *active;
                if (ImGui::Selectable(text.c_str(), isActive)) {
                    pick = std::optional<std::string>(d.id);
                }
                if (isActive) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
            if (pick) {
                noteEdit(wheel ? ed.setActiveWheel(*pick) : ed.setActiveButtonBox(*pick));
            }
        }
    };
    const auto fittedName = [](const std::vector<config::DeviceConfig>& devices, const std::optional<std::string>& active) {
        for (const config::DeviceConfig& d : devices) {
            if (active && d.id == *active) {
                return d.name;
            }
        }
        return std::string();
    };
    deviceCombo("Wheel fitted", rig->wheels, rig->activeWheel, true);
    rig = ed.activeRig();
    drawProfileButtons(ProfileKind::Wheel, rig->activeWheel.value_or(std::string()), fittedName(rig->wheels, rig->activeWheel));
    deviceCombo("Button box fitted", rig->buttonBoxes, rig->activeButtonBox, false);
    rig = ed.activeRig();
    drawProfileButtons(ProfileKind::ButtonBox, rig->activeButtonBox.value_or(std::string()),
                       fittedName(rig->buttonBoxes, rig->activeButtonBox));

    // Every mask of the rig, the fitted wheel and the fitted button box: on/off and select.
    ImGui::SeparatorText("Masks");
    const std::vector<rigmask::MaskListEntry> list = rigmask::listMasks(ed.config());
    if (list.empty()) {
        ImGui::TextColored(kGrey, "No masks in the rig, the fitted wheel or the fitted button box.");
    }
    for (std::size_t i = 0; i < list.size(); ++i) {
        const rigmask::MaskListEntry& e = list[i];
        ImGui::PushID(static_cast<int>(i));
        bool on = e.enabled;
        if (ImGui::Checkbox("##on", &on)) {
            noteEdit(ed.setEnabled(e.ref, on));
        }
        ImGui::SetItemTooltip("On: the layer draws this mask. Off: kept in the file, not drawn.");
        ImGui::SameLine();
        const std::string key = wheelStore_ ? buttons::inputsText(wheelStore_->input().actions, config::InputAction::Mask, e.id) : std::string();
        const std::string text = e.label + "  [" + config::toString(e.shape) + ", " + e.id + "]" + (key.empty() ? "" : "   " + key);
        const bool isSelected = ed.selected() && *ed.selected() == e.ref;
        if (ImGui::Selectable(text.c_str(), isSelected)) {
            ed.select(e.ref);
        }
        ImGui::PopID();
    }

    {
        const config::MaskConfig* m = ed.selectedMask();
        drawProfileButtons(ProfileKind::Mask, m != nullptr ? m->id : std::string(), m != nullptr ? m->name : std::string());
    }
    changed |= drawProfileWindow();
    ImGui::SameLine();
    if (ImGui::SmallButton("Show legs and pedals")) {
        config::RigConfig next = ed.config();
        const profiles::Change change = profiles::addFootwell(next);
        if (change.ok()) {
            noteEdit(ed.replace(next, std::make_pair(config::MaskOwner::Rig, change.id)));
        } else {
            rigError_ = change.error;
        }
    }
    ImGui::SetItemTooltip("Switches on two masks for the footwell, and adds them when this rig has none. Move and size them like any other.");
    rig = ed.activeRig();

    // The selected mask.
    if (const config::MaskConfig* m = ed.selectedMask()) {
        const std::string title = "Selected: " + (m->name.empty() ? m->id : m->name);
        ImGui::SeparatorText(title.c_str());
        double v = 0.0;
        int n = 0;
        drawInputsOf(config::InputAction::Mask, m->id);

        // Each row: a slider, then one step less and more. rotation_deg is yaw, pitch, roll.
        const auto moveRow = [&](const char* label, double value, double lo, double hi, double step, const char* format, double& out) {
            ImGui::PushID(label);
            bool moved = slider("##value", value, lo, hi, format, out);
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
            for (const double way : {-1.0, 1.0}) {
                if (ImGui::Button(way < 0.0 ? "-" : "+", ImVec2(ImGui::GetFrameHeight(), 0.0f))) {
                    out = value + way * step;
                    moved = true;
                }
                editing |= ImGui::IsItemActive();
                ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            }
            ImGui::PopItemFlag();
            ImGui::TextUnformatted(label);
            ImGui::PopID();
            return moved;
        };
        const double stepCm = menuConfig_.settings.positionStepMeters * 100.0, stepDeg = menuConfig_.settings.turnStepDegrees;
        static const char* const kMoves[3] = {"Left / right (x)", "Down / up (y)", "Forward / back (z)"};
        for (int k = 0; k < 3; ++k) {
            if (moveRow(kMoves[k], m->positionM[static_cast<std::size_t>(k)] * 100.0, c.positionCm.min, c.positionCm.max, stepCm, "%.1f cm", v)) {
                noteEdit(ed.setPositionCm(k, v));
            }
        }
        if (moveRow("Turn (yaw)", m->rotationDeg[0], c.yawDeg.min, c.yawDeg.max, stepDeg, "%.1f deg", v)) {
            noteEdit(ed.setRotationDeg(0, v));
        }
        if (moveRow("Tilt forward / back (pitch)", m->rotationDeg[1], c.pitchRollDeg.min, c.pitchRollDeg.max, stepDeg, "%.1f deg", v)) {
            noteEdit(ed.setRotationDeg(1, v));
        }
        if (moveRow("Lean sideways (roll)", m->rotationDeg[2], c.pitchRollDeg.min, c.pitchRollDeg.max, stepDeg, "%.1f deg", v)) {
            noteEdit(ed.setRotationDeg(2, v));
        }
        ImGui::TextColored(kGrey, "From the rig's centre. Ctrl+click a slider to type a number. Hold - or + to go on.");

        if (slider("Hole size", ed.scalePercent(), c.holeScalePercent.min, c.holeScalePercent.max, "%.0f %%", v)) {
            noteEdit(ed.setScalePercent(v));
        }
        ImGui::SetItemTooltip("Grows or shrinks the whole shape: each size is its base size below times this factor.");
        for (int k = 0; k < rigmask::sizeSlotCount(m->shape); ++k) {
            const testmask::Range& r = rigmask::isRadiusSlot(m->shape, k) ? c.radiusCm : c.sizeCm;
            if (slider(rigmask::sizeSlotLabel(m->shape, k), ed.baseSizeCm(k), r.min, r.max, "%.1f cm", v)) {
                noteEdit(ed.setBaseSizeCm(k, v));
            }
        }
        for (int k = 0; k < rigmask::segmentSlotCount(m->shape); ++k) {
            if (sliderInt(rigmask::segmentSlotLabel(m->shape, k), rigmask::segmentSlot(*m, k), lim.segments.min, lim.segments.max, n)) {
                noteEdit(ed.setSegments(k, n));
            }
        }
        if (slider("Margin", m->marginM * 100.0, c.marginCm.min, c.marginCm.max, "%.1f cm", v)) {
            noteEdit(ed.setMarginCm(v));
        }
        ImGui::SetItemTooltip("Grows the mask on every side by this much.");
        if (ed.selected()->owner == config::MaskOwner::Wheel) {
            bool turns = m->turnsWithWheel;
            if (ImGui::Checkbox("Turns with the wheel", &turns)) {
                noteEdit(ed.setTurnsWithWheel(*ed.selected(), turns));
            }
            ImGui::SetItemTooltip("For spokes, buttons and a display on the wheel. A round rim looks the same turned, so it doesn't need it.");
        }
        if (buttons_) {
            const rigmask::MaskRef selected = *ed.selected();
            if (lightFor_ && !(*lightFor_ == selected)) {
                lightFor_.reset();
                updateButtons();
            }
            if (m->button) {
                ImGui::Text("Lit by button %d of %s", m->button->button, m->button->device.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("No button")) {
                    noteEdit(ed.setButton(selected, std::nullopt));
                }
            } else if (ImGui::Button(lightFor_ ? "Cancel##light" : "Light it with a button: click, then press it")) {
                lightFor_ = lightFor_ ? std::nullopt : std::optional<rigmask::MaskRef>(selected);
                learnFor_.reset();
                learnSeenMs_ = steadyMs();
                updateButtons();
            }
            ImGui::SetItemTooltip("While you hold the button the mask shows only the real world. Choose less real world for the mask to see the difference.");
            if (lightFor_) {
                learnSeenMs_ = steadyMs();
                ImGui::SameLine();
                ImGui::TextColored(kAmber, "Press the button now.");
                if (const std::optional<buttons::LearnedButton> learned = buttons_->takeLearned()) {
                    lightFor_.reset();
                    noteEdit(ed.setButton(selected, config::MaskButton{learned->device, learned->button}));
                    updateButtons();
                }
            }
        }

        // Per-mask overrides of the rig's soft edge and blend.
        bool ownSoft = m->softM.has_value();
        if (ImGui::Checkbox("Own soft edge", &ownSoft)) {
            noteEdit(ed.setSoftOverrideCm(ownSoft ? std::optional<double>(rig->edges.softM * 100.0) : std::nullopt));
        }
        if (m->softM) {
            ImGui::SameLine();
            if (slider("##ownsoft", *m->softM * 100.0, 0.0, lim.softM.max * 100.0, "%.1f cm", v)) {
                noteEdit(ed.setSoftOverrideCm(v));
            }
        }
        bool ownBlend = m->realWorld.has_value();
        if (ImGui::Checkbox("Own real world blend", &ownBlend)) {
            noteEdit(ed.setBlendOverridePercent(ownBlend ? std::optional<double>(rig->realWorld * 100.0) : std::nullopt));
        }
        if (m->realWorld) {
            ImGui::SameLine();
            if (slider("##ownblend", *m->realWorld * 100.0, lim.realWorld.min * 100.0, lim.realWorld.max * 100.0, "%.0f %%", v)) {
                noteEdit(ed.setBlendOverridePercent(v));
            }
        }
    }

    // The whole rig.
    rig = ed.activeRig();
    ImGui::SeparatorText("Whole rig");
    {
        double v = 0.0;
        int n = 0;
        if (slider("Soft edge", rig->edges.softM * 100.0, 0.0, lim.softM.max * 100.0, "%.1f cm", v)) {
            noteEdit(ed.setRigSoftCm(v));
        }
        ImGui::SetItemTooltip("Each mask fades out over this distance from its edge outwards; 0 is a hard edge.");
        if (sliderInt("Soft edge steps", rig->edges.steps, lim.steps.min, lim.steps.max, n)) {
            noteEdit(ed.setRigSteps(n));
        }
        if (slider("Real world blend", rig->realWorld * 100.0, lim.realWorld.min * 100.0, lim.realWorld.max * 100.0, "%.0f %%", v)) {
            noteEdit(ed.setRigBlendPercent(v));
        }
        ImGui::SetItemTooltip("How much of the real world shows inside a mask: 100 %% only the real world, 0 %% only the game.");
    }
    ImGui::PopItemWidth();

    if (ImGui::Button("Reload from file")) {
        reloadRigFile();
        changed = false;
    }
    ImGui::SetItemTooltip("Reads rig.json again (e.g. after editing it by hand), dropping changes not yet written.");
    if (store.conflict()) {
        ImGui::SameLine();
        if (ImGui::Button("Overwrite with the panel's values")) {
            store.overwrite();
        }
    }

    // Throttled write: at most once per interval while a slider is held, once on release.
    // While the file changed outside the panel, nothing is written until Reload or Overwrite.
    if (changed) {
        store.edited();
    }
    rigDragging_ = editing;
    if (menu::MenuMessage message = writeRigIfDue(); menu_ && !message.text.empty()) {
        menu_->say(std::move(message));
    }

    // What the layer will draw.
    const config::ActiveMasks active = config::activeMasks(ed.config());
    if (active.masks.empty()) {
        wrappedColored(kAmber, "No mask is on: the layer draws none and leaves the frames unmasked (no_masks).");
    } else {
        ImGui::TextColored(kGrey, "The layer draws %zu mask%s.", active.masks.size(), active.masks.size() == 1 ? "" : "s");
    }
    for (const std::string& w : rigmask::layerWarnings(ed.config())) {
        wrappedColored(kAmber, w);
    }
    for (const std::string& note : rigNotices_) {
        wrappedColored(kAmber, "Clamped to rig.schema.json: " + note);
    }
    if (!store.writeError().empty()) {
        wrappedColored(kRed, store.writeError());
    }
    if (!rigError_.empty()) {
        wrappedColored(kRed, rigError_);
    }
    if (!rigInfo_.empty()) {
        wrappedColored(kAmber, rigInfo_);
    }
    ImGui::PopID();
}

// ---- Rigs, wheels, button boxes and masks as profiles (M8b) ---------------------------------
//
// What a change does is in RigProfiles; here are its buttons and one window for all of them.

void LauncherApp::drawProfileButtons(ProfileKind kind, const std::string& id, const std::string& name)
{
    ImGui::PushID(static_cast<int>(kind) + 1000);
    const auto button = [&](const char* text, ProfileAction action, bool enabled) {
        ImGui::BeginDisabled(!enabled);
        if (ImGui::SmallButton(text)) {
            profileEdit_ = ProfileEdit{};
            profileEdit_.kind = kind;
            profileEdit_.action = action;
            if (action != ProfileAction::Add) {
                profileEdit_.id = id;
                profileEdit_.name = name.empty() ? id : name;
            } else if (const std::optional<rigmask::MaskRef> selected = rigStore_->editor().selected()) {
                profileEdit_.owner = static_cast<int>(selected->owner);
            }
            openProfileWindow_ = true;
        }
        ImGui::EndDisabled();
    };
    button("New...", ProfileAction::Add, true);
    ImGui::SameLine();
    button("Rename...", ProfileAction::Rename, !id.empty());
    ImGui::SameLine();
    button("Delete...", ProfileAction::Remove, !id.empty() && (kind != ProfileKind::Rig || rigStore_->editor().config().rigs.size() > 1));
    if (kind == ProfileKind::Wheel || kind == ProfileKind::ButtonBox) {
        ImGui::SameLine();
        ImGui::BeginDisabled(id.empty());
        if (ImGui::SmallButton("Export...")) {
            fileJob_ = kind == ProfileKind::Wheel ? FileJob::ExportWheel : FileJob::ExportButtonBox;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Saves it with its masks, and a wheel's rim measurement, in a file.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Import...")) {
            fileJob_ = FileJob::Import;
        }
        ImGui::SetItemTooltip("Adds a wheel or button box from such a file, and fits it.");
    }
    if (kind == ProfileKind::Wheel) {
        ImGui::BeginDisabled(!undoThere_);
        if (ImGui::SmallButton("Undo the last rim measurement")) {
            fileJob_ = FileJob::UndoCalibration;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Puts the wheel's masks and measurement back as they were before the bench saved the last one. Press it again to undo that.");
    }
    ImGui::PopID();
}

bool LauncherApp::drawProfileWindow()
{
    static constexpr const char* kTitle = "Profile";
    static constexpr const char* kWords[] = {"rig", "wheel", "button box", "mask"};
    const config::RigConfig& config = rigStore_->editor().config();
    ProfileEdit& edit = profileEdit_;
    if (openProfileWindow_) {
        openProfileWindow_ = false;
        profileSources_.clear();
        if (edit.action == ProfileAction::Add) {
            for (const config::RigProfile& rig : config.rigs) {
                if (edit.kind == ProfileKind::Rig) {
                    profileSources_.push_back({rig.id, {}});
                } else if (edit.kind != ProfileKind::Mask) {
                    for (const config::DeviceConfig& d : edit.kind == ProfileKind::Wheel ? rig.wheels : rig.buttonBoxes) {
                        profileSources_.push_back({rig.id, d.id});
                    }
                }
            }
        }
        ImGui::OpenPopup(kTitle);
    }
    if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return false;
    }
    const std::string word = kWords[static_cast<int>(edit.kind)];
    ImGui::PushItemWidth(ImGui::GetFontSize() * 22.0f);
    bool confirmed = false;
    const char* confirm = "Save";
    if (edit.action == ProfileAction::Remove) {
        confirm = "Delete";
        ImGui::Text("Delete the %s \"%s\"? This can't be undone.", word.c_str(), edit.name.c_str());
        if (edit.kind == ProfileKind::Rig) {
            ImGui::TextUnformatted("Its wheels, button boxes, masks and rim measurements go too.");
        } else if (edit.kind != ProfileKind::Mask) {
            ImGui::TextUnformatted("Its masks go too.");
        }
    } else {
        ImGui::Text("%s %s", edit.action == ProfileAction::Add ? "New" : "Rename", word.c_str());
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        confirmed = ImGui::InputText("Name", &edit.name, ImGuiInputTextFlags_EnterReturnsTrue);
        if (edit.action == ProfileAction::Add && edit.kind == ProfileKind::Mask) {
            ImGui::Combo("Belongs to", &edit.owner, "the rig\0the fitted wheel\0the fitted button box\0");
            ImGui::Combo("Shape", &edit.shape, "box\0cylinder\0ring\0");
        } else if (edit.action == ProfileAction::Add) {
            const auto text = [&](int index) {
                if (index == 0) {
                    return std::string("the built-in one");
                }
                const profiles::DeviceRef& ref = profileSources_[static_cast<std::size_t>(index - 1)];
                return "a copy of " + ref.rig + (ref.id.empty() ? "" : " / " + ref.id);
            };
            if (ImGui::BeginCombo("Start from", text(edit.from).c_str())) {
                for (int i = 0; i <= static_cast<int>(profileSources_.size()); ++i) {
                    if (ImGui::Selectable(text(i).c_str(), i == edit.from)) {
                        edit.from = i;
                    }
                }
                ImGui::EndCombo();
            }
        }
    }
    if (!edit.error.empty()) {
        wrappedColored(kRed, "Not done: " + edit.error + ".");
    }
    confirmed |= ImGui::Button(confirm);
    ImGui::SameLine();
    const bool cancelled = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
    bool done = false;
    if (confirmed && !cancelled) {
        edit.error = applyProfileEdit();
        done = edit.error.empty();
    }
    if (done || cancelled) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopItemWidth();
    ImGui::EndPopup();
    return done;
}

std::string LauncherApp::applyProfileEdit()
{
    rigStore_->refresh();
    if (!rigStore_->editable() || rigStore_->conflict()) {
        return "rig.json was changed outside the launcher. Close this and look at Masks (rig.json) first";
    }
    rigmask::RigMaskEditor& ed = rigStore_->editor();
    const ProfileEdit& edit = profileEdit_;
    const config::RigConfig before = ed.config();
    config::RigConfig next = before;
    const std::optional<profiles::DeviceRef> from =
        edit.from > 0 ? std::optional(profileSources_[static_cast<std::size_t>(edit.from - 1)]) : std::nullopt;
    profiles::Change change;
    std::optional<std::pair<config::MaskOwner, std::string>> mask;
    std::vector<profiles::WheelCopy> copies;
    switch (edit.kind) {
    case ProfileKind::Rig: {
        const std::optional<std::string> fromRig = from ? std::optional(from->rig) : std::nullopt;
        change = edit.action == ProfileAction::Add      ? profiles::addRig(next, edit.name, fromRig)
                 : edit.action == ProfileAction::Rename ? profiles::renameRig(next, edit.id, edit.name)
                                                        : profiles::removeRig(next, edit.id);
        copies = profiles::wheelCopies(before, next, fromRig, std::nullopt);
        break;
    }
    case ProfileKind::Wheel:
    case ProfileKind::ButtonBox: {
        const profiles::Device device = edit.kind == ProfileKind::Wheel ? profiles::Device::Wheel : profiles::Device::ButtonBox;
        change = edit.action == ProfileAction::Add      ? profiles::addDevice(next, device, edit.name, from)
                 : edit.action == ProfileAction::Rename ? profiles::renameDevice(next, device, edit.id, edit.name)
                                                        : profiles::removeDevice(next, device, edit.id);
        if (device == profiles::Device::Wheel) {
            copies = profiles::wheelCopies(before, next, std::nullopt, from);
        }
        break;
    }
    case ProfileKind::Mask: {
        const std::optional<rigmask::MaskRef> selected = ed.selected();
        const config::MaskOwner owner = edit.action == ProfileAction::Add ? static_cast<config::MaskOwner>(edit.owner)
                                        : selected                        ? selected->owner
                                                                          : config::MaskOwner::Rig;
        change = edit.action == ProfileAction::Add
                     ? profiles::addMask(next, owner, edit.name, static_cast<config::MaskShape>(edit.shape))
                 : edit.action == ProfileAction::Rename ? profiles::renameMask(next, owner, edit.id, edit.name)
                                                        : profiles::removeMask(next, owner, edit.id);
        if (edit.action == ProfileAction::Add) {
            mask.emplace(owner, change.id);
        }
        break;
    }
    }
    if (!change.ok()) {
        return change.error;
    }
    if (next == before) {
        return {};
    }
    if (!ed.replace(next, mask)) {
        return ed.notices().empty() ? std::string("nothing changed") : ed.notices().front();
    }
    rigNotices_ = ed.notices();
    rigError_.clear();
    rigStore_->edited();
    rigStore_->flush();
    if (rigStore_->pending()) {  // the measurements of a wheel that is still in the file must stay
        rigError_ = "Not saved to rig.json yet, so the rim measurements in calibration.json weren't changed with it.";
    } else if (wheelStore_) {
        std::string error;
        if (!wheelStore_->editCalibration(
                [&](config::CalibrationConfig& calibration) { return profiles::followRigs(calibration, before, next, copies); }, error)) {
            rigError_ = "The rim measurements in calibration.json weren't changed with it: " + error;
        }
        updateWheel();
    }
    setupRefreshMs_ = 0;
    return {};
}

// ---- Setup (M8b) -----------------------------------------------------------------------------

void LauncherApp::drawSetup()
{
    constexpr std::int64_t kRefreshPeriodMs = 1000;  // as the window's Masks in games
    if (steadyMs() >= setupRefreshMs_) {
        setupRefreshMs_ = steadyMs() + kRefreshPeriodMs;
        setup::Sources sources;
        sources.folder = rigFolder_.path;
        sources.centreNeeded = menu::centreNeeded(layerState_.state());
        sources.masking = testMask_.mode == testmask::Mode::Mask;
        sources.maskingError = !testMaskConfig_.ok ? testMaskConfig_.error : testMaskReadError_;
        sources.recenterKey = activeRecenterKey();
        setupReport_ = setup::checkSetup(sources);
    }
    if (!ImGui::CollapsingHeader("Setup", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!rigFolder_.ok) {
        wrappedColored(kRed, "Nothing can be saved: no config folder (" + rigFolder_.error + ").");
        return;
    }
    if (setupReport_.ready()) {
        wrappedColored(kGreen, "Everything is set up. Start the game; nothing else is needed.");
    } else {
        wrappedColored(kAmber, "Next: " + setupReport_.message());
    }
    for (const setup::Item& item : setupReport_.items) {
        const ImVec4& color = item.state == setup::State::Ready     ? kGreen
                              : item.state == setup::State::Waiting ? kGrey
                              : item.state == setup::State::Refused ? kRed
                                                                    : kAmber;
        dot(color);
        ImGui::Text("%s: %s.", item.name.c_str(), setup::toString(item.state));
        ImGui::SameLine();
        wrapped(item.text);
    }
}

// ---- Steering wheel (M7) --------------------------------------------------------------------
//
// The masks with turns_with_wheel follow this angle in the game. WheelReader reads and shares
// it; here are its settings and what it says.

std::array<std::string, 2> LauncherApp::fittedWheel() const
{
    const config::RigProfile* rig = rigStore_ && rigStore_->editable() ? rigStore_->editor().activeRig() : nullptr;
    return rig != nullptr && rig->activeWheel ? std::array<std::string, 2>{rig->id, *rig->activeWheel} : std::array<std::string, 2>{};
}

void LauncherApp::updateWheel()
{
    constexpr std::int64_t kRefreshPeriodMs = 1000;  // as the window's Masks in games
    wheelRefreshMs_ = steadyMs() + kRefreshPeriodMs;
    const std::array<std::string, 2> fitted = fittedWheel();
    const wheelinput::WheelSettings settings{wheelStore_->input(), wheelStore_->rangeDeg(fitted[0], fitted[1])};
    if (wheel_) {
        wheel_->use(settings);
        return;
    }
    const config::AngleSource source = pipeline_.config.angleSource;
    if (source == config::AngleSource::None) {
        return;
    }
    wheel_ = std::make_unique<wheelinput::WheelThread>(settings, [hwnd = hwnd_, source](std::string& error) {
        wheelinput::WheelThread::Parts parts;
        parts.device = source == config::AngleSource::IRacing ? wheelinput::makeIracingWheel() : wheelinput::makeDirectInputWheel(hwnd, error);
        if (parts.device) {
            parts.car = wheelinput::makeIracingCar();
            wheel::PanelError shareError;
            parts.share = wheel::makeWindowsWheelShareOs(shareError);
            if (!parts.share) {
                error = shareError.text;
            }
        }
        return parts;
    });
}

void LauncherApp::drawWheel()
{
    if (!ImGui::CollapsingHeader("Steering wheel", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!pipeline_.error.empty()) {
        wrappedColored(kRed, "pipeline.json isn't used: " + pipeline_.error);
    }
    if (wheelStore_ && !wheel_) {
        wrappedColored(kGrey, "The masks don't turn with the wheel: pipeline.json has angle_source none.");
        return;
    }
    if (!wheelStore_) {
        wrappedColored(kRed, "The steering wheel can't be read: no config folder (" + rigFolder_.error + ").");
        return;
    }
    ImGui::PushID("steeringwheel");
    wrappedColored(kGrey, "Turns the masks marked \"Turns with the wheel\" in Masks (rig.json). The launcher has to run while you drive; "
                          "it only listens, so the game keeps the wheel and its force feedback.");
    const wheelinput::WheelStatus status = wheel_->status();
    if (!status.error.empty()) {
        wrappedColored(kAmber, "Not read: " + status.error + ". The masks keep the last angle.");
    } else if (!status.device.empty()) {
        ImGui::TextColored(kGreen, "%s", status.device.c_str());
        ImGui::SameLine();
        ImGui::Text("%+.1f deg", status.angleDeg);
    } else {
        ImGui::TextColored(kGrey, "Looking for the wheel");
    }
    if (!status.shareError.empty()) {
        wrappedColored(kRed, "Games don't get the angle: " + status.shareError);
    }

    config::InputConfig input = wheelStore_->input();
    bool inputChanged = false;
    if (pipeline_.config.angleSource == config::AngleSource::IRacing) {
        wrappedColored(kGrey, "pipeline.json takes the angle from iRacing, so the device, the axis and the range below aren't used.");
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 22.0f);
    const std::string preview = input.device ? *input.device : std::string("First steering wheel found");
    if (ImGui::BeginCombo("Device", preview.c_str())) {
        if (ImGui::Selectable("First steering wheel found", !input.device)) {
            input.device.reset();
            inputChanged = true;
        }
        for (std::size_t i = 0; i < status.found.size(); ++i) {
            const std::string& name = status.found[i].name;
            ImGui::PushID(static_cast<int>(i));
            if (!name.empty() && ImGui::Selectable(name.c_str(), input.device && *input.device == name)) {
                input.device = name;
                inputChanged = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Steering axis", config::toString(input.axis))) {
        using Axis = config::WheelAxisName;
        for (const Axis axis : {Axis::X, Axis::Y, Axis::Z, Axis::Rx, Axis::Ry, Axis::Rz}) {
            if (ImGui::Selectable(config::toString(axis), axis == input.axis)) {
                input.axis = axis;
                inputChanged = true;
            }
        }
        ImGui::EndCombo();
    }
    inputChanged |= ImGui::Checkbox("The masks turn the wrong way", &input.invert);
    if (inputChanged) {
        wheelError_.clear();
        std::string error;
        if (!wheelStore_->saveInput(input, error)) {
            wheelError_ = "Not saved to input.json: " + error;
        }
        updateWheel();
    }

    const std::array<std::string, 2> fitted = fittedWheel();
    if (!wheelRangeEdited_) {
        wheelRangeDeg_ = wheelStore_->rangeDeg(fitted[0], fitted[1]);
    }
    ImGui::InputDouble("Steering range", &wheelRangeDeg_, 0.0, 0.0, "%.0f deg");
    wheelRangeEdited_ = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        wheelError_.clear();
        std::string error;
        if (!wheelStore_->saveRange(fitted[0], fitted[1], wheelRangeDeg_, error)) {
            wheelError_ = "Not saved to calibration.json: " + error;
        }
        updateWheel();
    }
    ImGui::PopItemWidth();
    wrappedColored(kGrey, "The steering range is from full left to full right and must match the range set in the wheel's own software.");
    if (!wheelStore_->error().empty()) {
        wrappedColored(kRed, wheelStore_->error());
    }
    if (!wheelError_.empty()) {
        wrappedColored(kRed, wheelError_);
    }
    ImGui::PopID();
}

// ---- Find in a picture (M7b) ------------------------------------------------------------

void LauncherApp::setDevice(ID3D11Device* device)
{
    picturePanel_->setDevice(device);
}

bool LauncherApp::useSizeFromPicture(detection::PartKind kind, double widthM, double heightM, std::string& error)
{
    if (!rigStore_) {
        error = "there is no rig.json to change.";
        return false;
    }
    rigStore_->refresh();  // what another program changed in the file stays
    if (!rigStore_->editable() || rigStore_->conflict()) {
        error = "rig.json can't be changed now; see Masks (rig.json).";
        return false;
    }
    rigmask::RigMaskEditor& editor = rigStore_->editor();
    const bool taken = kind == detection::PartKind::Wheel ? editor.setWheelWidth(widthM, error) : editor.setButtonBoxSize(widthM, heightM, error);
    if (taken) {
        rigStore_->edited();
    }
    return taken;
}

// ---- 8. Headset menu (M5) --------------------------------------------------------------
//
// The menu itself is in ../HeadsetMenu. Here: starting it, its actions and its state.

void LauncherApp::startHeadsetMenu(ID3D11Device* device, ID3D11DeviceContext* context)
{
    const std::filesystem::path root = win::dataRoot();
    menuConfig_ = menu::loadMenuConfig(root, paths_.launcherDir, isFileStd, readTextFileStd);
    menu::refuseRepeatedHotkey(menuConfig_, recenterConfig_.ok ? std::optional(recenterConfig_.hotkey) : std::nullopt, maskHotkeys_);
    if (!menuConfig_.hotkey) {
        menuOff_ = menuConfig_.error;
        return;
    }
    menu::GameProcessesLoad games = menu::loadGameProcesses(root, paths_.launcherDir, isFileStd, readTextFileStd);
    if (!games.error.empty()) {
        menuOff_ = "no games: " + games.error;
        return;
    }
    addListedGames(games.processes);
    if (settings_) {
        picker_.emplace(*settings_, menuConfig_.settings.positionStepMeters);
    }
    desktopConfig_ = menu::loadDesktopConfig(root, paths_.launcherDir, isFileStd, readTextFileStd);
    menu_ = std::make_unique<menu::HeadsetMenuWin>(hwnd_, device, context, menuConfig_, desktopConfig_.settings, std::move(games.processes),
                                                   static_cast<menu::MenuActions&>(*this));
}

void LauncherApp::addListedGames(std::vector<std::string>& processes) const
{
    // A launcher.json of one's own may be older than a game; games.json is what the layer goes by.
    for (const openxr::GameProfile& game : openxr::loadGames(rigFolder_.path).games) {
        if (game.enabled && game.id != openxr::kBenchId) {
            menu::addProcesses(processes, game.exe);
        }
    }
}

std::string LauncherApp::activeRecenterKey() const
{
    return recenterHotkeyActive_ ? recenter::toString(recenterConfig_.hotkey) : std::string();
}

void LauncherApp::readLayerState()
{
    layerState_.poll();
    if (menu_) {
        menu_->layerState(layerState_.state(), activeRecenterKey());
    }
}

void LauncherApp::tick(bool windowDrawn)
{
    if (steadyMs() >= layerStateMs_) {
        constexpr std::int64_t kLayerStatePeriodMs = 500;
        layerStateMs_ = steadyMs() + kLayerStatePeriodMs;
        readLayerState();
    }
    if (wheelStore_ && steadyMs() >= wheelRefreshMs_) {
        wheelStore_->refresh();
        if (rigStore_ && !rigDragging_) {
            rigStore_->refresh();  // which wheel is fitted and which buttons light a mask come from it
        }
        updateWheel();
        updateButtons();
        undoThere_ = isFileStd(rigFolder_.path / config::kCalibrationUndoFileName);
    }
    // Asked for a button and forgotten: while it waits, no mapped button or key does anything.
    constexpr std::int64_t kLearnUnseenMs = 1000;
    constexpr std::int64_t kLearnInGameMs = 15000;
    if (askingForKey()) {
        if (!menu_ || !menu_->isOpen()) {
            stopLearning();
        } else if (steadyMs() - learnSeenMs_ > kLearnInGameMs) {
            stopLearning();
            menu_->say({"Nothing was pressed, so no key was added.", true});
        }
    } else if ((learnFor_ || lightFor_) && (!win::isInFront(hwnd_) || steadyMs() - learnSeenMs_ > kLearnUnseenMs)) {
        stopLearning();
    }
    if (fileJob_ != FileJob::None) {
        const FileJob job = fileJob_;
        fileJob_ = FileJob::None;
        runFileJob(job);
    }
    if (!windowDrawn) {
        rigDragging_ = false;
    }
    if (menu_ && menu_->isOpen() && steadyMs() >= menuRefreshMs_) {
        refreshMenuFiles();
    }
    if (rigStore_) {
        if (menu::MenuMessage message = writeRigIfDue(); menu_ && !message.text.empty()) {
            menu_->say(std::move(message));
        }
    }
    if (menu_) {
        menu_->update();
    }
}

// ---- Games (M13) ---------------------------------------------------------------------------------

void LauncherApp::drawGames()
{
    if (!ImGui::CollapsingHeader("Games", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const config::ConfigFolder folder = config::resolveConfigFolderFromSystem();
    if (!folder.ok) {
        wrappedColored(kRed, "No list of games: " + folder.error);
        return;
    }
    if (steadyMs() >= gamesRefreshMs_) {
        constexpr std::int64_t kRefreshPeriodMs = 1000;  // as the window's other files
        gamesRefreshMs_ = steadyMs() + kRefreshPeriodMs;
        games_ = openxr::loadGames(folder.path);
    }
    ImGui::PushID("games");
    wrappedColored(kGrey, "Where SimRacingXR works. In every other program it does nothing. A change counts at the game's next start.");
    for (const openxr::GameProfile& game : games_.games) {
        bool on = game.enabled;
        ImGui::BeginDisabled(!games_.error.empty());
        if (ImGui::Checkbox((game.name + "##" + game.id).c_str(), &on)) {
            gamesError_.clear();
            std::string error;
            const auto write = [](const std::filesystem::path& file, const std::string& text, std::string& why) {
                return writeFileAtomic(file, text, win::replaceFile, why);
            };
            if (!openxr::saveGameEnabled(folder.path, game.id, on, write, error)) {
                gamesError_ = "Not saved to games.json: " + error;
            }
            gamesRefreshMs_ = 0;
        }
        ImGui::EndDisabled();
    }
    if (!games_.error.empty()) {
        wrappedColored(kRed, "games.json is refused, so the built-in list is used: " + games_.error);
    }
    if (!gamesError_.empty()) {
        wrappedColored(kRed, gamesError_);
    }
    ImGui::PopID();
}

// ---- Buttons and keys (M8c) --------------------------------------------------------------------

std::vector<buttons::ReservedKey> LauncherApp::reservedKeys() const
{
    std::vector<buttons::ReservedKey> reserved;
    if (recenterConfig_.ok) {
        reserved.push_back({recenterConfig_.hotkey, "the recenter key"});
    }
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        if (maskHotkeys_[group].hotkey) {
            reserved.push_back({*maskHotkeys_[group].hotkey, std::string("the key of the ") + maskswitch::displayName(group) + " mask"});
        }
    }
    if (menuConfig_.hotkey) {
        for (const menu::KeyBinding& key : menu::keyBindings({true, true}, *menuConfig_.hotkey)) {
            reserved.push_back({key.hotkey, "a key of the headset menu"});
        }
    }
    return reserved;
}

void LauncherApp::updateButtons()
{
    if (!buttonGamesRead_) {
        buttonGamesRead_ = true;
        menu::GameProcessesLoad games = menu::loadGameProcesses(win::dataRoot(), paths_.launcherDir, isFileStd, readTextFileStd);
        buttonGames_ = std::move(games.processes);
        addListedGames(buttonGames_);
        buttonGamesError_ = games.error;
    }
    mapping_ = buttons::makeMapping(wheelStore_->input().actions, reservedKeys());
    const buttons::ListenSettings settings{mapping_.inputs, buttonGames_, wheelStore_->input().pollMs, learnFor_ || lightFor_,
        rigStore_ && rigStore_->editable() ? buttons::lightButtons(rigStore_->editor().config()) : std::vector<config::MaskButton>(), learnFor_.has_value()};
    if (buttons_) {
        buttons_->use(settings);
        return;
    }
    buttons_ = std::make_unique<buttons::ButtonThread>(
        settings, [hwnd = hwnd_](std::string& error) { return buttons::makeWindowsButtonInputs(hwnd, error); },
        [hwnd = hwnd_] { win::postWake(hwnd); }, [](panel::PanelError& error) { return wheel::makeWindowsWheelShareOs(error); });
}

void LauncherApp::say(const std::string& text, bool failed)
{
    buttonInfo_ = localTimeText(std::time(nullptr)) + ": " + text;
    buttonFailed_ = failed;
    if (menu_) {
        menu_->say({text, failed});
    }
}

void LauncherApp::onButtons()
{
    if (!buttons_) {
        return;
    }
    for (const config::Binding& binding : buttons_->take()) {
        runAction(binding);
    }
    takeLearnedInput();
}

// ---- Setting a key or button for one action (M23) ---------------------------------------------

void LauncherApp::learnFor(config::InputAction action, const std::string& mask, bool fromMenu)
{
    learnFor_ = LearnFor{action, mask, fromMenu};
    lightFor_.reset();
    learnSeenMs_ = steadyMs();
    updateButtons();
}

void LauncherApp::stopLearning()
{
    learnFor_.reset();
    lightFor_.reset();
    updateButtons();
}

void LauncherApp::takeLearnedInput()
{
    if (!learnFor_) {
        return;
    }
    const std::optional<buttons::LearnedButton> learned = buttons_->takeLearned();
    if (!learned) {
        return;
    }
    const config::Binding binding{learnFor_->action, learnFor_->mask, learned->key, learned->device, learned->button};
    stopLearning();
    wheelStore_->refresh();
    std::vector<config::Binding> actions = wheelStore_->input().actions;
    std::string error;
    if (!buttons::addInput(actions, binding, reservedKeys(), error)) {
        say("Not added: " + error + ".", true);
        return;
    }
    saveActions(std::move(actions));
    say(buttonError_.empty() ? config::describeInput(binding) + " is now for " + buttons::actionText(binding) + "." : buttonError_, !buttonError_.empty());
}

void LauncherApp::drawInputsOf(config::InputAction action, const std::string& mask)
{
    if (!wheelStore_ || !buttons_) {
        return;
    }
    ImGui::PushID(mask.c_str());
    ImGui::PushID(static_cast<int>(action));
    const std::string now = buttons::inputsText(wheelStore_->input().actions, action, mask);
    ImGui::Text("Key or button: %s", now.empty() ? "none" : now.c_str());
    if (!now.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) {
            std::vector<config::Binding> actions = wheelStore_->input().actions;
            buttons::removeInputs(actions, action, mask);
            saveActions(std::move(actions));
        }
    }
    ImGui::SameLine();
    const bool asking = learnFor_ && !learnFor_->fromMenu && learnFor_->action == action && learnFor_->mask == mask;
    if (ImGui::SmallButton(asking ? "Cancel###add" : "Add###add")) {
        if (asking) {
            stopLearning();
        } else {
            learnFor(action, mask, false);
        }
    }
    ImGui::SetItemTooltip("Click, then press the key or the wheel button. Keys count only while a game is in front, and the game gets every press too.");
    if (asking) {
        learnSeenMs_ = steadyMs();
        ImGui::SameLine();
        ImGui::TextColored(kAmber, "Press it now.");
    }
    ImGui::PopID();
    ImGui::PopID();
}

namespace {

config::InputAction actionOf(const menu::KeysFor& what)
{
    return what.what == menu::KeysFor::What::Mask       ? config::InputAction::Mask
           : what.what == menu::KeysFor::What::AllMasks ? config::InputAction::AllMasks
                                                        : config::InputAction::Desktop;
}

}  // namespace

std::string LauncherApp::keysText(const menu::KeysFor& what) const
{
    return wheelStore_ ? buttons::inputsText(wheelStore_->input().actions, actionOf(what), what.maskId) : std::string();
}

menu::MenuMessage LauncherApp::askForKey(const menu::KeysFor& what)
{
    if (!wheelStore_ || !buttons_) {
        return {"Keys can't be set now. See Buttons and keys in the launcher's window.", true};
    }
    learnFor(actionOf(what), what.maskId, true);
    return {what.name + ": press the wheel button or key now. The game gets it too. Enter: cancel.", false};
}

menu::MenuMessage LauncherApp::removeKeys(const menu::KeysFor& what)
{
    if (!wheelStore_) {
        return {"Keys can't be set now. See Buttons and keys in the launcher's window.", true};
    }
    wheelStore_->refresh();
    std::vector<config::Binding> actions = wheelStore_->input().actions;
    if (buttons::removeInputs(actions, actionOf(what), what.maskId) == 0) {
        return {what.name + " has no key or button.", false};
    }
    saveActions(std::move(actions));
    return {buttonError_.empty() ? what.name + ": key or button removed." : buttonError_, !buttonError_.empty()};
}

void LauncherApp::runAction(const config::Binding& binding)
{
    using Action = config::InputAction;
    const std::string input = config::describeInput(binding);
    const auto switched = [&](const std::string& what) { say(maskWriteError_.empty() ? what + " (" + input + ")." : maskWriteError_, !maskWriteError_.empty()); };
    switch (binding.action) {
    case Action::Recenter:
        requestRecenter();
        say(recenterWriteError_.empty() ? "Recentered (" + input + ")." : recenterWriteError_, !recenterWriteError_.empty());
        return;
    case Action::Cabin:
    case Action::Wheel:
    case Action::ButtonBox: {
        const maskswitch::MaskGroup group = binding.action == Action::Cabin   ? maskswitch::MaskGroup::Cabin
                                            : binding.action == Action::Wheel ? maskswitch::MaskGroup::Wheel
                                                                              : maskswitch::MaskGroup::ButtonBox;
        toggleMaskGroup(group);
        switched(std::string(maskswitch::displayName(group)) + " mask switched");
        return;
    }
    case Action::AllMasks: {
        maskStore_.refresh();
        bool anyOn = false;
        for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
            anyOn |= maskStore_.known() && maskswitch::isOn(maskStore_.switches(), group);
        }
        anyOn |= maskStore_.known() && maskStore_.switches().hands;
        switchHands(!anyOn);
        std::string error = maskWriteError_;
        for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
            switchMaskGroup(group, !anyOn);
            error = error.empty() ? maskWriteError_ : error;  // the next one clears it
        }
        maskWriteError_ = error;
        switched(std::string("All masks switched ") + (anyOn ? "off" : "on"));
        return;
    }
    case Action::Outline: {
        maskStore_.refresh();
        const bool on = !(maskStore_.known() && maskStore_.switches().outline);
        switchOutlines(on);
        switched(std::string("Outlines switched ") + (on ? "on" : "off"));
        return;
    }
    case Action::Desktop:
        if (const menu::MenuMessage message = toggleDesktop(); message.failed) {
            say(message.text, true);
        } else {
            say(message.text + " (" + input + ").", false);
        }
        return;
    case Action::Mask:
    case Action::NextWheel:
    case Action::NextButtonBox:
        break;
    }
    if (!rigStore_) {
        say("Not done (" + input + "): rig.json can't be used.", true);
        return;
    }
    rigStore_->refresh();
    if (!rigStore_->editable() || rigStore_->conflict()) {
        say("Not done (" + input + "). See Masks (rig.json) in the launcher's window.", true);
        return;
    }
    rigmask::RigMaskEditor& ed = rigStore_->editor();
    config::RigConfig next = ed.config();
    const profiles::Change change = binding.action == Action::Mask        ? profiles::toggleMask(next, binding.mask)
                                    : binding.action == Action::NextWheel ? profiles::useNextDevice(next, profiles::Device::Wheel)
                                                                          : profiles::useNextDevice(next, profiles::Device::ButtonBox);
    if (!change.ok()) {
        say("Not done (" + input + "): " + change.error + ".", true);
        return;
    }
    if (ed.replace(std::move(next))) {
        rigNotices_ = ed.notices();
        rigStore_->edited();
        rigStore_->flush();  // now: nothing else is written while a file window is open
        updateWheel();
        if (rigStore_->pending()) {
            say("Changed (" + input + "), but not saved yet. See Masks (rig.json) in the launcher's window.", true);
            return;
        }
    }
    say((binding.action == Action::Mask ? "Mask " + change.id + " switched" : "Fitted: " + change.id) + " (" + input + ").", false);
}

menu::MenuMessage LauncherApp::toggleDesktop()
{
    return menu_ ? menu_->toggleDesktop() : menu::MenuMessage{"No desktop in the headset: " + menuOff_, true};
}

void LauncherApp::saveActions(std::vector<config::Binding> actions)
{
    config::InputConfig input = wheelStore_->input();
    input.actions = std::move(actions);
    buttonError_.clear();
    std::string error;
    if (!wheelStore_->saveInput(input, error)) {
        buttonError_ = "Not saved to input.json: " + error;
    }
    updateButtons();
}

void LauncherApp::drawButtons()
{
    if (!ImGui::CollapsingHeader("Buttons and keys", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!wheelStore_ || !buttons_) {
        ImGui::TextColored(kGrey, "Not listening yet.");
        return;
    }
    using Action = config::InputAction;
    ImGui::PushID("buttonsandkeys");
    wrappedColored(kGrey, "What a wheel button, a button box button or a key does while you drive. The game gets every press too, so pick "
                          "ones it doesn't use. Keys count only while a game is in front.");
    std::optional<std::vector<config::Binding>> changed;
    const std::vector<config::Binding>& actions = wheelStore_->input().actions;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::SmallButton("Remove")) {
            changed = actions;
            changed->erase(changed->begin() + static_cast<std::ptrdiff_t>(i));
        }
        ImGui::SameLine();
        ImGui::Text("%s: %s", buttons::actionText(actions[i]).c_str(), config::describeInput(actions[i]).c_str());
        ImGui::PopID();
    }

    // A new one: its action, then either a button that is pressed or a key that is written.
    ImGui::PushItemWidth(ImGui::GetFontSize() * 22.0f);
    if (ImGui::BeginCombo("Action", config::toString(newAction_.action))) {
        for (std::size_t i = 0; i < config::kInputActions; ++i) {
            const Action action = static_cast<Action>(i);
            if (ImGui::Selectable(config::toString(action), action == newAction_.action)) {
                newAction_.action = action;
            }
        }
        ImGui::EndCombo();
    }
    if (newAction_.action != Action::Mask) {
        newAction_.mask.clear();
    } else if (ImGui::BeginCombo("Mask", newAction_.mask.c_str())) {
        if (rigStore_ && rigStore_->editable()) {
            for (const rigmask::MaskListEntry& entry : rigmask::listMasks(rigStore_->editor().config())) {
                ImGui::PushID(entry.key.c_str());
                if (ImGui::Selectable(entry.id.c_str(), entry.id == newAction_.mask)) {
                    newAction_.mask = entry.id;
                }
                ImGui::PopID();
            }
        }
        ImGui::EndCombo();
    }
    const bool ready = newAction_.action != Action::Mask || !newAction_.mask.empty();
    ImGui::InputText("Key, such as Ctrl+F5", &newAction_.key);
    ImGui::BeginDisabled(!ready || newAction_.key.empty());
    if (ImGui::Button("Add this key")) {
        changed = actions;
        changed->push_back(newAction_);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!ready);
    const bool asking = learnFor_ && !learnFor_->fromMenu && learnFor_->action == newAction_.action && learnFor_->mask == newAction_.mask;
    if (ImGui::Button(asking ? "Cancel###learn" : "Add a button or key: click, then press it###learn")) {
        if (asking) {
            stopLearning();
        } else {
            learnFor(newAction_.action, newAction_.mask, false);
        }
    }
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
    if (asking) {
        learnSeenMs_ = steadyMs();
        ImGui::SameLine();
        ImGui::TextColored(kAmber, "Press it now.");
    }
    if (changed) {
        saveActions(std::move(*changed));
    }

    const buttons::ListenStatus status = buttons_->status();
    for (const std::string& problem : mapping_.problems) {
        wrappedColored(kRed, problem + ".");
    }
    for (const std::string& missing : status.missing) {
        wrappedColored(kAmber, missing + ".");
    }
    if (!status.lightError.empty()) {
        wrappedColored(kRed, "No button lights a mask in the game: " + status.lightError + ".");
    }
    if (!status.error.empty()) {
        wrappedColored(kRed, "Not listening to buttons: " + status.error + ".");
    }
    if (!buttonGamesError_.empty()) {
        wrappedColored(kRed, "Keys don't work: no games: " + buttonGamesError_);
    }
    if (!buttonError_.empty()) {
        wrappedColored(kRed, buttonError_);
    }
    if (!buttonInfo_.empty()) {
        wrappedColored(buttonFailed_ ? kRed : kGrey, buttonInfo_);
    }
    ImGui::PopID();
}

unsigned int LauncherApp::idleWaitMs() const
{
    // Fixed mechanics, not settings: short enough for a menu that follows the files and a
    // write that is due, long enough to cost nothing when there is neither.
    constexpr unsigned int kBusyMs = 20;
    constexpr unsigned int kIdleMs = 100;
    if (menu_ && menu_->desktopOn()) {
        return std::min(kBusyMs, 1000u / desktopConfig_.settings.framesPerSecond);
    }
    return (menu_ && menu_->isOpen()) || (rigStore_ && rigStore_->pending()) ? kBusyMs : kIdleMs;
}

void LauncherApp::refreshMenuFiles()
{
    constexpr std::int64_t kRefreshPeriodMs = 1000;  // as the window's Masks in games
    menuRefreshMs_ = steadyMs() + kRefreshPeriodMs;
    maskStore_.refresh();
    if (picker_) {
        picker_->refresh();
    }
    if (rigStore_ && !rigDragging_ && rigStore_->refresh()) {
        rigNotices_ = rigStore_->editable() ? rigStore_->editor().notices() : std::vector<std::string>();
    }
}

menu::KnownSwitches LauncherApp::switches() const
{
    return maskStore_.known() ? menu::KnownSwitches(maskStore_.switches()) : std::nullopt;
}

menu::RigMasks LauncherApp::rigMasks() const
{
    if (!rigStore_ || !rigStore_->editable()) {
        return std::nullopt;
    }
    const menu::KnownSwitches known = switches();
    const config::RigConfig& rig = rigStore_->editor().config();
    menu::RigMaskList list;
    list.readCount = rigStore_->readCount();
    for (const rigmask::MaskListEntry& entry : rigmask::listMasks(rig)) {
        const maskswitch::MaskGroup group = entry.ref.owner == config::MaskOwner::Rig     ? maskswitch::MaskGroup::Cabin
                                            : entry.ref.owner == config::MaskOwner::Wheel ? maskswitch::MaskGroup::Wheel
                                                                                          : maskswitch::MaskGroup::ButtonBox;
        menu::RigMask mask;
        mask.key = entry.key;
        mask.name = entry.name;
        mask.id = entry.id;
        mask.ownerKind = config::toString(entry.ref.owner);
        mask.ownerName = entry.ownerName;
        mask.positionM = rigmask::findMask(rig, entry.ref)->positionM;
        if (!entry.enabled) {
            mask.hidden = "It is off in the launcher's window, Masks (rig.json).";
        } else if (known && !maskswitch::isOn(*known, group)) {
            mask.hidden = std::string(maskswitch::displayName(group)) + " mask above is off.";
        }
        list.masks.push_back(std::move(mask));
    }
    return list;
}

std::optional<menu::ChoiceText> LauncherApp::otherText(menu::MenuLine line)
{
    if (line != menu::MenuLine::FittedWheel && line != menu::MenuLine::FittedButtonBox) {
        return picker_ ? picker_->text(line) : std::nullopt;
    }
    const config::RigProfile* rig = rigStore_ && rigStore_->editable() ? rigStore_->editor().activeRig() : nullptr;
    if (rig == nullptr) {
        return std::nullopt;
    }
    const bool wheel = line == menu::MenuLine::FittedWheel;
    const std::optional<std::string>& fitted = wheel ? rig->activeWheel : rig->activeButtonBox;
    for (const config::DeviceConfig& device : wheel ? rig->wheels : rig->buttonBoxes) {
        if (fitted && device.id == *fitted) {
            return menu::ChoiceText{device.name.empty() ? device.id : device.name, "Left, Right: fit another one. Its own masks are used then."};
        }
    }
    return std::nullopt;
}

menu::MenuMessage LauncherApp::changeOther(menu::MenuLine line, int step)
{
    const bool wheel = line == menu::MenuLine::FittedWheel;
    const bool rigFile = wheel || line == menu::MenuLine::FittedButtonBox ||
                         (line == menu::MenuLine::SettingValue && picker_ && picker_->file() == config::kRigFileName);
    if (rigFile) {
        if (rigStore_) {
            rigStore_->flush();  // a move that isn't written yet goes first
            rigStore_->refresh();
        }
        if (!rigStore_ || !rigStore_->editable() || rigStore_->conflict() || rigStore_->pending()) {
            return {"Not changed. See Masks (rig.json) in the launcher's window.", true};
        }
    }
    if (line != menu::MenuLine::FittedWheel && line != menu::MenuLine::FittedButtonBox) {
        if (!picker_) {
            return {"The settings can't be used; see the launcher's window.", true};
        }
        menu::MenuMessage message = picker_->change(line, step);
        if (rigFile) {
            rigStore_->refresh();
        }
        return message;
    }
    config::RigConfig next = rigStore_->editor().config();
    const profiles::Change change = profiles::useNextDevice(next, wheel ? profiles::Device::Wheel : profiles::Device::ButtonBox, step);
    if (!change.ok()) {
        return {"Not changed: " + change.error + ".", true};
    }
    if (rigStore_->editor().replace(std::move(next))) {
        rigNotices_ = rigStore_->editor().notices();
        rigStore_->edited();
        updateWheel();
    }
    return {"Fitted: " + change.id + ".", false};
}

// ---- Files of wheels and button boxes, and undo (M18) ----------------------------------------

void LauncherApp::runFileJob(FileJob job)
{
    rigError_.clear();
    rigInfo_.clear();
    if (rigStore_) {
        rigStore_->refresh();  // an export has what the file has now
    }
    if (!rigStore_ || !rigStore_->editable() || !wheelStore_) {
        return;
    }
    const config::RigProfile* rig = rigStore_->editor().activeRig();
    if (rig == nullptr) {
        return;
    }
    if (job == FileJob::UndoCalibration) {
        undoCalibration();
        return;
    }
    std::string error;
    if (job != FileJob::Import) {
        const bool wheel = job == FileJob::ExportWheel;
        const std::optional<std::string> id = wheel ? rig->activeWheel : rig->activeButtonBox;
        const std::optional<config::DeviceFile> device =
            id ? config::deviceOf(rigStore_->editor().config(), wheelStore_->calibration(),
                                  wheel ? config::MaskOwner::Wheel : config::MaskOwner::ButtonBox, rig->id, *id)
               : std::nullopt;
        if (!device) {
            return;
        }
        const std::optional<std::filesystem::path> file = win::chooseJsonFile(hwnd_, true, *id + ".json", error);
        if (file && writeFileAtomic(*file, config::deviceToJson(*device), win::replaceFile, error)) {
            rigInfo_ = "Exported to " + pathToUtf8(*file) + ".";
        }
        rigError_ = error.empty() ? "" : "Not exported: " + error;
        return;
    }
    const std::optional<std::filesystem::path> file = win::chooseJsonFile(hwnd_, false, {}, error);
    if (!file) {
        rigError_ = error;
        return;
    }
    const config::FileRead read = config::readFileFromDisk(*file);
    config::DeviceFile device;
    if (read.status != config::FileRead::Status::Ok) {
        rigError_ = "Not imported: the file can't be read. " + read.error;
        return;
    }
    if (!config::deviceFromJson(read.text, device, error)) {
        rigError_ = "Not imported: " + error;
        return;
    }
    // rig.json may have changed while the file window was open.
    rigStore_->refresh();
    if (!rigStore_->editable()) {
        rigError_ = "Not imported: rig.json can't be used now.";
        return;
    }
    config::RigConfig next = rigStore_->editor().config();
    const profiles::Change change = profiles::importDevice(next, device);
    if (!change.ok()) {
        rigError_ = "Not imported: " + change.error;
        return;
    }
    const std::string rigId = next.activeRig;
    if (!rigStore_->editor().replace(std::move(next))) {
        rigError_ = "Not imported: " + (rigStore_->editor().notices().empty() ? std::string("nothing changed") : rigStore_->editor().notices().front());
        return;
    }
    rigNotices_ = rigStore_->editor().notices();
    rigStore_->edited();
    rigInfo_ = "Imported " + change.id + ".";
    if (!wheelStore_->editCalibration(
            [&](config::CalibrationConfig& calibration) { return profiles::importRecord(calibration, device, rigId, change.id); }, error)) {
        rigError_ = "The masks are imported, but not the rim measurement: " + error;
    }
    updateWheel();
}

void LauncherApp::undoCalibration()
{
    const std::filesystem::path file = rigFolder_.path / config::kCalibrationUndoFileName;
    const auto failed = [this](const std::string& why) { rigError_ = "Not undone: " + why; };
    const config::FileRead read = config::readFileFromDisk(file);
    config::DeviceFile before;
    std::string error;
    if (read.status != config::FileRead::Status::Ok) {
        return failed("the earlier measurement can't be read. " + read.error);
    }
    if (!config::deviceFromJson(read.text, before, error)) {
        return failed(error);
    }
    if (rigStore_) {
        rigStore_->flush();
        rigStore_->refresh();
    }
    wheelStore_->refresh();
    if (!rigStore_ || !rigStore_->editable() || rigStore_->conflict() || rigStore_->pending() || !wheelStore_->error().empty()) {
        return failed("rig.json or calibration.json can't be changed now.");
    }
    config::RigConfig next = rigStore_->editor().config();
    const std::optional<config::DeviceFile> now =
        config::deviceOf(next, wheelStore_->calibration(), before.kind, before.rig, before.device.id);
    if (!now || !config::restoreMasks(next, before, error)) {
        return failed(now ? error : "rig.json has no " + before.device.id + " any more.");
    }
    if (before.record && now->record) {
        before.record->rotationRangeDeg = now->record->rotationRangeDeg;  // typed in, not measured
    }
    if (!writeFileAtomic(file, config::deviceToJson(*now), win::replaceFile, error)) {
        return failed(error);
    }
    if (rigStore_->editor().replace(std::move(next))) {
        rigNotices_ = rigStore_->editor().notices();
        rigStore_->edited();
    }
    if (!wheelStore_->editCalibration(
            [&](config::CalibrationConfig& calibration) {
                config::restoreRecord(calibration, before);
                return true;
            },
            error)) {
        rigError_ = "The masks are back, but not the measurement in calibration.json: " + error;
    } else {
        rigInfo_ = "The masks and the rim measurement of " + before.device.id + " are as they were before.";
        if (!before.record && now->record && now->record->rotationRangeDeg) {  // its range went with the measurement
            std::array<char, 32> range{};
            std::snprintf(range.data(), range.size(), "%.0f", wheelStore_->rangeDeg(before.rig, before.device.id));
            rigInfo_ += std::string(" Its steering range is ") + range.data() + " degrees again; check it in Steering wheel.";
        }
    }
    updateWheel();
}

// ---- All settings (M18) ----------------------------------------------------------------------
//
// The form comes from the file's schema (Editor/SettingsForm.h), so a new setting needs no code
// here. What is typed stays in the draft until Save, which the file's own checks must allow.

void LauncherApp::openDraft()
{
    constexpr std::int64_t kRefreshPeriodMs = 1000;  // as the window's Masks in games
    draftRefreshMs_ = steadyMs() + kRefreshPeriodMs;
    const std::string& name = editor::settingsFiles()[draftFile_].name;
    draftOpened_ = settings_->open(name);
    draft_ = draftOpened_.document;
    draftFields_ = draftOpened_.ok ? editor::formFields(settings_->schema(name), draft_) : std::vector<editor::Field>();
    draftChanged_ = false;
    draftProblem_.clear();
}

bool LauncherApp::drawField(const editor::Field& field)
{
    using editor::FieldKind;
    using config::json::Value;
    const Value& schema = settings_->schema(editor::settingsFiles()[draftFile_].name);
    const auto set = [&](Value value) { return editor::setField(schema, draft_, field.pointer, std::move(value)); };
    bool changed = false;
    const char* const label = field.name.c_str();
    ImGui::BeginDisabled(field.fixed);
    if (!field.present) {
        ImGui::TextColored(kGrey, "%s: not set", label);
    } else if (field.kind == FieldKind::List || field.kind == FieldKind::Group) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
    } else if (field.value.type == config::json::Type::Null) {
        ImGui::Text("%s: none", label);
        ImGui::SameLine();
        if (ImGui::SmallButton("Set")) {
            changed = set(Value::makeString("new"));
        }
    } else if (field.kind == FieldKind::Toggle) {
        bool on = field.value.boolean;
        if (ImGui::Checkbox(label, &on)) {
            changed = set(Value::makeBool(on));
        }
    } else if (field.kind == FieldKind::Choice) {
        if (ImGui::BeginCombo(label, editor::valueText(field).c_str())) {
            for (const std::string& choice : field.choices) {
                if (ImGui::Selectable(choice.c_str(), choice == field.value.text)) {
                    changed = set(Value::makeString(choice));
                }
            }
            ImGui::EndCombo();
        }
    } else if (field.kind == FieldKind::Whole) {
        ImS64 number = static_cast<ImS64>(field.value.number);
        if (ImGui::InputScalar(label, ImGuiDataType_S64, &number)) {
            changed = set(Value::makeInteger(number));
        }
    } else if (field.kind == FieldKind::Number) {
        double number = field.value.number;
        if (ImGui::InputDouble(label, &number, 0.0, 0.0, "%.6g")) {
            changed = set(Value::makeNumber(number));
        }
    } else {
        std::string text = field.value.text;
        if (ImGui::InputText(label, &text)) {
            changed = set(Value::makeString(std::move(text)));
        }
    }
    ImGui::EndDisabled();
    if (!field.description.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
        ImGui::TextUnformatted(field.description.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (field.nullable && field.present && field.value.type != config::json::Type::Null) {
        ImGui::SameLine();
        if (ImGui::SmallButton("None")) {
            changed = set(Value::makeNull());
        }
    }
    if (field.addable && !changed) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Add")) {
            changed = editor::addField(schema, draft_, field.pointer);
        }
    }
    if (field.removable && !changed) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) {
            changed = editor::removeField(schema, draft_, field.pointer);
        }
    }
    return changed;
}

void LauncherApp::drawSettings()
{
    if (!ImGui::CollapsingHeader("All settings")) {
        return;
    }
    if (!settings_ || !settings_->error().empty()) {
        wrappedColored(kRed, "The settings can't be shown: " + (settings_ ? settings_->error() : rigFolder_.error) + ".");
        return;
    }
    ImGui::PushID("settings");
    ImGui::PushItemWidth(ImGui::GetFontSize() * 18.0f);
    const std::vector<editor::SettingsFile>& files = editor::settingsFiles();
    const editor::SettingsFile& file = files[draftFile_];
    ImGui::BeginDisabled(draftChanged_);
    if (ImGui::BeginCombo("File", (file.title + " (" + file.name + ")").c_str())) {
        for (std::size_t i = 0; i < files.size(); ++i) {
            if (ImGui::Selectable((files[i].title + " (" + files[i].name + ")").c_str(), i == draftFile_) && i != draftFile_) {
                draftFile_ = i;
                draftRefreshMs_ = 0;
                draftInfo_.clear();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    const bool isRig = files[draftFile_].name == config::kRigFileName;
    // While something is being typed the form stays as it is.
    if (!draftChanged_ && steadyMs() >= draftRefreshMs_ && !ImGui::IsAnyItemActive() && !(isRig && rigStore_ && rigStore_->pending())) {
        openDraft();
    }
    if (!draftOpened_.ok) {
        wrappedColored(kRed, draftOpened_.error);
        ImGui::PopItemWidth();
        ImGui::PopID();
        return;
    }
    wrappedColored(kGrey, files[draftFile_].effect + " Point at a setting to read what it does.");

    ImGui::BeginDisabled(!draftChanged_ || !draftProblem_.empty());
    if (ImGui::Button("Save")) {
        std::string error;
        if (settings_->save(files[draftFile_].name, draft_, draftOpened_, error)) {
            draftInfo_ = "Saved at " + localTimeText(std::time(nullptr)) + ".";
            draftChanged_ = false;
            if (isRig && rigStore_) {
                rigStore_->refresh();
            }
            wheelRefreshMs_ = 0;
        } else {
            draftProblem_ = "Not saved: " + error;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!draftChanged_);
    if (ImGui::Button("Undo changes")) {
        openDraft();
        draftInfo_.clear();
    }
    ImGui::EndDisabled();
    if (!draftProblem_.empty()) {
        wrappedColored(kRed, draftProblem_);
    } else if (draftChanged_) {
        wrappedColored(kAmber, "Not saved yet.");
    } else if (!draftInfo_.empty()) {
        wrappedColored(kGreen, draftInfo_);
    }

    bool changed = false;
    std::vector<int> open;      // depths of the open branches
    int closedAt = -1;          // everything deeper than this is hidden
    for (const editor::Field& field : draftFields_) {
        while (!open.empty() && open.back() >= field.depth) {
            ImGui::TreePop();
            open.pop_back();
        }
        if (closedAt >= 0 && field.depth > closedAt) {
            continue;
        }
        closedAt = -1;
        ImGui::PushID(field.pointer.c_str());
        const bool branch = field.present && (field.kind == editor::FieldKind::Group || field.kind == editor::FieldKind::List);
        bool isOpen = false;
        if (branch) {
            isOpen = ImGui::TreeNodeEx("##branch", ImGuiTreeNodeFlags_AllowOverlap);
            ImGui::SameLine();
        }
        changed = drawField(field);
        ImGui::PopID();
        if (branch && isOpen) {
            open.push_back(field.depth);
        } else if (branch) {
            closedAt = field.depth;
        }
        if (changed) {
            break;  // the fields are another list now
        }
    }
    for (; !open.empty(); open.pop_back()) {
        ImGui::TreePop();
    }
    if (changed) {
        const std::string& name = files[draftFile_].name;
        draftChanged_ = true;
        draftInfo_.clear();
        draftFields_ = editor::formFields(settings_->schema(name), draft_);
        draftProblem_ = settings_->check(name, draft_);
    }
    ImGui::PopItemWidth();
    ImGui::PopID();
}

menu::MenuMessage LauncherApp::setMask(maskswitch::MaskGroup group, bool on)
{
    switchMaskGroup(group, on);
    const std::string name = std::string(maskswitch::displayName(group)) + " mask";
    if (!maskWriteError_.empty()) {
        return {name + " not switched. See Masks in games in the launcher's window.", true};
    }
    return {name + (on ? " switched on." : " switched off."), false};
}

menu::MenuMessage LauncherApp::setOutlines(bool on)
{
    switchOutlines(on);
    if (!maskWriteError_.empty()) {
        return {"Outlines not switched. See Masks in games in the launcher's window.", true};
    }
    return {on ? "Outlines switched on." : "Outlines switched off.", false};
}

menu::MenuMessage LauncherApp::recenter()
{
    requestRecenter();
    if (!recenterWriteError_.empty()) {
        return {"Recenter not sent. See Recenter in the launcher's window.", true};
    }
    return {"Recenter sent at " + localTimeText(std::time(nullptr)) + ".", false};
}

menu::MenuMessage LauncherApp::moveMask(const std::string& key, const std::string& name, menu::Axis axis, double metres)
{
    if (!rigStore_ || !rigStore_->ok()) {
        return {name + " not moved. See Masks (rig.json) in the launcher's window.", true};
    }
    std::string error;
    switch (rigStore_->moveOne(key, static_cast<int>(axis), metres, error)) {
    case rigmask::MoveResult::Moved:
        return afterMove(name, axis, metres);
    case rigmask::MoveResult::AtLimit:
        return {name + " can't go further " + menu::directionText(axis, metres) + ".", true};
    case rigmask::MoveResult::Gone:
    case rigmask::MoveResult::Failed:
        break;
    }
    return {name + " not moved: " + error + ".", true};
}

menu::MenuMessage LauncherApp::turnMask(const std::string& key, const std::string& name, menu::Angle angle, double degrees)
{
    if (!rigStore_ || !rigStore_->ok()) {
        return {name + " not turned. See Masks (rig.json) in the launcher's window.", true};
    }
    std::string error;
    if (rigStore_->turnOne(key, static_cast<int>(angle), degrees, error) != rigmask::MoveResult::Moved) {
        return {name + " not turned: " + error + ".", true};
    }
    if (menu::MenuMessage message = writeRigIfDue(); !message.text.empty()) {
        return message;
    }
    return {name + " turned " + menu::turnText(angle, degrees) + ".", false};
}

menu::MenuMessage LauncherApp::moveAllMasks(menu::Axis axis, double metres)
{
    if (!rigStore_ || !rigStore_->ok()) {
        return {"Masks not moved. See Masks (rig.json) in the launcher's window.", true};
    }
    std::string error;
    if (!rigStore_->moveAll(static_cast<int>(axis), metres, error)) {
        return {"Masks not moved: " + error + ".", true};
    }
    return afterMove("All masks", axis, metres);
}

menu::MenuMessage LauncherApp::afterMove(const std::string& name, menu::Axis axis, double metres)
{
    if (menu::MenuMessage message = writeRigIfDue(); !message.text.empty()) {
        return message;
    }
    return {name + " moved " + menu::positionText(axis, metres) + ".", false};
}

void LauncherApp::drawHeadsetMenu()
{
    if (!ImGui::CollapsingHeader("Headset menu", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!menu_) {
        wrappedColored(kRed, "No headset menu: " + menuOff_);
    } else {
        ImGui::Text("Key: %s (%s)   Menu: %s", recenter::toString(*menuConfig_.hotkey).c_str(),
                    menu::menuOff(layerState_.state()) ? "doesn't work in this game"
                    : menu_->keyRegistered()           ? "a game is in front, so it works now"
                                                       : "works while a game is in front",
                    menu_->isOpen() ? "open" : "closed");
        if (menu::menuOff(layerState_.state())) {
            wrappedColored(kAmber, menu::menuOffText(layerState_.state()));
        }
        ImGui::TextColored(kGrey, "Graphics adapter: %s; the game must use the same one.", menu_->adapter().c_str());
        if (ImGui::Button(menu_->desktopOn() ? "Hide the desktop in the headset" : "Show the desktop in the headset")) {
            const menu::MenuMessage message = toggleDesktop();
            say(message.failed ? message.text : message.text + ".", message.failed);
        }
        drawInputsOf(config::InputAction::Desktop, {});
        wrappedColored(kGrey, "For the desktop. A wheel button is better than a key, which can't hide it while the game isn't in front.");
        for (const std::string& warning : menu_->warnings()) {
            wrappedColored(kRed, warning);
        }
    }
    for (const std::string& problem : desktopConfig_.problems) {
        wrappedColored(kAmber, problem);
    }
    for (const std::string& problem : menuConfig_.problems) {
        wrappedColored(kAmber, problem);
    }
}

// ---- 9. Run log ---------------------------------------------------------------

void LauncherApp::writeRunLog(const StatusSnapshot& s, const std::vector<std::string>& acceptedWarnings)
{
    runLogError_.clear();
    runLog_.reset();
    if (paths_.logsDir.empty()) {
        runLogError_ = "No logs folder: LOCALAPPDATA and the temp folder are both unset.";
        return;
    }
    // Read each file once, so the summary and the text in the run log agree.
    const std::string layerText = readWholeFile(paths_.layerLog).value_or(std::string());
    const std::string consoleText = readWholeFile(paths_.benchConsoleLog).value_or(std::string());
    std::istringstream layerStream(layerText);
    const dg::LayerLogReport report = dg::parseLayerLog(layerStream);
    const dg::LayerSession none;
    const dg::LayerSession* session = report.lastSession();

    const std::time_t now = std::time(nullptr);
    dg::RunHealthInput input;
    input.commit = build_.commit;
    input.branch = build_.branch;
    input.date = utcIso(now);
    input.target = "bench";
    input.varjoBase = varjoBaseText_.empty() ? "n/a" : varjoBaseText_;
    input.warmupS = warmupS_;
    const dg::RunHealth health = dg::evaluateRunHealth(session ? *session : none, input);

    RunLogHeaderInfo header;
    header.launcherVersion = build_.version;
    header.layerLog = paths_.layerLog;
    header.benchConsoleLog = paths_.benchConsoleLog;
    header.varjoBaseSource = varjoBaseEdited_ ? "typed in the launcher" : s.varjoBaseVersionSource;
    header.lastStartMode = bench_.lastStartMode();
    header.acceptedWarnings = acceptedWarnings;
    const std::string text = dg::formatRunLog(runLogHeaderLines(header, report, health), consoleText, layerText, health);

    std::error_code ec;
    std::filesystem::create_directories(paths_.logsDir, ec);
    const std::filesystem::path file = paths_.logsDir / runLogFileName(now);
    if (!writeFile(file, text)) {
        runLogError_ = "Can't write " + pathToUtf8(file) + ".";
        return;
    }
    runLog_ = RunLogResult{file, health.result == dg::Verdict::Pass, health.failReasons};
}

void LauncherApp::drawRunLog(const StatusSnapshot& s)
{
    if (!ImGui::CollapsingHeader("Run log", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    if (!varjoBaseEdited_ && s.valid) {
        varjoBaseText_ = s.status.varjoBaseVersion == "unknown" ? "n/a" : s.status.varjoBaseVersion;
    }
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::InputText("Varjo Base version", &varjoBaseText_)) {
        varjoBaseEdited_ = true;
    }
    if (varjoBaseEdited_) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Use detected")) {
            varjoBaseEdited_ = false;
        }
    }
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputDouble("Warm-up s", &warmupS_, 1.0, 5.0, "%.1f");
    if (warmupS_ < 0.0) {
        warmupS_ = 0.0;
    }

    if (pendingRunLogWarnings_.empty()) {
        if (ImGui::Button("Write run log")) {
            RunLogContext context;
            context.lastStartMode = bench_.lastStartMode();
            context.lastStartUnixS = bench_.lastStartUnixS();
            context.benchRunning = bench_.running();
            context.layerLogWriteUnixS = win::fileWriteUnixS(paths_.layerLog);  // now, not the last snapshot's
            context.layerLogExists = context.layerLogWriteUnixS.has_value();
            pendingRunLogWarnings_ = runLogWarnings(context);
            if (pendingRunLogWarnings_.empty()) {
                writeRunLog(s, {});
            }
        }
    } else {
        for (const std::string& w : pendingRunLogWarnings_) {
            wrappedColored(kAmber, w);
        }
        if (ImGui::Button("Write run log anyway")) {
            const std::vector<std::string> accepted = pendingRunLogWarnings_;
            pendingRunLogWarnings_.clear();
            writeRunLog(s, accepted);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            pendingRunLogWarnings_.clear();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Open logs folder")) {
        std::string error;
        if (!win::openFolder(paths_.logsDir, error)) {
            runLogError_ = error;
        }
    }

    if (runLog_) {
        if (headlineFont_) {
            ImGui::PushFont(headlineFont_);
        }
        ImGui::TextColored(runLog_->pass ? kGreen : kRed, "%s", runLog_->pass ? "PASS" : "FAIL");
        if (headlineFont_) {
            ImGui::PopFont();
        }
        for (const std::string& reason : runLog_->reasons) {
            ImGui::Bullet();
            wrappedColored(kRed, reason);
        }
        const std::string path = pathToUtf8(runLog_->file);
        ImGui::TextUnformatted(path.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy path")) {
            std::string error;
            if (!win::copyToClipboard(hwnd_, path, error)) {
                runLogError_ = error;
            }
        }
        ImGui::TextColored(kGrey, "For a pull request, copy it to tests/results/runs/<branch with / as ->.log.");
    }
    if (!runLogError_.empty()) {
        wrappedColored(kRed, runLogError_);
    }
}

}  // namespace srxr::frontend
