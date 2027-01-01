// ButtonMapping (M8c; SR-18, IF-11; UT-37).
#include "ButtonMapping.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

namespace srxr::frontend::buttons {

namespace {

// Windows' virtual-key codes.
constexpr std::uint32_t kVkShift = 0x10;
constexpr std::uint32_t kVkControl = 0x11;
constexpr std::uint32_t kVkMenu = 0x12;
constexpr std::uint32_t kVkLeftWin = 0x5B;
constexpr std::uint32_t kVkRightWin = 0x5C;

constexpr int kIdleMs = 100;              // nothing to listen for; fixed mechanics, not a setting
constexpr std::size_t kMaxWaiting = 64;   // presses nobody took: the window hangs

bool sameProcess(const std::string& a, const std::string& b)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return lower(x) == lower(y); });
}

}  // namespace

bool operator==(const MappedInput& a, const MappedInput& b) { return a.binding == b.binding && a.hotkey == b.hotkey; }

Mapping makeMapping(const std::vector<config::Binding>& actions, const std::vector<ReservedKey>& reserved)
{
    Mapping mapping;
    for (const config::Binding& binding : actions) {
        MappedInput input{binding, std::nullopt};
        std::string problem;
        if (!binding.key.empty()) {
            recenter::Hotkey hotkey;
            if (recenter::parseHotkey(binding.key, recenter::PlainKeys::Allowed, hotkey, problem)) {
                input.hotkey = hotkey;
                for (const ReservedKey& r : reserved) {
                    if (r.hotkey == hotkey && problem.empty()) {
                        problem = "is already " + r.what;
                    }
                }
            }
        }
        for (const MappedInput& other : mapping.inputs) {
            const bool same = input.hotkey ? other.hotkey == input.hotkey
                                           : !other.hotkey && other.binding.device == binding.device && other.binding.button == binding.button;
            if (problem.empty() && same) {
                problem = "is already used for " + actionText(other.binding);
            }
        }
        if (problem.empty()) {
            mapping.inputs.push_back(std::move(input));
        } else {
            mapping.problems.push_back(config::describeInput(binding) + " for " + config::toString(binding.action) + ": " + problem);
        }
    }
    return mapping;
}

std::string actionText(const config::Binding& binding)
{
    return std::string(config::toString(binding.action)) + (binding.mask.empty() ? "" : " " + binding.mask);
}

std::string inputsText(const std::vector<config::Binding>& actions, config::InputAction action, const std::string& mask)
{
    std::string text;
    for (const config::Binding& binding : actions) {
        if (binding.action == action && binding.mask == mask) {
            text += (text.empty() ? "" : ", ") + config::describeInput(binding);
        }
    }
    return text;
}

bool addInput(std::vector<config::Binding>& actions, const config::Binding& binding, const std::vector<ReservedKey>& reserved, std::string& error)
{
    std::vector<config::Binding> next = actions;
    next.push_back(binding);
    const Mapping mapping = makeMapping(next, reserved);
    if (mapping.problems.size() > makeMapping(actions, reserved).problems.size()) {
        error = mapping.problems.back();
        return false;
    }
    actions = std::move(next);
    return true;
}

std::size_t removeInputs(std::vector<config::Binding>& actions, config::InputAction action, const std::string& mask)
{
    const std::size_t before = actions.size();
    actions.erase(std::remove_if(actions.begin(), actions.end(), [&](const config::Binding& b) { return b.action == action && b.mask == mask; }),
                  actions.end());
    return before - actions.size();
}

std::vector<config::MaskButton> lightButtons(const config::RigConfig& rig)
{
    std::vector<config::MaskButton> out;
    for (const config::ActiveMask& mask : config::activeMasks(rig).masks) {
        if (mask.button && std::find(out.begin(), out.end(), *mask.button) == out.end()) {
            out.push_back(*mask.button);
        }
    }
    return out;
}

