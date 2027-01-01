#include "RigProfiles.h"

#include "EmbeddedConfig.h"
#include "JsonValue.h"

#include <algorithm>

namespace srxr::frontend::profiles {

namespace cfg = srxr::config;

namespace {

// Limits of rig.schema.json.
constexpr std::size_t kMaxIdLength = 64;
constexpr std::size_t kMaxNameBytes = 128;
constexpr std::size_t kMaxRigs = 16;
constexpr std::size_t kMaxDevices = 32;
constexpr std::size_t kMaxMasks = 64;

Change failed(std::string error)
{
    return {{}, std::move(error)};
}

template <class T>
std::vector<std::string> idsOf(const std::vector<T>& list)
{
    std::vector<std::string> ids;
    for (const T& item : list) {
        ids.push_back(item.id);
    }
    return ids;
}

template <class T>
auto findId(std::vector<T>& list, const std::string& id)
{
    return std::find_if(list.begin(), list.end(), [&](const T& item) { return item.id == id; });
}
template <class T>
auto findId(const std::vector<T>& list, const std::string& id)
{
    return std::find_if(list.begin(), list.end(), [&](const T& item) { return item.id == id; });
}

// Why a name can't be used; empty: it can.
std::string nameError(const std::string& name)
{
    if (name.find_first_not_of(" \t") == std::string::npos) {
        return "type a name first";
    }
    return name.size() > kMaxNameBytes ? "the name is too long" : std::string();
}

cfg::RigProfile* activeRig(cfg::RigConfig& config)
{
    const auto rig = findId(config.rigs, config.activeRig);
    return rig == config.rigs.end() ? nullptr : &*rig;
}

std::vector<cfg::DeviceConfig>& devicesOf(cfg::RigProfile& rig, Device device)
{
    return device == Device::Wheel ? rig.wheels : rig.buttonBoxes;
}
const std::vector<cfg::DeviceConfig>& devicesOf(const cfg::RigProfile& rig, Device device)
{
    return device == Device::Wheel ? rig.wheels : rig.buttonBoxes;
}
std::optional<std::string>& fittedOf(cfg::RigProfile& rig, Device device)
{
    return device == Device::Wheel ? rig.activeWheel : rig.activeButtonBox;
}

constexpr const char* kNoRig = "there is no active rig";

// The rig built into SimRacingXR (config/rig.json).
std::optional<cfg::RigProfile> builtInRig()
{
    cfg::RigConfig config;
    std::string error;
    const cfg::json::ParseResult parsed = cfg::json::parse(cfg::embeddedDefault(cfg::kRigFileName));
    if (!parsed.ok || !cfg::rigFromJson(parsed.value, config, error) || config.rigs.empty() || config.rigs[0].wheels.empty() ||
        config.rigs[0].wheels[0].masks.empty() || config.rigs[0].buttonBoxes.empty() || config.rigs[0].buttonBoxes[0].masks.empty()) {
        return std::nullopt;
    }
    return std::move(config.rigs[0]);
}

// The masks of the active rig, its fitted wheel or its fitted button box.
std::vector<cfg::MaskConfig>* masksOf(cfg::RigConfig& config, cfg::MaskOwner owner, std::string& error)
{
    cfg::RigProfile* rig = activeRig(config);
    if (rig == nullptr) {
        error = kNoRig;
        return nullptr;
    }
    if (owner == cfg::MaskOwner::Rig) {
        return &rig->masks;
    }
    const Device device = owner == cfg::MaskOwner::Wheel ? Device::Wheel : Device::ButtonBox;
    const std::optional<std::string>& fitted = fittedOf(*rig, device);
    std::vector<cfg::DeviceConfig>& devices = devicesOf(*rig, device);
    const auto found = fitted ? findId(devices, *fitted) : devices.end();
    if (found == devices.end()) {
        error = std::string("no ") + toString(device) + " is fitted";
        return nullptr;
    }
    return &found->masks;
}

}  // namespace

const char* toString(Device device)
{
    return device == Device::Wheel ? "wheel" : "button box";
}

std::string makeId(const std::string& name, const std::vector<std::string>& taken, const std::string& word)
{
    std::string id;
    for (const char c : name) {
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (letter || (c >= '0' && c <= '9')) {
            id += letter ? static_cast<char>(c | 0x20) : c;
        } else if (!id.empty() && id.back() != '_') {
            id += '_';
        }
    }
    id.resize(std::min(id.size(), kMaxIdLength));
    while (!id.empty() && id.back() == '_') {
        id.pop_back();
    }
    if (id.empty()) {
        id = word;
    }
    std::string candidate = id;
    for (int n = 2; std::find(taken.begin(), taken.end(), candidate) != taken.end(); ++n) {
        const std::string suffix = "_" + std::to_string(n);
        candidate = id.substr(0, kMaxIdLength - suffix.size()) + suffix;
    }
    return candidate;
}

Change addRig(cfg::RigConfig& config, const std::string& name, const std::optional<std::string>& from)
{
    if (std::string error = nameError(name); !error.empty()) {
        return failed(std::move(error));
    }
    if (config.rigs.size() >= kMaxRigs) {
        return failed("rig.json holds at most " + std::to_string(kMaxRigs) + " rigs");
    }
    std::optional<cfg::RigProfile> rig;
    if (from) {
        const auto source = findId(config.rigs, *from);
        if (source == config.rigs.end()) {
            return failed("there is no rig " + *from);
        }
        rig = *source;
    } else {
        rig = builtInRig();
        if (!rig) {
            return failed("the built-in rig can't be read");
        }
    }
    rig->id = makeId(name, idsOf(config.rigs), "rig");
    rig->name = name;
    config.activeRig = rig->id;
    config.rigs.push_back(std::move(*rig));
    return {config.activeRig, {}};
}

Change useRig(cfg::RigConfig& config, const std::string& id)
{
    if (findId(config.rigs, id) == config.rigs.end()) {
        return failed("there is no rig " + id);
    }
    config.activeRig = id;
    return {id, {}};
}

Change renameRig(cfg::RigConfig& config, const std::string& id, const std::string& name)
{
    const auto rig = findId(config.rigs, id);
    if (rig == config.rigs.end()) {
        return failed("there is no rig " + id);
    }
    if (std::string error = nameError(name); !error.empty()) {
        return failed(std::move(error));
    }
    rig->name = name;
    return {id, {}};
}

Change removeRig(cfg::RigConfig& config, const std::string& id)
{
    const auto rig = findId(config.rigs, id);
    if (rig == config.rigs.end()) {
        return failed("there is no rig " + id);
    }
    if (config.rigs.size() == 1) {
        return failed("the last rig can't be removed");
    }
    config.rigs.erase(rig);
    if (config.activeRig == id) {
        config.activeRig = config.rigs.front().id;
    }
    return {config.activeRig, {}};
}

Change addDevice(cfg::RigConfig& config, Device device, const std::string& name, const std::optional<DeviceRef>& from)
{
    cfg::RigProfile* rig = activeRig(config);
    if (rig == nullptr) {
        return failed(kNoRig);
    }
    if (std::string error = nameError(name); !error.empty()) {
        return failed(std::move(error));
    }
    std::vector<cfg::DeviceConfig>& devices = devicesOf(*rig, device);
    if (devices.size() >= kMaxDevices) {
        return failed("a rig holds at most " + std::to_string(kMaxDevices) + " of them");
    }
    cfg::DeviceConfig added;
    if (from) {
        const auto sourceRig = findId(config.rigs, from->rig);
        if (sourceRig == config.rigs.end()) {
            return failed("there is no rig " + from->rig);
        }
        const std::vector<cfg::DeviceConfig>& list = devicesOf(*sourceRig, device);
        const auto source = findId(list, from->id);
        if (source == list.end()) {
            return failed("rig " + from->rig + " has no " + toString(device) + " " + from->id);
        }
        added = *source;
    } else {
        const std::optional<cfg::RigProfile> builtIn = builtInRig();
        if (!builtIn) {
            return failed("the built-in rig can't be read");
        }
        added = devicesOf(*builtIn, device).front();
        for (cfg::MaskConfig& mask : added.masks) {
            mask.enabled = true;
        }
    }
    added.id = makeId(name, idsOf(devices), device == Device::Wheel ? "wheel" : "box");
    added.name = name;
    const std::string id = added.id;
    devices.push_back(std::move(added));
    fittedOf(*rig, device) = id;
    return {id, {}};
}

Change useDevice(cfg::RigConfig& config, Device device, const std::optional<std::string>& id)
{
    cfg::RigProfile* rig = activeRig(config);
    if (rig == nullptr) {
        return failed(kNoRig);
    }
    const std::vector<cfg::DeviceConfig>& devices = devicesOf(*rig, device);
    if (id && findId(devices, *id) == devices.end()) {
        return failed("rig " + rig->id + " has no " + toString(device) + " " + *id);
    }
    fittedOf(*rig, device) = id;
    return {id.value_or(std::string()), {}};
}

Change useNextDevice(cfg::RigConfig& config, Device device, int step)
{
    cfg::RigProfile* rig = activeRig(config);
    if (rig == nullptr) {
        return failed(kNoRig);
    }
    const std::vector<cfg::DeviceConfig>& devices = devicesOf(*rig, device);
    if (devices.empty()) {
        return failed("rig " + rig->id + " has no " + toString(device));
    }
    std::optional<std::string>& fitted = fittedOf(*rig, device);
    const auto now = fitted ? findId(devices, *fitted) : devices.end();
    const std::size_t at = static_cast<std::size_t>(now - devices.begin());  // devices.size(): none
    fitted = devices[step > 0 ? (at + 1 < devices.size() ? at + 1 : 0) : (at > 0 ? at : devices.size()) - 1].id;
    return {*fitted, {}};
}

Change importDevice(cfg::RigConfig& config, const cfg::DeviceFile& file)
{
    const Device device = file.kind == cfg::MaskOwner::Wheel ? Device::Wheel : Device::ButtonBox;
    cfg::RigConfig next = config;
    const Change change = addDevice(next, device, file.device.name.empty() ? file.device.id : file.device.name, std::nullopt);
    if (!change.ok()) {
        return change;
    }
    std::vector<cfg::DeviceConfig>& devices = devicesOf(*activeRig(next), device);
    cfg::DeviceConfig& added = *findId(devices, change.id);
    added.masks = file.device.masks;
    // Its own id, when that is free here: the same file gives the same wheel again.
    const auto same = findId(devices, file.device.id);
    if (same == devices.end()) {
        added.id = file.device.id;
        fittedOf(*activeRig(next), device) = added.id;
    }
    const std::string id = added.id;
    config = std::move(next);
    return {id, {}};
}

bool importRecord(cfg::CalibrationConfig& calibration, const cfg::DeviceFile& file, const std::string& rig, const std::string& id)
{
    if (!file.record) {
        return false;
    }
    cfg::DeviceFile here = file;
    here.rig = here.record->rig = rig;
    here.device.id = here.record->wheel = id;
    cfg::restoreRecord(calibration, here);
    return true;
}

Change renameDevice(cfg::RigConfig& config, Device device, const std::string& id, const std::string& name)
{
    cfg::RigProfile* rig = activeRig(config);
    if (rig == nullptr) {
        return failed(kNoRig);
    }
    std::vector<cfg::DeviceConfig>& devices = devicesOf(*rig, device);
    const auto found = findId(devices, id);
    if (found == devices.end()) {
        return failed("rig " + rig->id + " has no " + toString(device) + " " + id);
    }
    if (std::string error = nameError(name); !error.empty()) {
        return failed(std::move(error));
    }
    found->name = name;
    return {id, {}};
}

Change removeDevice(cfg::RigConfig& config, Device device, const std::string& id)
{
    cfg::RigProfile* rig = activeRig(config);
    if (rig == nullptr) {
        return failed(kNoRig);
    }
    std::vector<cfg::DeviceConfig>& devices = devicesOf(*rig, device);
    const auto found = findId(devices, id);
    if (found == devices.end()) {
        return failed("rig " + rig->id + " has no " + toString(device) + " " + id);
    }
    devices.erase(found);
    std::optional<std::string>& fitted = fittedOf(*rig, device);
    if (fitted == id) {
        fitted.reset();
    }
    return {fitted.value_or(std::string()), {}};
}

Change addMask(cfg::RigConfig& config, cfg::MaskOwner owner, const std::string& name, cfg::MaskShape shape)
{
    if (std::string error = nameError(name); !error.empty()) {
        return failed(std::move(error));
    }
    std::string error;
    std::vector<cfg::MaskConfig>* masks = masksOf(config, owner, error);
    if (masks == nullptr) {
        return failed(std::move(error));
    }
    if (masks->size() >= kMaxMasks) {
        return failed("at most " + std::to_string(kMaxMasks) + " masks fit there");
    }
    const std::optional<cfg::RigProfile> builtIn = builtInRig();
    if (!builtIn) {
        return failed("the built-in rig can't be read");
    }
    const cfg::MaskConfig& rim = builtIn->wheels[0].masks[0];
    const cfg::MaskConfig& buttons = builtIn->buttonBoxes[0].masks[0];
    cfg::MaskConfig mask = shape == cfg::MaskShape::Torus ? rim : buttons;
    if (shape == cfg::MaskShape::Cylinder) {  // as thick and as high as the box
        mask.shape = shape;
        mask.radiusM = buttons.sizeM[2] / 2.0;
        mask.lengthM = buttons.sizeM[1];
        mask.sizeM = {};
        mask.segments = rim.majorSegments;
    }
    mask.id = makeId(name, idsOf(*masks), "mask");
    mask.name = name;
    mask.enabled = true;
    mask.softM.reset();
    mask.realWorld.reset();
    mask.turnsWithWheel = false;
    mask.button.reset();
    masks->push_back(std::move(mask));
    return {masks->back().id, {}};
}

Change addFootwell(cfg::RigConfig& config)
{
    std::string error;
    std::vector<cfg::MaskConfig>* masks = masksOf(config, cfg::MaskOwner::Rig, error);
    const std::optional<cfg::RigProfile> builtIn = builtInRig();
    if (masks == nullptr || !builtIn) {
        return failed(masks == nullptr ? std::move(error) : "the built-in rig can't be read");
    }
    std::vector<cfg::MaskConfig> next = *masks;
    for (const char* id : {"legs", "pedals"}) {
        if (const auto mask = findId(next, id); mask != next.end()) {
            mask->enabled = true;
            continue;
        }
        const auto source = std::find_if(builtIn->masks.begin(), builtIn->masks.end(), [id](const cfg::MaskConfig& m) { return m.id == id; });
        if (source == builtIn->masks.end() || next.size() >= kMaxMasks) {
            return failed(source == builtIn->masks.end() ? std::string("the built-in rig has no ") + id + " mask"
                                                         : "at most " + std::to_string(kMaxMasks) + " masks fit there");
        }
        next.push_back(*source);
        next.back().enabled = true;
    }
    *masks = std::move(next);
    return {"legs", {}};
}

Change renameMask(cfg::RigConfig& config, cfg::MaskOwner owner, const std::string& id, const std::string& name)
{
    std::string error;
    std::vector<cfg::MaskConfig>* masks = masksOf(config, owner, error);
    if (masks == nullptr) {
        return failed(std::move(error));
    }
    const auto mask = findId(*masks, id);
    if (mask == masks->end()) {
        return failed("there is no mask " + id);
    }
    if (error = nameError(name); !error.empty()) {
        return failed(std::move(error));
    }
    mask->name = name;
    return {id, {}};
}

Change removeMask(cfg::RigConfig& config, cfg::MaskOwner owner, const std::string& id)
{
    std::string error;
    std::vector<cfg::MaskConfig>* masks = masksOf(config, owner, error);
    if (masks == nullptr) {
        return failed(std::move(error));
    }
    const auto mask = findId(*masks, id);
    if (mask == masks->end()) {
        return failed("there is no mask " + id);
    }
    masks->erase(mask);
    return {};
}

Change toggleMask(cfg::RigConfig& config, const std::string& id)
{
    for (const cfg::MaskOwner owner : {cfg::MaskOwner::Rig, cfg::MaskOwner::Wheel, cfg::MaskOwner::ButtonBox}) {
        std::string nothingFitted;
        if (std::vector<cfg::MaskConfig>* masks = masksOf(config, owner, nothingFitted)) {
            const auto mask = findId(*masks, id);
            if (mask != masks->end()) {
                mask->enabled = !mask->enabled;
                return {id, {}};
            }
        }
    }
    return failed("no mask " + id + " on the rig, its fitted wheel or its fitted button box");
}

std::vector<WheelCopy> wheelCopies(const cfg::RigConfig& before, const cfg::RigConfig& after,
                                   const std::optional<std::string>& fromRig, const std::optional<DeviceRef>& fromWheel)
{
    std::vector<WheelCopy> copies;
    for (const cfg::RigProfile& rig : after.rigs) {
        const auto old = findId(before.rigs, rig.id);
        for (const cfg::DeviceConfig& wheel : rig.wheels) {
            if (old == before.rigs.end()) {
                if (fromRig) {
                    copies.push_back({{*fromRig, wheel.id}, {rig.id, wheel.id}});
                }
            } else if (fromWheel && findId(old->wheels, wheel.id) == old->wheels.end()) {
                copies.push_back({*fromWheel, {rig.id, wheel.id}});
            }
        }
    }
    return copies;
}

bool followRigs(cfg::CalibrationConfig& calibration, const cfg::RigConfig& before, const cfg::RigConfig& after,
                const std::vector<WheelCopy>& copies)
{
    const auto has = [](const cfg::RigConfig& config, const std::string& rigId, const std::string& wheelId) {
        const auto rig = findId(config.rigs, rigId);
        return rig != config.rigs.end() && findId(rig->wheels, wheelId) != rig->wheels.end();
    };
    std::vector<cfg::WheelRecord> records;
    for (const cfg::WheelRecord& record : calibration.wheels) {
        // A record of a wheel rig.json never had is left alone.
        if (has(after, record.rig, record.wheel) || !has(before, record.rig, record.wheel)) {
            records.push_back(record);
        }
    }
    for (const WheelCopy& copy : copies) {
        const cfg::WheelRecord* source = calibration.find(copy.from.rig, copy.from.id);
        // An old record under the new id was of another wheel.
        records.erase(std::remove_if(records.begin(), records.end(),
                                     [&](const cfg::WheelRecord& r) { return r.rig == copy.to.rig && r.wheel == copy.to.id; }),
                      records.end());
        if (source != nullptr) {
            cfg::WheelRecord record = *source;
            record.rig = copy.to.rig;
            record.wheel = copy.to.id;
            records.push_back(std::move(record));
        }
    }
    const bool changed = !(records == calibration.wheels);
    calibration.wheels = std::move(records);
    return changed;
}

}  // namespace srxr::frontend::profiles
