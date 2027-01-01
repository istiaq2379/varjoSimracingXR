// LauncherApp: the one window of SimRacingXR_Launcher, drawn with Dear ImGui
// (Windows only; M1, IF-09, IF-10, IT-01; the same ImGui setup the ConfigEditor
// will use). Owner: frontend-dev.
//
// Sections, top to bottom: Status, Layer registration, Bench, Recenter, Masks in games,
// Layer mode (the layer's test-mask.cfg mode key, through TestMaskFile; M3), Masks (rig.json,
// through RigMaskStore; M4), Steering wheel (M7), Headset menu (its state; M5), Run log. The UI thread only draws
// and reacts to buttons and hotkeys; the system status comes from StatusWorker.
//
// It also carries out the headset menu's actions (MenuActions), the same ones the window
// and the hotkeys have.
#pragma once

#include "BenchProcess.h"
#include "ConfigStore.h"
#include "GameProfiles.h"
#include "HeadsetMenuWin.h"
#include "LauncherLogic.h"
#include "RigMaskPanelConfig.h"
#include "RigMaskStore.h"
#include "MaskHotkeys.h"
#include "MaskSwitchStore.h"
#include "ButtonMapping.h"
#include "PicturePanel.h"
#include "RecenterHotkey.h"
#include "RigProfiles.h"
#include "SettingsPicker.h"
#include "SetupCheck.h"
#include "StatusWorker.h"
#include "TestMaskFile.h"
#include "TestMaskPanelConfig.h"
#include "PipelineConfig.h"
#include "WheelReader.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct ImFont;
struct ID3D11Device;
struct ID3D11DeviceContext;

namespace srxr::frontend {

// Build identity, from the compile definitions SRXR_LAUNCHER_VERSION, SRXR_BUILD_COMMIT
// and SRXR_BUILD_BRANCH (CMake cache variables, default "local").
struct BuildIdentity {
    std::string version;
    std::string commit;
    std::string branch;
};
BuildIdentity buildIdentity();

class LauncherApp : private menu::MenuActions {
public:
    LauncherApp(void* hwnd, LauncherPaths paths);
    ~LauncherApp() override;
    LauncherApp(const LauncherApp&) = delete;
    LauncherApp& operator=(const LauncherApp&) = delete;

    void setHeadlineFont(ImFont* font) { headlineFont_ = font; }

    // Starts the headset menu on this device, which must be the graphics adapter the game
    // uses and must outlive the app. Without it, or with a bad headsetMenu section, there is
    // no menu and the rest works.
    void startHeadsetMenu(ID3D11Device* device, ID3D11DeviceContext* context);

    // The picture panel shows its picture with this device, which must outlive the app.
    void setDevice(ID3D11Device* device);

    // Once per turn of the main loop, whether the window is drawn or not: keeps the headset
    // menu up to date and writes rig.json when that is due.
    void tick(bool windowDrawn);
    // How long the main loop may sleep between ticks while nothing is drawn.
    unsigned int idleWaitMs() const;

    // Draws the whole window into the current ImGui frame, filling the viewport.
    void draw();

    // A WM_HOTKEY with this id, straight from the window procedure: nothing is drawn while
    // the window is minimised, hidden or dragged, so what it calls uses no ImGui. False
    // when the id isn't one of the launcher's.
    bool onHotkey(int id);

    // The recenter action: asks the layer to recenter by replacing recenter.request, and
    // sends the bench's own recentre key when a bench this launcher started runs. Each
    // is tried whatever the other does; the time and each error are recorded. It doesn't
    // know what triggered it (the hotkey, the button). UI thread only.
    void requestRecenter();

    // The mask action: switches one group on or off in mask-switches.cfg, which the game
    // layer reads, and sends the bench its own key for that mask when a bench this
    // launcher started runs. When the file can't be written, the state shown stays as it
    // was. It doesn't know what triggered it (a hotkey, a checkbox). UI thread only.
    void toggleMaskGroup(maskswitch::MaskGroup group);

    // Does what the keys and buttons of input.json's actions ask for (M8c). No ImGui, as onHotkey.
    void onButtons();