std::vector<std::string> distinctNames(const std::vector<std::string>& names)
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto before = std::count(names.begin(), names.begin() + static_cast<std::ptrdiff_t>(i), names[i]);
        out.push_back(before == 0 ? names[i] : names[i] + " #" + std::to_string(before + 1));
    }
    return out;
}

// ---- ButtonListener ------------------------------------------------------------------------

void ButtonListener::use(const ListenSettings& settings)
{
    const bool inputsChanged = !(settings.inputs == settings_.inputs);
    const bool learnChanged = settings.learn != settings_.learn || settings.learnKeys != settings_.learnKeys;
    const bool lightsChanged = !(settings.lights == settings_.lights);
    settings_ = settings;
    if (lightsChanged) {
        lightUntilNs_.assign(settings_.lights.size(), std::nullopt);
    }
    if (inputsChanged) {
        keysDown_.assign(settings_.inputs.size(), std::nullopt);
    }
    if (learnChanged) {
        learned_.reset();
        learnKeysDown_.reset();
    }
    if (inputsChanged || learnChanged || lightsChanged) {
        open_.erase(std::remove_if(open_.begin(), open_.end(), [this](const Open& o) { return !wanted(o.name); }), open_.end());
        lastTryNs_.reset();  // look now
    }
}

bool ButtonListener::wanted(const std::string& name) const
{
    return settings_.learn || std::any_of(settings_.inputs.begin(), settings_.inputs.end(), [&](const MappedInput& input) {
               return !input.hotkey && input.binding.device == name;
           }) ||
           std::any_of(settings_.lights.begin(), settings_.lights.end(), [&](const config::MaskButton& light) { return light.device == name; });
}

void ButtonListener::connect(std::int64_t steadyNs)
{
    const auto isOpen = [this](const std::string& name) {
        return std::any_of(open_.begin(), open_.end(), [&](const Open& o) { return o.name == name; });
    };
    bool needed = settings_.learn;  // one may be plugged in meanwhile
    for (const MappedInput& input : settings_.inputs) {
        needed |= !input.hotkey && !isOpen(input.binding.device);
    }
    for (const config::MaskButton& light : settings_.lights) {
        needed |= !isOpen(light.device);
    }
    if (!needed) {
        status_.missing.clear();
        return;
    }
    if (lastTryNs_ && steadyNs - *lastTryNs_ < kRetryNs) {
        return;
    }
    lastTryNs_ = steadyNs;
    status_.error.clear();
    status_.missing.clear();
    std::vector<std::string> controllers = distinctNames(inputs_.list(status_.error));
    if (controllers != status_.controllers) {
        open_.clear();  // of two with one name, the one that is left has the other's name now
    }
    status_.controllers = std::move(controllers);
    for (std::size_t i = 0; i < status_.controllers.size(); ++i) {
        const std::string& name = status_.controllers[i];
        if (!wanted(name) || isOpen(name)) {
            continue;
        }
        std::string error;
        if (std::unique_ptr<Controller> controller = inputs_.open(i, error)) {
            open_.push_back({name, std::move(controller), std::nullopt});
        } else {
            status_.missing.push_back(name + ": " + error);
        }
    }
    std::vector<std::string> names;
    for (const MappedInput& input : settings_.inputs) {
        if (!input.hotkey) {
            names.push_back(input.binding.device);
        }
    }
    for (const config::MaskButton& light : settings_.lights) {
        names.push_back(light.device);
    }
    for (const std::string& name : names) {
        const std::string text = name + ": not connected";
        if (std::find(status_.controllers.begin(), status_.controllers.end(), name) == status_.controllers.end() &&
            std::find(status_.missing.begin(), status_.missing.end(), text) == status_.missing.end()) {
            status_.missing.push_back(text);
        }
    }
}

