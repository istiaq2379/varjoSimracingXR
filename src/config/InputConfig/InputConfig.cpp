// InputConfig: input.json (SR-03, SR-14, IF-03; UT-01, UT-18).
#include "InputConfig.h"

#include "EmbeddedConfig.h"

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

bool operator==(const InputConfig& a, const InputConfig& b)
{
    return a.schemaRef == b.schemaRef && a.device == b.device && a.axis == b.axis && a.invert == b.invert && a.pollMs == b.pollMs;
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
    return json::write(root);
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
