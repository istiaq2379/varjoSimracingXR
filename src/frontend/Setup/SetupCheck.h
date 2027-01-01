// SetupCheck: which parts of the one-time setup are saved and can be used (M8b; UR-17, SR-21,
// UT-41). Owner: frontend-dev.
//
// It reads what the other parts save and changes nothing. Each part is judged by itself, so one
// that is missing or damaged doesn't hide the rest. Portable C++17.
#pragma once

#include "ConfigLoader.h"

#include <filesystem>
#include <string>
#include <vector>

namespace srxr::frontend::setup {

enum class Part { Rig, Wheel, ButtonBox, Centre, Rim, Switches, Masking };
enum class State {
    Ready,
    Missing,     // not set up yet
    Refused,     // saved, but the file is damaged or breaks its rules
    NotTrusted,  // saved, but it no longer holds
    Waiting,     // can't be judged until another part is ready
};
const char* toString(State state);  // "ready", "not set up", "can't be read", "set up again", "waiting"

struct Item {
    Part part = Part::Rig;
    State state = State::Ready;
    std::string name;  // "Rig", "Wheel", ...
    std::string text;  // what is saved, or what is wrong and what to do
};

struct Report {
    std::vector<Item> items;  // one of each part, in the order they are set up

    bool ready() const;
    const Item* next() const;     // the first part to set up; nullptr: none
    std::string message() const;  // one line for it; empty: none
};

struct Sources {
    std::filesystem::path folder;  // the config folder
    config::FileReader reader = config::readFileFromDisk;
    // What only a running game and the launcher know:
    bool centreNeeded = false;  // the layer asked for the recenter key
    bool masking = false;       // the layer's mode is mask
    std::string maskingError;   // why that can't be read
    std::string recenterKey;    // "Ctrl+Alt+Home"; empty: none
};
Report checkSetup(const Sources& sources);

}  // namespace srxr::frontend::setup