void ButtonListener::stepKeys(std::vector<config::Binding>& pressed)
{
    const bool any = std::any_of(settings_.inputs.begin(), settings_.inputs.end(), [](const MappedInput& i) { return i.hotkey.has_value(); });
    if (!any) {
        return;
    }
    const std::string front = inputs_.frontProcess();
    if (!std::any_of(settings_.games.begin(), settings_.games.end(), [&](const std::string& game) { return sameProcess(game, front); })) {
        keysDown_.assign(settings_.inputs.size(), std::nullopt);  // not looked at: not a press when it is still down later
        return;
    }
    const std::uint32_t modifiers = modifiersDown();
    for (std::size_t i = 0; i < settings_.inputs.size(); ++i) {
        const MappedInput& input = settings_.inputs[i];
        if (!input.hotkey) {
            continue;
        }
        // The key itself goes down, with exactly these modifiers: letting go of Ctrl in
        // Ctrl+F5 isn't a press of F5.
        const bool down = inputs_.keyDown(input.hotkey->virtualKey);
        if (down && keysDown_[i] == false && modifiers == input.hotkey->modifiers) {
            pressed.push_back(input.binding);
        }
        keysDown_[i] = down;
    }
}

std::uint32_t ButtonListener::modifiersDown()
{
    std::uint32_t modifiers = 0;
    modifiers |= inputs_.keyDown(kVkControl) ? recenter::kModCtrl : 0;
    modifiers |= inputs_.keyDown(kVkMenu) ? recenter::kModAlt : 0;
    modifiers |= inputs_.keyDown(kVkShift) ? recenter::kModShift : 0;
    modifiers |= inputs_.keyDown(kVkLeftWin) || inputs_.keyDown(kVkRightWin) ? recenter::kModWin : 0;
    return modifiers;
}

// A key that is already down when learning starts isn't a press. Space alone works the
// launcher's own buttons, so it can only be typed in.
void ButtonListener::learnKey()
{
    const std::uint32_t modifiers = modifiersDown();
    const bool first = !learnKeysDown_;
    std::bitset<256> now;
    for (std::uint32_t key = 0x20; key < now.size(); ++key) {
        const std::string name = recenter::toString({modifiers, key});
        if (name.empty() || !inputs_.keyDown(key)) {
            continue;
        }
        now.set(key);
        recenter::Hotkey hotkey;
        std::string error;
        if (!first && !(*learnKeysDown_)[key] && !learned_ && name != "Space" &&
            recenter::parseHotkey(name, recenter::PlainKeys::Allowed, hotkey, error)) {
            learned_ = LearnedButton{{}, 0, name};
        }
    }
    learnKeysDown_ = now;
}

std::vector<config::Binding> ButtonListener::step(std::int64_t steadyNs)
{
    std::vector<config::Binding> pressed;
    connect(steadyNs);
    for (std::size_t k = 0; k < open_.size();) {
        Open& device = open_[k];
        ButtonStates now;
        std::string error;
        if (!device.controller->read(now, error)) {
            status_.missing.push_back(device.name + ": " + error);
            open_.erase(open_.begin() + static_cast<std::ptrdiff_t>(k));
            lastTryNs_ = steadyNs;  // again after kRetryNs
            continue;
        }
        const ButtonStates went = device.last ? now & ~*device.last : ButtonStates();
        device.last = now;
        ++k;
        if (went.none()) {
            continue;
        }
        if (settings_.learn) {
            for (std::size_t b = 0; b < kMaxButtons && !learned_; ++b) {
                if (went[b]) {
                    learned_ = LearnedButton{device.name, static_cast<int>(b) + 1};
                }
            }
            continue;
        }
        for (const MappedInput& input : settings_.inputs) {
            const int button = input.binding.button;
            if (!input.hotkey && input.binding.device == device.name && button >= 1 && button <= static_cast<int>(kMaxButtons) &&
                went[static_cast<std::size_t>(button - 1)]) {
                pressed.push_back(input.binding);
            }
        }
    }
    if (!settings_.learn) {
        stepKeys(pressed);
    } else if (settings_.learnKeys) {
        learnKey();
    }
    stepLights(steadyNs);
    return pressed;
}

