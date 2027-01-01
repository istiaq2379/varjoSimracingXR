// LaunchProfile: the rig, wheel, button box and masks srxr sets before it starts a game
// (M8d; UR-08, SR-09, SR-14; UT-44). Owner: frontend-dev.
//
// Portable C++17. It makes the same change to rig.json and mask-switches.cfg as a click in the
// launcher, so a game started any other way then uses it too.
#pragma once

#include "MaskSwitchFile.h"
#include "RigConfig.h"

#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::cli {

struct MaskChoice {
    std::string mask;  // cabin, wheel, button_box, hands, or a mask's id or name
    bool on = false;
};

struct ProfileChoice {
    std::string rig;        // empty: as it is
    std::string wheel;      // "none": no wheel fitted
    std::string buttonBox;  // "none": no button box fitted
    std::vector<MaskChoice> masks;

    bool empty() const { return rig.empty() && wheel.empty() && buttonBox.empty() && masks.empty(); }
};

// "footwell=off". False, with error set, for anything else.
bool parseMaskChoice(const std::string& text, MaskChoice& out, std::string& error);

struct ProfileChange {
    std::string error;               // names what isn't there and what is; empty: done
    std::vector<std::string> lines;  // what is used now: "rig: Rig A (rig_a)"
};

// Each text is an id, a name, or the last word of a name ("A" for Rig A, "1" for Wheel 1),
// capitals or not. More than one match is an error. cabin, wheel, button_box and hands are the
// switches of Masks in games, before a mask of that name. On an error both are as they were.
ProfileChange applyProfile(const ProfileChoice& choice, config::RigConfig& rig, maskswitch::MaskSwitches& switches);

// What srxr list prints of rig.json: each rig with its wheels, button boxes and masks; * is the
// one in use.
std::string profilesText(const config::RigConfig& rig);

}  // namespace srxr::frontend::cli
