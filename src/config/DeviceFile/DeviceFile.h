// DeviceFile: one wheel or button box of rig.json in a file of its own, with its masks and, for a
// wheel, its rim measurement from calibration.json (M18; UR-08, SR-14, IF-06, UT-46).
// Owner: frontend-dev. Part of srxr_config (src/config).
//
// The launcher exports and imports it, and the bench writes one just before it saves a new rim
// (kCalibrationUndoFileName), so that the launcher can put the old one back.
//
// The file holds a whole rig.json and a whole calibration.json that have only this device in
// them, so it is checked by those files' own schemas and checks and has no schema of its own:
//   { "version": 1, "kind": "wheel" or "button_box", "rig": {...}, "calibration": {...} }
//
// Portable C++17, never throws by itself.
#pragma once

#include "RigConfig.h"
#include "RimCalibration.h"

#include <optional>
#include <string>
#include <string_view>

namespace srxr::config {

inline constexpr const char* kCalibrationUndoFileName = "calibration-undo.json";

struct DeviceFile {
    MaskOwner kind = MaskOwner::Wheel;  // or ButtonBox
    std::string rig;                    // the id of the rig it was on
    DeviceConfig device;
    std::optional<WheelRecord> record;  // a wheel that was measured
};

// The device `id` of the rig `rigId`. nullopt: there is no such one.
std::optional<DeviceFile> deviceOf(const RigConfig& rig, const CalibrationConfig& calibration, MaskOwner kind, const std::string& rigId,
                                   const std::string& id);

std::string deviceToJson(const DeviceFile& file);
// False with the field named in error, and out unchanged.
bool deviceFromJson(std::string_view text, DeviceFile& out, std::string& error);

// Puts the masks of this same wheel or button box back as they are in the file; its name and
// everything else stay. False when rig.json doesn't have it any more; rig is unchanged then.
bool restoreMasks(RigConfig& rig, const DeviceFile& file, std::string& error);
// The same for its record in calibration.json: put back, or removed when the file has none.
void restoreRecord(CalibrationConfig& calibration, const DeviceFile& file);

}  // namespace srxr::config