void ButtonListener::stepLights(std::int64_t steadyNs)
{
    lit_ = {};
    std::size_t count = 0;
    for (std::size_t i = 0; i < settings_.lights.size(); ++i) {
        const config::MaskButton& light = settings_.lights[i];
        const auto device = std::find_if(open_.begin(), open_.end(), [&](const Open& o) { return o.name == light.device; });
        const bool held = device != open_.end() && device->last && light.button >= 1 && light.button <= static_cast<int>(kMaxButtons) &&
                          (*device->last)[static_cast<std::size_t>(light.button - 1)];
        std::optional<std::int64_t>& until = lightUntilNs_[i];
        if (held && !until) {
            until = steadyNs + kShortestLightNs;
        } else if (!held && until && steadyNs >= *until) {
            until.reset();
        }
        if (until && count < lit_.size()) {
            lit_[count++] = wheel::buttonKey(light.device, light.button);
        }
    }
}

std::optional<LearnedButton> ButtonListener::takeLearned() { return std::exchange(learned_, std::nullopt); }

// ---- ButtonThread --------------------------------------------------------------------------

ButtonThread::ButtonThread(const ListenSettings& settings, std::function<std::unique_ptr<ButtonInputs>(std::string& error)> make,
                           std::function<void()> notify, MakeShare makeShare)
    : settings_(settings)
{
    thread_ = std::thread([this, make = std::move(make), notify = std::move(notify), makeShare = std::move(makeShare)] {
        try {
            run(make, notify, makeShare);
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = ListenStatus{};
            status_.error = std::string("listening for buttons stopped: ") + e.what();
        }
    });
}

ButtonThread::~ButtonThread()
{
    stop_ = true;
    thread_.join();
}

void ButtonThread::use(const ListenSettings& settings)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (settings.learn != settings_.learn || settings.learnKeys != settings_.learnKeys) {
        learned_.reset();
    }
    settings_ = settings;
}

std::vector<config::Binding> ButtonThread::take()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(pressed_, {});
}

std::optional<LearnedButton> ButtonThread::takeLearned()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(learned_, std::nullopt);
}

ListenStatus ButtonThread::status() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void ButtonThread::run(const std::function<std::unique_ptr<ButtonInputs>(std::string& error)>& make, const std::function<void()>& notify,
                       const MakeShare& makeShare)
{
    std::string error;
    const std::unique_ptr<ButtonInputs> inputs = make(error);
    if (!inputs) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.error = error;
        return;
    }
    panel::PanelError shareError;
    const std::unique_ptr<wheel::WheelShareOs> share = makeShare ? makeShare(shareError) : nullptr;
    std::optional<wheel::WheelShareWriter> writer;
    if (share) {
        writer.emplace(*share);
        writer->start(shareError);
    }
    std::int64_t lastNs = 0;
    ButtonListener listener(*inputs);
    while (!stop_) {
        ListenSettings settings;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            settings = settings_;
        }
        listener.use(settings);
        const std::int64_t now =
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        std::vector<config::Binding> pressed = listener.step(now);
        lastNs = now;
        if (writer) {
            writer->publishButtons(listener.lit(), now);
        }
        std::optional<LearnedButton> learned = listener.takeLearned();
        const bool news = !pressed.empty() || learned;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (config::Binding& binding : pressed) {
                if (pressed_.size() < kMaxWaiting) {
                    pressed_.push_back(std::move(binding));
                }
            }
            if (learned && settings_.learn) {
                learned_ = std::move(learned);
            }
            status_ = listener.status();
            status_.lightError = shareError.text;
        }
        if (news) {
            notify();
        }
        inputs->wait(settings.inputs.empty() && settings.lights.empty() && !settings.learn ? kIdleMs : std::max(1, settings.pollMs));
    }
    if (writer) {
        writer->publishButtons({}, lastNs);  // nothing stays lit without the launcher
    }
}

}  // namespace srxr::frontend::buttons
