// LaunchProfile (M8d; UR-08, SR-09, SR-14; UT-44).
#include "LaunchProfile.h"

#include <utility>

namespace srxr::frontend::cli {

namespace {

namespace cfg = srxr::config;

std::string lowered(std::string text)
{
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

template <class T>
std::string shown(const T& item)
{
    return item.name.empty() || item.name == item.id ? item.id : item.name + " (" + item.id + ")";
}

// The one item text means: by id, else by name, else by the name's last word.
template <class T>
T* choose(std::vector<T*> items, const std::string& text, const std::string& what, std::string& error)
{
    const std::string wanted = lowered(text);
    const auto lastWord = [](const std::string& name) { return name.substr(name.find_last_of(' ') + 1); };
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<T*> hits;
        for (T* item : items) {
            if (wanted == lowered(pass == 0 ? item->id : pass == 1 ? item->name : lastWord(item->name))) {
                hits.push_back(item);
            }
        }
        if (hits.size() == 1) {
            return hits[0];
        }
        if (hits.size() > 1) {
            error = what + " '" + text + "' can mean";
            for (const T* item : hits) {
                error += " " + shown(*item) + (item == hits.back() ? "; write its id" : ",");
            }
            return nullptr;
        }
    }
    error = "no " + what + " '" + text + "'";
    for (const T* item : items) {
        error += (item == items.front() ? " (there is: " : ", ") + shown(*item) + (item == items.back() ? ")" : "");
    }
    return nullptr;
}

template <class T>
std::vector<T*> pointers(std::vector<T>& items)
{
    std::vector<T*> out;
    for (T& item : items) {
        out.push_back(&item);
    }
    return out;
}

bool fit(const std::string& text, const std::string& what, std::vector<cfg::DeviceConfig>& devices, std::optional<std::string>& active,
         ProfileChange& change)
{
    if (text.empty()) {
        return true;
    }
    if (lowered(text) == "none") {
        active.reset();
        change.lines.push_back(what + ": none");
        return true;
    }
    const cfg::DeviceConfig* device = choose(pointers(devices), text, what, change.error);
    if (device == nullptr) {
        return false;
    }
    active = device->id;
    change.lines.push_back(what + ": " + shown(*device));
    return true;
}

std::vector<cfg::MaskConfig*> fittedMasks(cfg::RigProfile& rig)
{
    std::vector<cfg::MaskConfig*> masks = pointers(rig.masks);
    const auto add = [&masks](std::vector<cfg::DeviceConfig>& devices, const std::optional<std::string>& active) {
        for (cfg::DeviceConfig& device : devices) {
            if (active && device.id == *active) {
                const std::vector<cfg::MaskConfig*> more = pointers(device.masks);
                masks.insert(masks.end(), more.begin(), more.end());
            }
        }
    };
    add(rig.wheels, rig.activeWheel);
    add(rig.buttonBoxes, rig.activeButtonBox);
    return masks;
}

bool apply(const ProfileChoice& choice, cfg::RigConfig& config, maskswitch::MaskSwitches& switches, ProfileChange& change)
{
    if (!choice.rig.empty()) {
        const cfg::RigProfile* rig = choose(pointers(config.rigs), choice.rig, "rig", change.error);
        if (rig == nullptr) {
            return false;
        }
        config.activeRig = rig->id;
        change.lines.push_back("rig: " + shown(*rig));
    }
    cfg::RigProfile* rig = nullptr;
    for (cfg::RigProfile& r : config.rigs) {
        rig = r.id == config.activeRig ? &r : rig;
    }
    if (rig == nullptr) {
        change.error = "rig.json has no rig " + config.activeRig;
        return false;
    }
    if (!fit(choice.wheel, "wheel", rig->wheels, rig->activeWheel, change) ||
        !fit(choice.buttonBox, "button box", rig->buttonBoxes, rig->activeButtonBox, change)) {
        return false;
    }
    for (const MaskChoice& mask : choice.masks) {
        const std::string name = lowered(mask.mask);
        const std::string state = mask.on ? " on" : " off";
        if (name == "hands") {
            switches.hands = mask.on;
            change.lines.push_back("hands:" + state);
            continue;
        }
        std::optional<maskswitch::MaskGroup> group;
        if (name == "cabin") {
            group = maskswitch::MaskGroup::Cabin;
        } else if (name == "wheel") {
            group = maskswitch::MaskGroup::Wheel;
        } else if (name == "button_box") {
            group = maskswitch::MaskGroup::ButtonBox;
        }
        if (group) {
            maskswitch::setOn(switches, *group, mask.on);
            change.lines.push_back("masks of the " + std::string(name == "button_box" ? "button box" : name) + ":" + state);
            continue;
        }
        cfg::MaskConfig* found = choose(fittedMasks(*rig), mask.mask, "mask", change.error);
        if (found == nullptr) {
            return false;
        }
        found->enabled = mask.on;
        change.lines.push_back("mask " + shown(*found) + ":" + state);
    }
    return true;
}

}  // namespace

bool parseMaskChoice(const std::string& text, MaskChoice& out, std::string& error)
{
    const std::size_t eq = text.find('=');
    const std::string state = eq == std::string::npos ? std::string() : lowered(text.substr(eq + 1));
    if (eq == 0 || (state != "on" && state != "off")) {
        error = "'" + text + "' must be a mask and on or off, such as footwell=off";
        return false;
    }
    out = {text.substr(0, eq), state == "on"};
    return true;
}

ProfileChange applyProfile(const ProfileChoice& choice, cfg::RigConfig& rig, maskswitch::MaskSwitches& switches)
{
    ProfileChange change;
    cfg::RigConfig nextRig = rig;
    maskswitch::MaskSwitches nextSwitches = switches;
    if (apply(choice, nextRig, nextSwitches, change)) {
        rig = std::move(nextRig);
        switches = nextSwitches;
    } else {
        change.lines.clear();
    }
    return change;
}

std::string profilesText(const cfg::RigConfig& config)
{
    std::string text;
    const auto masks = [](const std::vector<cfg::MaskConfig>& list) {
        std::string out;
        for (const cfg::MaskConfig& mask : list) {
            out += (out.empty() ? "" : ", ") + mask.id + (mask.enabled ? "" : " (off)");
        }
        return out.empty() ? std::string("none") : out;
    };
    for (const cfg::RigProfile& rig : config.rigs) {
        text += std::string(rig.id == config.activeRig ? "  * " : "    ") + "rig " + shown(rig) + "   masks: " + masks(rig.masks) + "\n";
        const auto devices = [&](const char* what, const std::vector<cfg::DeviceConfig>& list, const std::optional<std::string>& active) {
            for (const cfg::DeviceConfig& device : list) {
                text += std::string(active && *active == device.id ? "      * " : "        ") + what + " " + shown(device) +
                        "   masks: " + masks(device.masks) + "\n";
            }
        };
        devices("wheel", rig.wheels, rig.activeWheel);
        devices("button box", rig.buttonBoxes, rig.activeButtonBox);
    }
    return text;
}

}  // namespace srxr::frontend::cli