    // Gives every hotkey back to Windows, while the window still exists. Safe to call twice.
    void releaseHotkeys();

private:
    // WM_HOTKEY ids: per window, so any fixed values that differ do.
    static constexpr int kRecenterHotkeyId = 1;
    static constexpr int kFirstMaskHotkeyId = 2;  // 2, 3, 4: cabin, wheel, button box
    // 10 to 15: the headset menu's (HeadsetMenuWin::kFirstHotkeyId).
    static constexpr int maskHotkeyId(maskswitch::MaskGroup group) { return kFirstMaskHotkeyId + static_cast<int>(group); }

    void drawStatus(const StatusSnapshot& s);
    void drawRegistration(const StatusSnapshot& s);
    void drawBench(const StatusSnapshot& s);
    void drawRecenter();
    void drawMasks();
    void drawTestMask();  // "Layer mode (test-mask.cfg)": the mode key only since M4
    void drawSetup();     // "Setup": what is saved and what is missing (M8b)
    void drawRigMasks();  // "Masks (rig.json)"
    // Buttons that open the profile window for a rig, wheel, button box or mask, and the window.
    enum class ProfileKind { Rig, Wheel, ButtonBox, Mask };
    enum class ProfileAction { Add, Rename, Remove };
    void drawProfileButtons(ProfileKind kind, const std::string& id, const std::string& name);
    bool drawProfileWindow();       // true: rig.json changed
    std::string applyProfileEdit();  // why it can't be done; empty: done
    void drawWheel();     // "Steering wheel"
    void drawButtons();   // "Buttons and keys" (M8c)
    void drawHeadsetMenu();
    void drawSettings();  // "All settings": every file, as its schema says (M18)
    void drawRunLog(const StatusSnapshot& s);
    void startBench(const StatusSnapshot& s, LayerMode mode);
    void writeRunLog(const StatusSnapshot& s, const std::vector<std::string>& acceptedWarnings);
    void applyPaths();
    void registerMaskHotkeys(const std::filesystem::path& dataRoot);
    void readTestMaskFile();   // (re)reads test-mask.cfg into the sliders, dropping unwritten changes
    bool writeTestMaskFile();  // merges the sliders' values into test-mask.cfg now; false when it failed
    void reloadRigFile();      // (re)reads rig.json into the editor, dropping unwritten changes
    menu::MenuMessage writeRigIfDue();  // what the headset menu should say about it; empty: nothing
    void drawGames();
    menu::MenuMessage toggleDesktop();  // M12b
    void refreshMenuFiles();   // picks up changes made to the menu's files outside the launcher
    // toggleMaskGroup, or to a given state (then the bench gets its key only when that changed the file).
    void switchMaskGroup(maskswitch::MaskGroup group, std::optional<bool> on);
    void switchOutlines(bool on);
    void switchHands(bool on);

    // MenuActions: the headset menu.
    menu::KnownSwitches switches() const override;
    menu::RigMasks rigMasks() const override;
    menu::MenuMessage setMask(maskswitch::MaskGroup group, bool on) override;
    menu::MenuMessage setOutlines(bool on) override;
    menu::MenuMessage recenter() override;
    menu::MenuMessage moveMask(const std::string& key, const std::string& name, menu::Axis axis, double metres) override;
    menu::MenuMessage moveAllMasks(menu::Axis axis, double metres) override;
    menu::MenuMessage turnMask(const std::string& key, const std::string& name, menu::Angle angle, double degrees) override;
    std::string keysText(const menu::KeysFor& what) const override;
    bool askingForKey() const override { return learnFor_ && learnFor_->fromMenu; }
    menu::MenuMessage askForKey(const menu::KeysFor& what) override;
    void stopAskingForKey() override { stopLearning(); }
    menu::MenuMessage removeKeys(const menu::KeysFor& what) override;
    menu::MenuMessage afterMove(const std::string& name, menu::Axis axis, double metres);

    void* hwnd_;
    LauncherPaths paths_;
    BuildIdentity build_;
    ImFont* headlineFont_ = nullptr;

    // Editable paths (UTF-8) and bench arguments.
    std::string manifestText_;
    std::string benchExeText_;
    std::string benchArguments_;
    bool loaderDebug_ = false;
    bool benchExeFound_ = false;

    StatusWorker worker_;
    BenchProcess bench_;

    std::string registrationError_;
    std::string registrationInfo_;
    std::string benchError_;
    std::vector<std::string> benchWarnings_;
    std::string benchInfo_;

