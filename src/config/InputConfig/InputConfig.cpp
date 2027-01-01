// InputConfig: input.json (SR-03, SR-14, IF-03; UT-01, UT-10, UT-18).
#include "InputConfig.h"

#include "EmbeddedConfig.h"

#include <iterator>
#include <utility>

namespace srxr::config {

namespace {

constexpr WheelAxisName kAxes[] = {WheelAxisName::X,  WheelAxisName::Y,  WheelAxisName::Z,
                                   WheelAxisName::Rx, WheelAxisName::Ry, WheelAxisName::Rz};

const json::Value* member(const json::Value& object, const char* name, json::Type type)
{
    const json::Value* v = object.type == json::Type::Object ? object.find(name) : nullptr;
    return v != nullptr && v->type == type ? v : nullptr;
}

constexpr const char* kBenchNames[] = {
    "next_mask",
    "move",
    "turn",
    "size",
    "axis_x",
    "axis_y",
    "axis_z",
    "more",
    "less",
    "finer",
    "coarser",
    "mask_on_off",
    "with_wheel",
    "hands",
    "see_masks",
    "surroundings",
    "show_cabin",
    "show_wheel",
    "show_button_box",
    "measure_rim",
    "recenter",
    "passthrough",
    "view_offset",
    "add_anchor",
    "delete_anchors",
    "help",
};
static_assert(std::size(kBenchNames) == kBenchActions, "one name per action");

char plainKey(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return c == '=' ? '+' : c == '_' ? '-' : c == '\n' ? '\r' : c;
}

// 0: not a key.
char keyFromText(const std::string& text)
{
    if (text == "tab") {
        return '\t';
    }
    if (text == "space") {
        return ' ';
    }
    if (text == "enter") {
        return '\r';
    }
    return text.size() == 1 && text[0] > ' ' && text[0] < 127 ? plainKey(text[0]) : '\0';
}

bool benchFromJson(const json::Value& bench, BenchConfig& out, std::string& error)
{
    const auto number = [&bench](const char* name, double& value) {
        const json::Value* v = member(bench, name, json::Type::Number);
        value = v != nullptr ? v->number : 0.0;
        return v != nullptr;
    };
    double saveMs = 0.0;
    const json::Value* keys = member(bench, "keys", json::Type::Object);
    if (!number("move_step_m", out.moveStepM) || !number("turn_step_deg", out.turnStepDeg) || !number("pinch_reach_m", out.pinchReachM) ||
        !number("handle_m", out.handleM) || !number("save_ms", saveMs) || !(saveMs >= 1.0 && saveMs <= 60000.0) || keys == nullptr) {
        error = json::describeField("/bench", bench, "must have its steps, distances, save_ms and keys");
        return false;
    }
    out.saveMs = static_cast<int>(saveMs);
    for (std::size_t i = 0; i < kBenchActions; ++i) {
        const std::string field = std::string("/bench/keys/") + kBenchNames[i];
        const json::Value* key = member(*keys, kBenchNames[i], json::Type::String);
        out.keys[i] = key != nullptr ? keyFromText(key->text) : '\0';
        if (out.keys[i] == '\0') {
            error = json::describeField(field, key != nullptr ? *key : *keys, "must be one character, tab, space or enter");
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (out.keys[j] == out.keys[i]) {
                error = json::describeField(field, *key, "the key " + keyName(out.keys[i]) + " is already used by /bench/keys/" + kBenchNames[j]);
                return false;
            }
        }
    }
    return true;
}

constexpr const char* kActionNames[] = {"recenter", "cabin",   "wheel",      "button_box",     "all_masks",
                                       "mask",     "outline", "next_wheel", "next_button_box", "desktop"};
static_assert(std::size(kActionNames) == kInputActions, "one name per action");

bool bindingFromJson(const json::Value& item, const std::string& field, Binding& out, std::string& error)
{
    const auto text = [&item](const char* name) {
        const json::Value* v = member(item, name, json::Type::String);
        return v != nullptr ? v->text : std::string();
    };
    const std::string action = text("action");
    std::size_t index = 0;
    while (index < kInputActions && action != kActionNames[index]) {
        ++index;
    }
    if (index == kInputActions) {
        error = json::describeField(field + "/action", item, "is not an action");
        return false;
    }
    out.action = static_cast<InputAction>(index);
    out.mask = text("mask");
    out.key = text("key");
    out.device = text("device");
    const json::Value* button = member(item, "button", json::Type::Number);
    out.button = button != nullptr && button->number >= 1.0 && button->number <= 1000.0 ? static_cast<int>(button->number) : 0;
    if ((out.action == InputAction::Mask) == out.mask.empty()) {
        error = json::describeField(field, item, "needs \"mask\" for the action mask, and only for that one");
        return false;
    }
    const bool byButton = !out.device.empty() && out.button > 0;
    if (out.key.empty() ? !byButton : !out.device.empty() || button != nullptr) {
        error = json::describeField(field, item, "needs either \"key\", or \"device\" and \"button\"");
        return false;
    }
    return true;
}

bool checkInputDocument(const json::Value& document, std::string& error)
{
    InputConfig config;
    return inputFromJson(document, config, error);
}

}  // namespace

const char* toString(WheelAxisName axis)
{
    switch (axis) {
    case WheelAxisName::X: return "x";
    case WheelAxisName::Y: return "y";
    case WheelAxisName::Z: return "z";
    case WheelAxisName::Rx: return "rx";
    case WheelAxisName::Ry: return "ry";
    case WheelAxisName::Rz: return "rz";
    }
    return "?";
}

const char* toString(BenchAction action) { return kBenchNames[static_cast<std::size_t>(action)]; }

bool operator==(const BenchConfig& a, const BenchConfig& b)
{
    return a.moveStepM == b.moveStepM && a.turnStepDeg == b.turnStepDeg && a.pinchReachM == b.pinchReachM && a.handleM == b.handleM &&
           a.saveMs == b.saveMs && a.keys == b.keys;
}

std::optional<BenchAction> benchAction(const BenchConfig& bench, char typed)
{
    for (std::size_t i = 0; typed != '\0' && i < kBenchActions; ++i) {
        if (bench.keys[i] == plainKey(typed)) {
            return static_cast<BenchAction>(i);
        }
    }
    return std::nullopt;
}

std::string keyName(char key)
{
    return key == '\t' ? "Tab" : key == ' ' ? "Space" : key == '\r' ? "Enter" : std::string(1, key);
}

const char* toString(InputAction action) { return kActionNames[static_cast<std::size_t>(action)]; }

bool operator==(const Binding& a, const Binding& b)
{
    return a.action == b.action && a.mask == b.mask && a.key == b.key && a.device == b.device && a.button == b.button;
}

std::string describeInput(const Binding& binding)
{
    return !binding.key.empty() ? binding.key : "button " + std::to_string(binding.button) + " of " + binding.device;
}

bool operator==(const InputConfig& a, const InputConfig& b)
{
    return a.schemaRef == b.schemaRef && a.device == b.device && a.axis == b.axis && a.invert == b.invert && a.pollMs == b.pollMs &&
           a.actions == b.actions && a.bench == b.bench;
}

bool inputFromJson(const json::Value& document, InputConfig& out, std::string& error)
{
    error.clear();
    const json::Value* wheel = member(document, "wheel", json::Type::Object);
    const json::Value* axis = wheel != nullptr ? member(*wheel, "axis", json::Type::String) : nullptr;
    const json::Value* invert = wheel != nullptr ? member(*wheel, "invert", json::Type::Bool) : nullptr;
    const json::Value* poll = wheel != nullptr ? member(*wheel, "poll_ms", json::Type::Number) : nullptr;
    if (axis == nullptr || invert == nullptr || poll == nullptr || !(poll->number >= 1.0 && poll->number <= 1000.0)) {
        error = json::describeField("/wheel", document, "must have device, axis, invert and poll_ms");  // the schema names the field
        return false;
    }
    InputConfig config;
    bool known = false;
    for (const WheelAxisName name : kAxes) {
        if (axis->text == toString(name)) {
            config.axis = name;
            known = true;
        }
    }
    if (!known) {
        error = json::describeField("/wheel/axis", *axis, "is not an axis");
        return false;
    }
    if (const json::Value* schema = member(document, "$schema", json::Type::String)) {
        config.schemaRef = schema->text;
    }
    if (const json::Value* device = member(*wheel, "device", json::Type::String)) {
        config.device = device->text;
    }
    config.invert = invert->boolean;
    config.pollMs = static_cast<int>(poll->number);
    if (const json::Value* actions = member(document, "actions", json::Type::Array)) {
        for (std::size_t i = 0; i < actions->items.size(); ++i) {
            const std::string field = "/actions/" + std::to_string(i);
            Binding binding;
            if (!bindingFromJson(actions->items[i], field, binding, error)) {
                return false;
            }
            for (std::size_t j = 0; j < config.actions.size(); ++j) {
                const Binding& other = config.actions[j];
                if (other.key == binding.key && other.device == binding.device && other.button == binding.button) {
                    error = json::describeField(field, actions->items[i], describeInput(binding) + " is already used by /actions/" + std::to_string(j) +
                                                                              " (" + toString(other.action) + ")");
                    return false;
                }
            }
            config.actions.push_back(std::move(binding));
        }
    }
    if (const json::Value* bench = document.find("bench")) {
        config.bench.emplace();
        if (!benchFromJson(*bench, *config.bench, error)) {
            return false;
        }
    }
    out = std::move(config);
    return true;
}

std::string inputToJson(const InputConfig& config)
{
    json::Value root = json::Value::makeObject();
    if (!config.schemaRef.empty()) {
        root.add("$schema", json::Value::makeString(config.schemaRef));
    }
    root.add("version", json::Value::makeInteger(kInputFileVersion));
    json::Value& wheel = root.add("wheel", json::Value::makeObject());
    wheel.add("device", config.device ? json::Value::makeString(*config.device) : json::Value::makeNull());
    wheel.add("axis", json::Value::makeString(toString(config.axis)));
    wheel.add("invert", json::Value::makeBool(config.invert));
    wheel.add("poll_ms", json::Value::makeInteger(config.pollMs));
    if (!config.actions.empty()) {
        json::Value& actions = root.add("actions", json::Value::makeArray());
        for (const Binding& binding : config.actions) {
            json::Value item = json::Value::makeObject();
            item.add("action", json::Value::makeString(toString(binding.action)));
            if (!binding.mask.empty()) {
                item.add("mask", json::Value::makeString(binding.mask));
            }
            if (!binding.key.empty()) {
                item.add("key", json::Value::makeString(binding.key));
            } else {
                item.add("device", json::Value::makeString(binding.device));
                item.add("button", json::Value::makeInteger(binding.button));
            }
            actions.items.push_back(std::move(item));
        }
    }
    if (config.bench) {
        const BenchConfig& b = *config.bench;
        json::Value& bench = root.add("bench", json::Value::makeObject());
        bench.add("move_step_m", json::Value::makeNumber(b.moveStepM));
        bench.add("turn_step_deg", json::Value::makeNumber(b.turnStepDeg));
        bench.add("pinch_reach_m", json::Value::makeNumber(b.pinchReachM));
        bench.add("handle_m", json::Value::makeNumber(b.handleM));
        bench.add("save_ms", json::Value::makeInteger(b.saveMs));
        json::Value& keys = bench.add("keys", json::Value::makeObject());
        for (std::size_t i = 0; i < kBenchActions; ++i) {
            const char k = b.keys[i];
            keys.add(kBenchNames[i], json::Value::makeString(k == '\t' ? "tab" : k == ' ' ? "space" : k == '\r' ? "enter" : std::string(1, k)));
        }
    }
    return json::write(root);
}

BenchConfig benchConfig(const InputConfig& config)
{
    if (config.bench) {
        return *config.bench;
    }
    const json::ParseResult parsed = json::parse(embeddedDefault(kInputFileName));
    InputConfig builtIn;
    std::string error;
    return parsed.ok && inputFromJson(parsed.value, builtIn, error) && builtIn.bench ? *builtIn.bench : BenchConfig{};
}

bool registerInputFile(ConfigLoader& loader, std::string& error)
{
    return loader.registerFile(kInputFileName, embeddedSchema(kInputFileName), embeddedDefault(kInputFileName), checkInputDocument, error);
}

InputLoad loadInputConfig(ConfigLoader& loader)
{
    InputLoad result;
    std::string error;
    if (!loader.isRegistered(kInputFileName) && !registerInputFile(loader, error)) {
        result.load.error = error;
        result.load.logLines.push_back("config: can't check input.json: " + error);
        return result;
    }
    result.load = loader.load(kInputFileName);
    result.ok = result.load.config && inputFromJson(*result.load.config, result.config, error);
    return result;
}

}  // namespace srxr::config
