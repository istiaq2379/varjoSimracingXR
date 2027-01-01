// RigProfiles: adding, copying, renaming and removing the rigs, wheels, button boxes and
// masks of rig.json (M8b; UR-08, SR-14, IF-06, UT-43). Owner: frontend-dev.
//
// A wheel or a button box belongs to the rig it is mounted on, so a copy on another rig is an
// entry of its own there. Ids are made from the names and stay when something is renamed, since
// calibration.json and the command line use them. Portable C++17; a change that can't be made
// leaves the config as it was and says why.
#pragma once

#include "DeviceFile.h"
#include "RigConfig.h"
#include "RimCalibration.h"

#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::profiles {

enum class Device { Wheel, ButtonBox };
const char* toString(Device device);  // "wheel", "button box"

struct Change {
    std::string id;     // what was added, or stays selected
    std::string error;  // empty: done
    bool ok() const { return error.empty(); }
};

// A new id from a name: lower case letters, digits and "_", not one of taken. A name without
// any of them gives `word`, then word_2 and so on.
std::string makeId(const std::string& name, const std::vector<std::string>& taken, const std::string& word);

// ---- Rigs. A new one becomes the active one. ----------------------------------------------

// Like the built-in rig, or a copy of the rig `from` with its wheels, button boxes and masks.
Change addRig(config::RigConfig& config, const std::string& name, const std::optional<std::string>& from);
Change useRig(config::RigConfig& config, const std::string& id);
Change renameRig(config::RigConfig& config, const std::string& id, const std::string& name);
Change removeRig(config::RigConfig& config, const std::string& id);  // not the last one

// ---- Wheels and button boxes of the active rig. A new one becomes the fitted one. ----------

struct DeviceRef {
    std::string rig;
    std::string id;
};
// Like the built-in one, its mask switched on, or a copy of a device of any rig.
Change addDevice(config::RigConfig& config, Device device, const std::string& name, const std::optional<DeviceRef>& from);
// nullopt: none fitted.
Change useDevice(config::RigConfig& config, Device device, const std::optional<std::string>& id);
// The fitted one; the one after the last is the first. step -1: the one before.
Change useNextDevice(config::RigConfig& config, Device device, int step = 1);
// One from a file (M18), under its own name; its id changes when the rig has that id already.
Change importDevice(config::RigConfig& config, const config::DeviceFile& file);
// Its rim measurement, for the wheel that importDevice gave this id. True when there is one.
bool importRecord(config::CalibrationConfig& calibration, const config::DeviceFile& file, const std::string& rig, const std::string& id);
Change renameDevice(config::RigConfig& config, Device device, const std::string& id, const std::string& name);
Change removeDevice(config::RigConfig& config, Device device, const std::string& id);  // a fitted one: none is fitted then

// ---- Masks of the active rig, its fitted wheel or its fitted button box --------------------

// Switched on, where the built-in button box is (box, cylinder) or the built-in rim (torus).
Change addMask(config::RigConfig& config, config::MaskOwner owner, const std::string& name, config::MaskShape shape);
// The built-in legs and pedals masks (UR-11), for a rig that has none yet; those it has are
// switched on. Neither moves: the seat and the pedals stay where they are in the rig.
Change addFootwell(config::RigConfig& config);
Change renameMask(config::RigConfig& config, config::MaskOwner owner, const std::string& id, const std::string& name);
Change removeMask(config::RigConfig& config, config::MaskOwner owner, const std::string& id);
// On or off, by id: the rig's own, else the fitted wheel's, else the fitted button box's.
Change toggleMask(config::RigConfig& config, const std::string& id);

// ---- calibration.json follows --------------------------------------------------------------

// Makes the records fit after a change of rig.json from before to after: a copied wheel gets a
// copy of its record, and records of rigs and wheels that were removed go. from: what was
// copied, empty for none. True when something changed.
struct WheelCopy {
    DeviceRef from;
    DeviceRef to;
};
std::vector<WheelCopy> wheelCopies(const config::RigConfig& before, const config::RigConfig& after,
                                   const std::optional<std::string>& fromRig, const std::optional<DeviceRef>& fromWheel);
bool followRigs(config::CalibrationConfig& calibration, const config::RigConfig& before, const config::RigConfig& after,
                const std::vector<WheelCopy>& copies);

}  // namespace srxr::frontend::profiles