    // Run log.
    std::string varjoBaseText_;
    bool varjoBaseEdited_ = false;
    double warmupS_ = 5.0;
    std::vector<std::string> pendingRunLogWarnings_;  // non-empty: waiting for a confirm click
    struct RunLogResult {
        std::filesystem::path file;
        bool pass = false;
        std::vector<std::string> reasons;
    };
    std::optional<RunLogResult> runLog_;
    std::string runLogError_;

    // The recenter action (requestRecenter).
    std::filesystem::path recenterFile_;  // <dataRoot>\SimRacingXR\config\recenter.request
    std::uint64_t recenterCounter_ = 0;   // requests tried since the launcher started
    std::string recenterInfo_;            // the last request that was sent: when and where to
    std::string recenterWriteError_;      // the last request didn't reach the request file
    std::string recenterBenchError_;      // the last request didn't reach the bench

    // Its hotkey, from launcher.json's recenter section.
    recenter::ConfigLoad recenterConfig_;
    bool recenterHotkeyActive_ = false;
    std::string recenterHotkeyError_;  // why there is no hotkey

    // The mask action (toggleMaskGroup). The store holds the state in the file.
    maskswitch::MaskSwitchStore maskStore_;
    double maskRefreshS_ = 0.0;   // ImGui time of the next look at the file, while the section is drawn
    std::string maskInfo_;        // what the last switch did, and when
    std::string maskWriteError_;  // the last switch didn't reach the file
    std::string maskBenchError_;  // the last switch didn't reach the bench

    // Its hotkeys, from launcher.json's maskHotkeys section, in the order of kMaskGroups.
    maskswitch::HotkeysLoad maskHotkeys_;
    std::array<bool, maskswitch::kMaskGroups.size()> maskHotkeyActive_{};

    // Test mask (M3): ranges and defaults from launcher.json's testMaskPanel section,
    // the sliders' state, and test-mask.cfg.
    testmask::PanelConfigLoad testMaskConfig_;
    std::filesystem::path testMaskFile_;  // <dataRoot>\SimRacingXR\config\test-mask.cfg
    testmask::PanelState testMask_;
    testmask::WriteThrottle testMaskThrottle_;
    bool testMaskFileExists_ = false;
    std::string testMaskReadError_;   // non-empty: the file doesn't parse; the sliders show the defaults
    std::vector<std::string> testMaskReadWarnings_;  // keys the launcher doesn't know, from the last read
    std::string testMaskWriteError_;
    std::string testMaskInfo_;

    // What the layer says about the rig's centre (layer-state.json, M5).
    menu::LayerStateReader layerState_;
    std::int64_t layerStateMs_ = 0;  // the next look at the file
    void readLayerState();
    void addListedGames(std::vector<std::string>& processes) const;  // the ones switched on in games.json
    std::string activeRecenterKey() const;  // empty: none

    // Masks (rig.json, M4): limits from rig.schema.json, ranges from launcher.json's
    // rigMaskPanel section, the config folder the layer reads (ConfigStore, no fallback),
    // and the file with its editor, which the headset menu uses too.
    rigmask::RigLimitsResult rigLimits_;
    rigmask::RigPanelConfigLoad rigPanel_;
    config::ConfigFolder rigFolder_;
    std::optional<rigmask::RigMaskStore> rigStore_;  // <LOCALAPPDATA>\SimRacingXR\config\rig.json; nullopt: see the three above
    bool rigDragging_ = false;             // a slider of the panel is held
    std::vector<std::string> rigNotices_;  // clamps of the last edit that had any
    std::string rigError_;                 // Replace with defaults failed, or calibration.json didn't follow
    std::string rigInfo_;

    // The steering wheel (M7), read on a thread of its own from the start to the end.
    struct ProfileEdit {
        ProfileKind kind = ProfileKind::Rig;
        ProfileAction action = ProfileAction::Add;
        std::string id;    // Rename, Remove
        std::string name;  // as typed
        int from = 0;      // Add: 0 is the built-in one, then profileSources_
        int owner = 0;     // Add a mask: config::MaskOwner
        int shape = 0;     // Add a mask: config::MaskShape
        std::string error;
    };
    ProfileEdit profileEdit_;
    std::vector<profiles::DeviceRef> profileSources_;  // a rig has no id
    bool openProfileWindow_ = false;

