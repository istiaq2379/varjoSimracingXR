// SettingsForm: a form for a config file, made from its JSON Schema (M18; SR-14, IF-08, UT-22).
// Owner: frontend-dev.
//
// Every field of the schema becomes one Field, in the schema's order, with what it may hold and
// what the document has now. The launcher's window draws them (LauncherApp) and the headset menu
// goes through them (SettingsPicker), so a new setting in a schema is in both without more code.
// A change is made in the document; whether the whole document may be saved is for the file's
// own checks (SettingsStore). Portable C++17; knows the schema keywords of JsonSchema.h.
#pragma once

#include "JsonValue.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::editor {

enum class FieldKind { Toggle, Choice, Whole, Number, Text, List, Group };

struct Field {
    std::string pointer;      // JSON pointer, as "/rigs/0/edges/soft_m"
    std::string name;         // "soft_m", "size_m 2" for a list's value, or an entry's own name or id
    std::string part;         // what it belongs to, for the person: "Rig A, Wheel rim"; empty: the file itself
    std::string partPointer;
    std::string description;  // the schema's
    FieldKind kind = FieldKind::Text;
    int depth = 0;            // the file's own fields: 0
    bool present = false;     // false: an optional field that isn't in the file
    bool removable = false;   // an optional field that is, or an entry of a list that may go
    bool addable = false;     // an optional field that isn't there, or a list with room for more
    bool nullable = false;    // null is allowed
    bool fixed = false;       // only one value is allowed
    config::json::Value value;         // Toggle to Text, when present
    std::vector<std::string> choices;  // Choice
    std::optional<double> min, max;    // Whole, Number
    bool aboveMin = false, belowMax = false;  // min or max itself isn't allowed
};

// schema: the whole schema file. document: one that passed it, or a draft of one.
std::vector<Field> formFields(const config::json::Value& schema, const config::json::Value& document);

const config::json::Value* valueAt(const config::json::Value& document, const std::string& pointer);

// Each is false, with nothing changed, when the document or the schema has no such field.
// A value that decides which others there are (a mask's shape) brings and removes them.
bool setField(const config::json::Value& schema, config::json::Value& document, const std::string& pointer, config::json::Value value);
// An optional field that isn't there, or one more entry at the end of a list; filled with the
// schema's default, else with the smallest value that is allowed.
bool addField(const config::json::Value& schema, config::json::Value& document, const std::string& pointer);
bool removeField(const config::json::Value& schema, config::json::Value& document, const std::string& pointer);

// The value for the person: "On", "0.35", "box", "none".
std::string valueText(const Field& field);

// The value one step further (+1) or back (-1), within what the schema allows; nullopt: it can't
// go further, or is no Toggle, Choice, Whole or Number. Lengths in metres go by metresStep, other
// numbers by about a hundredth of their range.
std::optional<config::json::Value> steppedValue(const Field& field, int step, double metresStep);

}  // namespace srxr::frontend::editor
