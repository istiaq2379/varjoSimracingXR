// ButtonMapping: keys, wheel buttons and button box buttons that do something in a game
// (M8c; UR-14, SR-18, IF-11; UT-37). Owner: frontend-dev.
//
// Portable C++17; Windows is behind ButtonInputs (DirectInput and the key state in
// ButtonInputsWin.h, a fake in the tests). It only looks at what is pressed, in the
// launcher's process: nothing is registered, hooked or kept from the game.
//
//  - makeMapping turns input.json's actions into what is listened for. One input has one
//    action: a key SimRacingXR already uses, or one written twice, is refused by name.
//  - ButtonListener does one look at a time and returns what was pressed since the last.
//  - ButtonThread runs it on a thread of its own, so a slow window misses no press.
#pragma once

#include "InputConfig.h"
#include "RecenterHotkey.h"
#include "RigConfig.h"
#include "WheelShare.h"

#include <atomic>
#include <bitset>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace srxr::frontend::buttons {

// A key with another job: "Ctrl+Alt+Home", "the recenter key".
struct ReservedKey {
    recenter::Hotkey hotkey;
    std::string what;
};

struct MappedInput {
    config::Binding binding;
    std::optional<recenter::Hotkey> hotkey;  // nullopt: a button
};
bool operator==(const MappedInput& a, const MappedInput& b);

struct Mapping {
    std::vector<MappedInput> inputs;
    std::vector<std::string> problems;  // what isn't listened for, and why
};
Mapping makeMapping(const std::vector<config::Binding>& actions, const std::vector<ReservedKey>& reserved);

// Setting them one by one (M23). mask: the mask's id for InputAction::Mask, else empty.
std::string actionText(const config::Binding& binding);  // "desktop", "mask gloves"
std::string inputsText(const std::vector<config::Binding>& actions, config::InputAction action, const std::string& mask);  // "Ctrl+F5, button 7 of Box"
// False, with error set and actions unchanged, when the key or button has another job.
bool addInput(std::vector<config::Binding>& actions, const config::Binding& binding, const std::vector<ReservedKey>& reserved, std::string& error);
std::size_t removeInputs(std::vector<config::Binding>& actions, config::InputAction action, const std::string& mask);  // how many

// Two controllers of one name: the second becomes "name #2", in Windows' order.
std::vector<std::string> distinctNames(const std::vector<std::string>& names);

inline constexpr std::size_t kMaxButtons = 128;  // what DirectInput reports at most
using ButtonStates = std::bitset<kMaxButtons>;   // button 1 is bit 0

// One game controller, open. Must not throw.
class Controller {
public:
    virtual ~Controller() = default;
    virtual bool read(ButtonStates& states, std::string& error) = 0;
};

// One thread at a time. Must not throw.
class ButtonInputs {
public:
    virtual ~ButtonInputs() = default;
    virtual std::vector<std::string> list(std::string& error) = 0;  // the attached controllers
    virtual std::unique_ptr<Controller> open(std::size_t index, std::string& error) = 0;  // of the last list
    virtual bool keyDown(std::uint32_t virtualKey) = 0;
    virtual std::string frontProcess() = 0;  // "iRacingSim64DX11.exe"; empty: unknown
    virtual void wait(int ms) = 0;
};

struct ListenSettings {
    std::vector<MappedInput> inputs;
    std::vector<std::string> games;  // process names; keys count only while one is in front
    int pollMs = 0;
    bool learn = false;  // listen to every controller, and report the next button instead of its action
    std::vector<config::MaskButton> lights;  // the buttons that light a mask (M17)
    bool learnKeys = false;  // while learning: a key counts too, whatever window is in front
};

// The buttons of the masks in use: the active rig's, its wheel's and its button box's that are on.
std::vector<config::MaskButton> lightButtons(const config::RigConfig& rig);

struct LearnedButton {
    std::string device;
    int button = 0;
    std::string key;  // "Ctrl+F5" instead of the two above
};

struct ListenStatus {
    std::vector<std::string> controllers;  // at the last look
    std::vector<std::string> missing;      // mapped ones that aren't there or can't be read, with the cause
    std::string error;                     // why nothing is listened to
    std::string lightError;                // why no button lights a mask in the game
};

class ButtonListener {
public:
    static constexpr std::int64_t kRetryNs = 2000000000;  // fixed mechanics, as WheelReader's
    static constexpr std::int64_t kShortestLightNs = 250000000;  // a quick tap is still seen

    explicit ButtonListener(ButtonInputs& inputs) : inputs_(inputs) {}

    void use(const ListenSettings& settings);
    // What was pressed since the last step. A button or key that is already down when it is
    // first looked at isn't a press.
    std::vector<config::Binding> step(std::int64_t steadyNs);
    // The button pressed while learning; once.
    std::optional<LearnedButton> takeLearned();
    // The settings' lights that are held at the last step, or were kShortestLightNs ago.
    wheel::PressedButtons lit() const { return lit_; }
    const ListenStatus& status() const { return status_; }

private:
    struct Open {
        std::string name;
        std::unique_ptr<Controller> controller;
        std::optional<ButtonStates> last;
    };
    bool wanted(const std::string& name) const;
    void connect(std::int64_t steadyNs);
    void stepKeys(std::vector<config::Binding>& pressed);
    void learnKey();
    std::uint32_t modifiersDown();
    void stepLights(std::int64_t steadyNs);

    ButtonInputs& inputs_;
    ListenSettings settings_;
    std::vector<Open> open_;
    std::vector<std::optional<bool>> keysDown_;  // by settings_.inputs
    std::vector<std::optional<std::int64_t>> lightUntilNs_;  // by settings_.lights
    wheel::PressedButtons lit_{};
    std::optional<std::int64_t> lastTryNs_;
    std::optional<LearnedButton> learned_;
    std::optional<std::bitset<256>> learnKeysDown_;  // by virtual key
    ListenStatus status_;
};

class ButtonThread {
public:
    // make is called on the thread; nullptr ends it, and status says why. notify is called on
    // the thread when take or takeLearned has something. makeShare, also called on it, is where
    // the layer reads which masks are lit; without it none is.
    using MakeShare = std::function<std::unique_ptr<wheel::WheelShareOs>(panel::PanelError& error)>;
    ButtonThread(const ListenSettings& settings, std::function<std::unique_ptr<ButtonInputs>(std::string& error)> make,
                 std::function<void()> notify, MakeShare makeShare = nullptr);
    ~ButtonThread();
    ButtonThread(const ButtonThread&) = delete;
    ButtonThread& operator=(const ButtonThread&) = delete;

    void use(const ListenSettings& settings);
    std::vector<config::Binding> take();  // the presses, oldest first
    std::optional<LearnedButton> takeLearned();
    ListenStatus status() const;

private:
    void run(const std::function<std::unique_ptr<ButtonInputs>(std::string& error)>& make, const std::function<void()>& notify, const MakeShare& makeShare);

    mutable std::mutex mutex_;  // the four below
    ListenSettings settings_;
    std::vector<config::Binding> pressed_;
    std::optional<LearnedButton> learned_;
    ListenStatus status_;
    std::atomic<bool> stop_{false};
    std::thread thread_;  // last
};

}  // namespace srxr::frontend::buttons