    setup::Report setupReport_;
    std::int64_t setupRefreshMs_ = 0;  // the next look at the files

    void updateWheel();                       // the files and the fitted wheel, for the thread
    std::array<std::string, 2> fittedWheel() const;  // the active rig's and its wheel's id; empty: none
    std::optional<wheelinput::WheelSettingsStore> wheelStore_;
    std::unique_ptr<wheelinput::WheelThread> wheel_;
    config::PipelineLoad pipeline_;  // pipeline.json as it was when the launcher started
    std::int64_t wheelRefreshMs_ = 0;  // the next look at the files
    double wheelRangeDeg_ = 0.0;       // the field, while it is edited
    bool wheelRangeEdited_ = false;
    std::string wheelError_;           // a setting wasn't saved

    // input.json's actions (M8c, SR-18): what is listened for, and the row being added.
    void updateButtons();  // starts the listener, or gives it what the files say now
    void runAction(const config::Binding& binding);
    void say(const std::string& text, bool failed);  // in the window and, when open, the headset menu
    void saveActions(std::vector<config::Binding> actions);
    // The next key or button pressed gets this action (M23).
    struct LearnFor {
        config::InputAction action = config::InputAction::Mask;
        std::string mask;
        bool fromMenu = false;  // asked in the headset, else in the window
    };
    void learnFor(config::InputAction action, const std::string& mask, bool fromMenu);
    void stopLearning();
    void takeLearnedInput();
    void drawInputsOf(config::InputAction action, const std::string& mask);  // what it has, Remove, and the button to add one
    std::vector<buttons::ReservedKey> reservedKeys() const;
    buttons::Mapping mapping_;
    std::vector<std::string> buttonGames_;  // process names
    std::string buttonGamesError_;
    bool buttonGamesRead_ = false;
    std::unique_ptr<buttons::ButtonThread> buttons_;
    config::Binding newAction_;
    std::optional<LearnFor> learnFor_;
    std::int64_t learnSeenMs_ = 0;  // when "Press it now" was last drawn, or the menu asked
    std::optional<rigmask::MaskRef> lightFor_;  // the mask whose button is asked for (M17)
    std::string buttonError_;
    std::string buttonInfo_;  // the last action
    bool buttonFailed_ = false;
    // "Find in a picture" (M7b).
    std::unique_ptr<picture::PicturePanel> picturePanel_;
    bool useSizeFromPicture(detection::PartKind kind, double widthM, double heightM, std::string& error);

    // Every setting (M18). The draft is what the window shows; only Save writes it.
    void openDraft();
    bool drawField(const editor::Field& field);  // true: the draft changed
    std::optional<editor::SettingsStore> settings_;
    std::size_t draftFile_ = 0;  // in settingsFiles()
    editor::SettingsStore::Opened draftOpened_;
    config::json::Value draft_;
    std::vector<editor::Field> draftFields_;
    bool draftChanged_ = false;
    std::string draftProblem_;  // why the draft can't be saved
    std::string draftInfo_;
    std::int64_t draftRefreshMs_ = 0;

    // A wheel or button box to and from a file, and the last rim measurement undone (M18).
    enum class FileJob { None, ExportWheel, ExportButtonBox, Import, UndoCalibration };
    void runFileJob(FileJob job);  // between two frames: Windows' file window blocks
    void undoCalibration();
    FileJob fileJob_ = FileJob::None;
    bool undoThere_ = false;  // kCalibrationUndoFileName exists

    std::optional<menu::ChoiceText> otherText(menu::MenuLine line) override;
    menu::MenuMessage changeOther(menu::MenuLine line, int step) override;
    std::optional<editor::SettingsPicker> picker_;

    // The headset menu (M5): launcher.json's headsetMenu section and its games.
    // Games (M13): games.json, read again once a second while the section is open.
    openxr::GamesLoad games_;
    std::string gamesError_;
    std::int64_t gamesRefreshMs_ = 0;
    menu::MenuConfig menuConfig_;
    menu::DesktopConfig desktopConfig_;
    std::string menuOff_;  // why there is no menu
    std::unique_ptr<menu::HeadsetMenuWin> menu_;
    std::int64_t menuRefreshMs_ = 0;  // the next look at the files while the menu is open
};

}  // namespace srxr::frontend
