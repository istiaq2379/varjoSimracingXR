// DeviceFile: one wheel or button box in a file of its own (UR-08, SR-14, IF-06).
#include "DeviceFile.h"

#include "EmbeddedConfig.h"

#include <algorithm>
#include <filesystem>

namespace srxr::config {

namespace {

constexpr const char* kWheel = "wheel";
constexpr const char* kButtonBox = "button_box";

template <class List>
auto findId(List& list, const std::string& id)
{
    return std::find_if(list.begin(), list.end(), [&id](const auto& entry) { return entry.id == id; });
}

auto& devicesOf(RigProfile& rig, MaskOwner kind) { return kind == MaskOwner::Wheel ? rig.wheels : rig.buttonBoxes; }
const auto& devicesOf(const RigProfile& rig, MaskOwner kind) { return kind == MaskOwner::Wheel ? rig.wheels : rig.buttonBoxes; }

bool isRecordOf(const WheelRecord& record, const DeviceFile& file) { return record.rig == file.rig && record.wheel == file.device.id; }

}  // namespace

std::optional<DeviceFile> deviceOf(const RigConfig& rig, const CalibrationConfig& calibration, MaskOwner kind, const std::string& rigId,
                                   const std::string& id)
{
    const auto profile = findId(rig.rigs, rigId);
    if (profile == rig.rigs.end() || kind == MaskOwner::Rig) {
        return std::nullopt;
    }
    const auto device = findId(devicesOf(*profile, kind), id);
    if (device == devicesOf(*profile, kind).end()) {
        return std::nullopt;
    }
    DeviceFile file{kind, rigId, *device, std::nullopt};
    if (const WheelRecord* record = kind == MaskOwner::Wheel ? calibration.find(rigId, id) : nullptr) {
        file.record = *record;
    }
    return file;
}

std::string deviceToJson(const DeviceFile& file)
{
    // The rig around it is the built-in one, without its own parts.
    std::string error;
    RigConfig rig;
    rigFromJson(json::parse(embeddedDefault(kRigFileName)).value, rig, error);
    rig.schemaRef.clear();
    RigProfile profile = rig.rigs.empty() ? RigProfile() : std::move(rig.rigs.front());
    rig.rigs.clear();
    profile.id = file.rig;
    profile.name.clear();
    profile.masks.clear();
    profile.wheels.clear();
    profile.buttonBoxes.clear();
    profile.activeWheel.reset();
    profile.activeButtonBox.reset();
    devicesOf(profile, file.kind).push_back(file.device);
    (file.kind == MaskOwner::Wheel ? profile.activeWheel : profile.activeButtonBox) = file.device.id;
    rig.activeRig = file.rig;
    rig.rigs.push_back(std::move(profile));

    CalibrationConfig calibration;
    calibrationFromJson(json::parse(embeddedDefault(kCalibrationFileName)).value, calibration, error);
    calibration.schemaRef.clear();
    calibration.wheels.clear();
    if (file.record) {
        calibration.wheels.push_back(*file.record);
    }

    json::Value document = json::Value::makeObject();
    document.add("version", json::Value::makeInteger(1));
    document.add("kind", json::Value::makeString(file.kind == MaskOwner::Wheel ? kWheel : kButtonBox));
    document.add("rig", json::parse(rigToJson(rig)).value);
    document.add("calibration", json::parse(calibrationToJson(calibration)).value);
    return json::write(document);
}

bool deviceFromJson(std::string_view text, DeviceFile& out, std::string& error)
{
    const json::ParseResult parsed = json::parse(text);
    if (!parsed.ok) {
        error = parsed.error;
        return false;
    }
    const json::Value* version = parsed.value.find("version");
    const json::Value* kind = parsed.value.find("kind");
    const json::Value* rigPart = parsed.value.find("rig");
    const json::Value* calibrationPart = parsed.value.find("calibration");
    if (version == nullptr || version->type != json::Type::Number || version->number != 1.0 || kind == nullptr ||
        (kind->text != kWheel && kind->text != kButtonBox) || rigPart == nullptr || calibrationPart == nullptr) {
        error = "this isn't a wheel or button box exported by SimRacingXR";
        return false;
    }
    ConfigLoader checker{std::filesystem::path()};
    if (!registerRigFile(checker, error) || !registerCalibrationFile(checker, error)) {
        return false;
    }
    RigConfig rig;
    CalibrationConfig calibration;
    for (const auto& [name, part] : {std::pair{kRigFileName, rigPart}, std::pair{kCalibrationFileName, calibrationPart}}) {
        const LoadResult checked = checker.check(name, json::write(*part));
        if (!checked.accepted) {
            error = checked.error;
            return false;
        }
        const bool read = part == rigPart ? rigFromJson(*checked.config, rig, error) : calibrationFromJson(*checked.config, calibration, error);
        if (!read) {
            return false;
        }
    }
    DeviceFile file;
    file.kind = kind->text == kWheel ? MaskOwner::Wheel : MaskOwner::ButtonBox;
    if (rig.rigs.size() != 1 || devicesOf(rig.rigs[0], file.kind).size() != 1) {
        error = "the file must have exactly one " + std::string(file.kind == MaskOwner::Wheel ? "wheel" : "button box");
        return false;
    }
    file.rig = rig.rigs[0].id;
    file.device = devicesOf(rig.rigs[0], file.kind)[0];
    if (const WheelRecord* record = file.kind == MaskOwner::Wheel ? calibration.find(file.rig, file.device.id) : nullptr) {
        file.record = *record;
    }
    out = std::move(file);
    return true;
}

bool restoreMasks(RigConfig& rig, const DeviceFile& file, std::string& error)
{
    if (const auto profile = findId(rig.rigs, file.rig); profile != rig.rigs.end()) {
        auto& devices = devicesOf(*profile, file.kind);
        if (const auto device = findId(devices, file.device.id); device != devices.end()) {
            device->masks = file.device.masks;
            return true;
        }
    }
    error = "rig.json has no " + file.device.id + " on " + file.rig + " any more";
    return false;
}

void restoreRecord(CalibrationConfig& calibration, const DeviceFile& file)
{
    const auto same = std::find_if(calibration.wheels.begin(), calibration.wheels.end(),
                                   [&file](const WheelRecord& record) { return isRecordOf(record, file); });
    if (same != calibration.wheels.end()) {
        if (file.record) {
            *same = *file.record;
        } else {
            calibration.wheels.erase(same);
        }
    } else if (file.record) {
        calibration.wheels.push_back(*file.record);
    }
}

}  // namespace srxr::config
