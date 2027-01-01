#include "SetupCheck.h"

#include "MaskSwitchFile.h"
#include "RigAnchor.h"
#include "RigConfig.h"
#include "RigMaskEditor.h"
#include "RimCalibration.h"

#include <algorithm>
#include <cstdio>
#include <optional>

namespace srxr::frontend::setup {

namespace cfg = srxr::config;

namespace {

using Status = cfg::FileRead::Status;

std::string label(const std::string& name, const std::string& id)
{
    return name.empty() ? id : name;
}

// The fitted wheel or button box.
Item device(Part part, const char* name, const std::vector<cfg::DeviceConfig>& devices, const std::optional<std::string>& fitted)
{
    const std::string word = part == Part::Wheel ? "wheel" : "button box";
    if (!fitted) {
        return {part, State::Ready, name, "None fitted."};
    }
    const auto found = std::find_if(devices.begin(), devices.end(), [&](const cfg::DeviceConfig& d) { return d.id == *fitted; });
    if (found == devices.end()) {
        return {part, State::Missing, name, "The fitted " + word + " \"" + *fitted + "\" isn't saved any more. Choose one in Masks (rig.json)."};
    }
    const auto on = std::count_if(found->masks.begin(), found->masks.end(), [](const cfg::MaskConfig& m) { return m.enabled; });
    if (on == 0) {
        return {part, State::Missing, name,
                label(found->name, found->id) + " has no mask switched on. Switch one on in Masks (rig.json) and place it on the bench."};
    }
    return {part, State::Ready, name, label(found->name, found->id) + ", " + std::to_string(on) + (on == 1 ? " mask on." : " masks on.")};
}

Item rim(const Sources& sources, const cfg::RigProfile& rig)
{
    Item item{Part::Rim, State::Ready, "Wheel rim", {}};
    const auto fitted = std::find_if(rig.wheels.begin(), rig.wheels.end(),
                                     [&](const cfg::DeviceConfig& d) { return rig.activeWheel && d.id == *rig.activeWheel; });
    if (fitted == rig.wheels.end()) {
        item.text = "No wheel is fitted.";
        return item;
    }
    Status read = Status::Missing;
    cfg::ConfigLoader loader(sources.folder, [&](const std::filesystem::path& file) {
        cfg::FileRead result = sources.reader(file);
        read = result.status;
        return result;
    });
    const cfg::CalibrationLoad load = cfg::loadCalibration(loader);
    if (!load.load.accepted && read != Status::Missing) {
        item.state = State::Refused;
        item.text = "calibration.json can't be used: " + load.load.error;
        return item;
    }
    const cfg::WheelRecord* record = load.config.find(rig.id, fitted->id);
    if (record == nullptr) {
        item.state = State::Missing;
        item.text = "Not measured for " + label(fitted->name, fitted->id) + ". Start the bench with --use-hands and press the key for measuring the rim.";
        return item;
    }
    if (record->rmsM > load.config.capture.maxRmsM) {
        item.state = State::NotTrusted;
        item.text = "The last measurement fits worse than calibration.json allows. Measure the rim again.";
        return item;
    }
    char text[96];
    std::snprintf(text, sizeof(text), "Radius %.1f cm, steering range %.0f degrees.", record->rimRadiusM * 100.0,
                  load.config.rotationRangeDeg(rig.id, fitted->id));
    item.text = text;
    return item;
}

Item centre(const Sources& sources)
{
    const std::string how = sources.recenterKey.empty() ? std::string("use Recenter now in the launcher")
                                                        : "press " + sources.recenterKey;
    Item item{Part::Centre, State::Ready, "Centre", "Saved."};
    const cfg::FileRead file = sources.reader(sources.folder / "rig-anchor.json");  // written by the layer
    if (file.status == Status::Missing) {
        item.state = State::Missing;
        item.text = "Not set yet. In the game, sit as you drive and " + how + ".";
    } else if (file.status == Status::Failed) {
        item.state = State::Refused;
        item.text = "rig-anchor.json can't be read: " + file.error + ".";
    } else if (const detection::AnchorParse parsed = detection::anchorFromText(file.text); !parsed.anchor) {
        item.state = State::Refused;
        item.text = "rig-anchor.json is damaged (" + parsed.error + "). In the game, sit as you drive and " + how + ".";
    } else if (sources.centreNeeded) {
        item.state = State::NotTrusted;
        item.text = "The saved centre doesn't hold any more. In the game, sit as you drive and " + how + ".";
    }
    return item;
}

Item switches(const Sources& sources)
{
    Item item{Part::Switches, State::Ready, "Mask switches", "All on."};
    const cfg::FileRead file = sources.reader(sources.folder / maskswitch::kFileName);
    if (file.status == Status::Missing) {
        return item;  // every mask is on without it
    }
    if (file.status == Status::Failed) {
        item.state = State::Refused;
        item.text = std::string(maskswitch::kFileName) + " can't be read: " + file.error + ".";
        return item;
    }
    const maskswitch::ParseResult parsed = maskswitch::parseSwitches(file.text);
    if (!parsed.switches || !parsed.problems.empty()) {
        item.state = State::Refused;
        item.text = std::string(maskswitch::kFileName) + " is damaged (" + (parsed.problems.empty() ? std::string("too large") : parsed.problems.front()) + "). Switch a mask in Masks in games to write it again.";
        return item;
    }
    std::string off;
    for (const maskswitch::MaskGroup group : maskswitch::kMaskGroups) {
        if (!maskswitch::isOn(*parsed.switches, group)) {
            off += (off.empty() ? "" : ", ") + std::string(maskswitch::displayName(group));
        }
    }
    if (!off.empty()) {
        item.text = "Switched off: " + off + ".";
    }
    return item;
}

}  // namespace

const char* toString(State state)
{
    switch (state) {
    case State::Ready: return "ready";
    case State::Missing: return "not set up";
    case State::Refused: return "can't be read";
    case State::NotTrusted: return "set up again";
    case State::Waiting: return "waiting";
    }
    return "";
}

bool Report::ready() const
{
    return next() == nullptr;
}

const Item* Report::next() const
{
    for (const Item& item : items) {
        if (item.state != State::Ready && item.state != State::Waiting) {
            return &item;
        }
    }
    return nullptr;
}

std::string Report::message() const
{
    const Item* item = next();
    return item == nullptr ? std::string() : item->name + ": " + item->text;
}

Report checkSetup(const Sources& sources)
{
    Report report;
    const rigmask::RigFileChecker checker;
    const rigmask::RigFileRead rig = rigmask::readRigFile(sources.folder / cfg::kRigFileName, checker, sources.reader);
    const cfg::RigProfile* active = rig.config.activeRigProfile();
    if (rig.state == rigmask::FileState::Loaded && active != nullptr) {
        report.items.push_back({Part::Rig, State::Ready, "Rig", label(active->name, active->id) + "."});
        report.items.push_back(device(Part::Wheel, "Wheel", active->wheels, active->activeWheel));
        report.items.push_back(device(Part::ButtonBox, "Button box", active->buttonBoxes, active->activeButtonBox));
    } else {
        const bool missing = rig.state == rigmask::FileState::Missing;
        report.items.push_back({Part::Rig, missing ? State::Missing : State::Refused, "Rig",
                                missing ? std::string("Not set up yet. Name your rig in Masks (rig.json).")
                                        : "rig.json can't be used: " + rig.error});
        active = nullptr;
        for (const auto& [part, name] : {std::pair{Part::Wheel, "Wheel"}, std::pair{Part::ButtonBox, "Button box"}}) {
            report.items.push_back({part, State::Waiting, name, "Needs the rig first."});
        }
    }
    report.items.push_back(centre(sources));
    report.items.push_back(active != nullptr ? rim(sources, *active) : Item{Part::Rim, State::Waiting, "Wheel rim", "Needs the rig first."});
    report.items.push_back(switches(sources));
    if (!sources.maskingError.empty()) {
        report.items.push_back({Part::Masking, State::Refused, "Masking", sources.maskingError});
    } else if (!sources.masking) {
        report.items.push_back({Part::Masking, State::Missing, "Masking", "Switched off. Set Layer mode to mask."});
    } else {
        report.items.push_back({Part::Masking, State::Ready, "Masking", "On."});
    }
    return report;
}

}  // namespace srxr::frontend::setup
