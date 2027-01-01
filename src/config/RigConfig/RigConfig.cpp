// RigConfig: the mask primitives of rig.json (SR-01, SR-14, IF-06; UT-01).
#include "RigConfig.h"

#include "EmbeddedConfig.h"
#include "JsonSchema.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <locale>
#include <sstream>
#include <utility>

namespace srxr::config {

namespace det = srxr::detection;

const char* toString(MaskShape shape)
{
    switch (shape) {
    case MaskShape::Box: return "box";
    case MaskShape::Cylinder: return "cylinder";
    case MaskShape::Torus: return "torus";
    }
    return "?";
}

const char* toString(MaskOwner owner)
{
    switch (owner) {
    case MaskOwner::Rig: return "rig";
    case MaskOwner::Wheel: return "wheel";
    case MaskOwner::ButtonBox: return "button box";
    }
    return "?";
}

const RigProfile* RigConfig::activeRigProfile() const
{
    for (const RigProfile& rig : rigs) {
        if (rig.id == activeRig) {
            return &rig;
        }
    }
    return nullptr;
}

// --- Equality ------------------------------------------------------------------------------

bool operator==(const MaskButton& a, const MaskButton& b) { return a.device == b.device && a.button == b.button; }

bool operator==(const MaskConfig& a, const MaskConfig& b)
{
    if (a.id != b.id || a.name != b.name || a.enabled != b.enabled || a.shape != b.shape ||
        a.positionM != b.positionM || a.rotationDeg != b.rotationDeg || a.marginM != b.marginM ||
        a.softM != b.softM || a.realWorld != b.realWorld || a.turnsWithWheel != b.turnsWithWheel || !(a.button == b.button)) {
        return false;
    }
    switch (a.shape) {
    case MaskShape::Box: return a.sizeM == b.sizeM;
    case MaskShape::Cylinder: return a.radiusM == b.radiusM && a.lengthM == b.lengthM && a.segments == b.segments;
    case MaskShape::Torus:
        return a.majorRadiusM == b.majorRadiusM && a.minorRadiusM == b.minorRadiusM &&
               a.majorSegments == b.majorSegments && a.minorSegments == b.minorSegments;
    }
    return false;
}

bool operator==(const EdgeConfig& a, const EdgeConfig& b) { return a.softM == b.softM && a.steps == b.steps; }

bool operator==(const OutlineConfig& a, const OutlineConfig& b) { return a.widthM == b.widthM && a.color == b.color; }

bool operator==(const HandsConfig& a, const HandsConfig& b)
{
    return a.marginM == b.marginM && a.softM == b.softM && a.steps == b.steps && a.holdS == b.holdS && a.wheelGrowM == b.wheelGrowM &&
           a.minCutoffHz == b.minCutoffHz && a.speedGain == b.speedGain && a.speedCutoffHz == b.speedCutoffHz && a.stillMarginM == b.stillMarginM &&
           a.stillBelowMps == b.stillBelowMps && a.widenS == b.widenS;
}

bool operator==(const LightConfig& a, const LightConfig& b)
{
    return a.enabled == b.enabled && a.strength == b.strength && a.darkest == b.darkest && a.tint == b.tint && a.darkLevel == b.darkLevel &&
           a.brightLevel == b.brightLevel && a.grey == b.grey && a.adaptS == b.adaptS && a.area == b.area;
}

bool operator==(const DeviceConfig& a, const DeviceConfig& b)
{
    return a.id == b.id && a.name == b.name && a.masks == b.masks;
}

bool operator==(const RigProfile& a, const RigProfile& b)
{
    return a.id == b.id && a.name == b.name && a.activeWheel == b.activeWheel &&
           a.activeButtonBox == b.activeButtonBox && a.edges == b.edges && a.realWorld == b.realWorld &&
           a.outline == b.outline && a.hands == b.hands && a.light == b.light && a.masks == b.masks && a.wheels == b.wheels && a.buttonBoxes == b.buttonBoxes;
}

bool operator==(const RigConfig& a, const RigConfig& b)
{
    return a.schemaRef == b.schemaRef && a.version == b.version && a.activeRig == b.activeRig && a.rigs == b.rigs;
}

// --- Checks after the schema -------------------------------------------------------------------

namespace {

const json::Value* member(const json::Value& object, const char* name)
{
    return object.type == json::Type::Object ? object.find(name) : nullptr;
}

const std::vector<json::Value>* arrayMember(const json::Value& object, const char* name)
{
    const json::Value* v = member(object, name);
    return (v != nullptr && v->type == json::Type::Array) ? &v->items : nullptr;
}

// Ids of the objects in object[listName] must be unique.
bool uniqueIds(const json::Value& object, const std::string& objectPtr, const char* listName, std::string& error)
{
    const std::vector<json::Value>* list = arrayMember(object, listName);
    if (list == nullptr) {
        return true;
    }
    const std::string listPtr = json::appendPointer(objectPtr, listName);
    for (std::size_t k = 0; k < list->size(); ++k) {
        const json::Value* id = member((*list)[k], "id");
        if (id == nullptr || id->type != json::Type::String) {
            continue;
        }
        for (std::size_t j = 0; j < k; ++j) {
            const json::Value* earlier = member((*list)[j], "id");
            if (earlier != nullptr && earlier->type == json::Type::String && earlier->text == id->text) {
                error = json::describeField(json::appendPointer(json::appendPointer(listPtr, k), "id"), *id,
                                            "\"" + id->text + "\" is used twice (first at " +
                                                json::appendPointer(json::appendPointer(listPtr, j), "id") + ")");
                return false;
            }
        }
    }
    return true;
}

// object[field], a string or null, must be null or one of the ids in object[listName].
bool namesAnId(const json::Value& object, const std::string& objectPtr, const char* field, const char* listName,
               std::string& error)
{
    const json::Value* v = member(object, field);
    if (v == nullptr || v->type != json::Type::String) {
        return true;  // null (none), or the schema already refused it
    }
    std::string known;
    if (const std::vector<json::Value>* list = arrayMember(object, listName)) {
        for (const json::Value& item : *list) {
            const json::Value* id = member(item, "id");
            if (id != nullptr && id->type == json::Type::String) {
                if (id->text == v->text) {
                    return true;
                }
                known += (known.empty() ? "" : ", ") + id->text;
            }
        }
    }
    error = json::describeField(json::appendPointer(objectPtr, field), *v,
                                "\"" + v->text + "\" is not the id of one of " + listName +
                                    (known.empty() ? std::string(" (there are none)") : " (" + known + ")"));
    return false;
}

double numberOr(const json::Value& object, const char* name, double fallback)
{
    const json::Value* v = member(object, name);
    return (v != nullptr && v->type == json::Type::Number) ? v->number : fallback;
}

// A mask's soft edge: its own soft_m, else the rig's edges.soft_m.
double effectiveSoft(const json::Value& mask, double rigSoft)
{
    return numberOr(mask, "soft_m", rigSoft);
}

// Mask ids unique in owner["masks"]; every torus still a ring after its margin and, when it
// has a soft edge, after its outermost soft ring (margin_m + soft edge), as the layer
// builds it (LayerMasks buildMaskMesh, in float: the same sums are checked in float too).
// Only a wheel's masks may turn with the wheel.
bool checkMasks(const json::Value& owner, const std::string& ownerPtr, bool ofWheel, double rigSoft, long long rigSteps, std::string& error)
{
    if (!uniqueIds(owner, ownerPtr, "masks", error)) {
        return false;
    }
    const std::vector<json::Value>* masks = arrayMember(owner, "masks");
    if (masks == nullptr) {
        return true;
    }
    for (std::size_t k = 0; k < masks->size(); ++k) {
        const json::Value& mask = (*masks)[k];
        const json::Value* turns = member(mask, "turns_with_wheel");
        if (!ofWheel && turns != nullptr && turns->type == json::Type::Bool && turns->boolean) {
            error = json::describeField(
                json::appendPointer(json::appendPointer(json::appendPointer(ownerPtr, "masks"), k), "turns_with_wheel"), *turns,
                "is only for the masks of a wheel");
            return false;
        }
        const json::Value* shape = member(mask, "shape");
        if (shape == nullptr || shape->type != json::Type::String || shape->text != "torus") {
            continue;
        }
        const double major = numberOr(mask, "major_radius_m", 0.0);
        const double minor = numberOr(mask, "minor_radius_m", 0.0);
        const double margin = numberOr(mask, "margin_m", 0.0);
        const double soft = rigSteps > 0 ? std::max(0.0, effectiveSoft(mask, rigSoft)) : 0.0;
        const float steps = static_cast<float>(rigSteps > 0 ? rigSteps : 1);
        const float outerF = static_cast<float>(margin) + static_cast<float>(soft) * steps / steps;
        const bool coreRing = minor + margin < major && static_cast<float>(minor) + static_cast<float>(margin) < static_cast<float>(major);
        const bool softRing = soft <= 0.0 ||
                              (minor + margin + soft < major && static_cast<float>(minor) + outerF < static_cast<float>(major));
        if (!coreRing || !softRing) {
            const std::string maskPtr = json::appendPointer(json::appendPointer(ownerPtr, "masks"), k);
            const json::Value* at = member(mask, "minor_radius_m");
            const std::string what =
                !coreRing ? "minor_radius_m + margin_m (" + json::formatNumber(minor + margin) + ") must be less than major_radius_m (" +
                                json::formatNumber(major) + "), or the ring closes up"
                          : "minor_radius_m + margin_m + soft edge (" + json::formatNumber(minor) + " + " + json::formatNumber(margin) +
                                " + " + json::formatNumber(soft) + (member(mask, "soft_m") != nullptr ? " soft_m" : " edges.soft_m") +
                                ") must be less than major_radius_m (" + json::formatNumber(major) +
                                "), or the outer soft ring closes up and the layer can't draw the mask";
            error = json::describeField(json::appendPointer(maskPtr, "minor_radius_m"), at != nullptr ? *at : mask, what);
            return false;
        }
    }
    return true;
}

// Vertices of one shell of a mask, as MaskGeometry builds it (0 for an unknown shape).
std::uint64_t shellVertices(const json::Value& mask)
{
    const json::Value* shape = member(mask, "shape");
    if (shape == nullptr || shape->type != json::Type::String) {
        return 0;
    }
    auto count = [&](const char* name) {
        const double n = numberOr(mask, name, 0.0);
        return n > 0.0 && n < 1.0e6 ? static_cast<std::uint32_t>(n) : 0u;
    };
    if (shape->text == "box") {
        return det::boxMeshSize().vertices;
    }
    if (shape->text == "cylinder") {
        return det::cylinderMeshSize(count("segments")).vertices;
    }
    if (shape->text == "torus") {
        return det::torusMeshSize(count("major_segments"), count("minor_segments")).vertices;
    }
    return 0;
}

// The enabled masks of a rig, its active wheel and its active button box (what the layer
// draws when the rig is active) fit the layer's mesh cap, kMaxMaskMeshVertices. Each
// mask is its core shell plus edges.steps soft rings when its soft edge is above 0.
bool checkMeshSize(const json::Value& rig, const std::string& rigPtr, double rigSoft, long long rigSteps, std::string& error)
{
    std::uint64_t total = 0;
    auto add = [&](const json::Value& owner, const std::string& ownerPtr) {
        const std::vector<json::Value>* masks = arrayMember(owner, "masks");
        if (masks == nullptr) {
            return true;
        }
        for (std::size_t k = 0; k < masks->size(); ++k) {
            const json::Value& mask = (*masks)[k];
            const json::Value* enabled = member(mask, "enabled");
            if (enabled == nullptr || enabled->type != json::Type::Bool || !enabled->boolean) {
                continue;
            }
            const double soft = effectiveSoft(mask, rigSoft);
            const std::uint64_t shells = 1u + (soft > 0.0 && rigSteps > 0 ? static_cast<std::uint64_t>(rigSteps) : 0u);
            total += shells * shellVertices(mask);
            if (total > kMaxMaskMeshVertices) {
                const std::string maskPtr = json::appendPointer(json::appendPointer(ownerPtr, "masks"), k);
                error = json::describeField(maskPtr, mask,
                                            "the enabled masks up to this one need " + std::to_string(total) +
                                                " mesh vertices (with their soft rings), more than the layer's cap of " +
                                                std::to_string(kMaxMaskMeshVertices) +
                                                "; turn masks off, or lower segments or edges.steps");
                return false;
            }
        }
        return true;
    };
    if (!add(rig, rigPtr)) {
        return false;
    }
    for (const auto& [listName, activeName] : {std::pair<const char*, const char*>{"wheels", "active_wheel"},
                                               std::pair<const char*, const char*>{"button_boxes", "active_button_box"}}) {
        const json::Value* active = member(rig, activeName);
        const std::vector<json::Value>* devices = arrayMember(rig, listName);
        if (active == nullptr || active->type != json::Type::String || devices == nullptr) {
            continue;
        }
        for (std::size_t d = 0; d < devices->size(); ++d) {
            const json::Value* id = member((*devices)[d], "id");
            if (id != nullptr && id->type == json::Type::String && id->text == active->text) {
                if (!add((*devices)[d], json::appendPointer(json::appendPointer(rigPtr, listName), d))) {
                    return false;
                }
            }
        }
    }
    return true;
}

// What the schema can't say of a rig's "light".
bool checkLight(const json::Value& rig, const std::string& rigPtr, std::string& error)
{
    const json::Value* light = member(rig, "light");
    if (light == nullptr) {
        return true;
    }
    const std::string ptr = json::appendPointer(rigPtr, "light");
    const json::Value* dark = member(*light, "dark_level");
    if (dark != nullptr && !(dark->number < numberOr(*light, "bright_level", 0.0))) {
        error = json::describeField(json::appendPointer(ptr, "dark_level"), *dark, "must be below bright_level");
        return false;
    }
    const std::vector<json::Value>* area = arrayMember(*light, "area");
    if (area != nullptr && area->size() == 4 && !((*area)[0].number < (*area)[2].number && (*area)[1].number < (*area)[3].number)) {
        error = json::describeField(json::appendPointer(ptr, "area"), *member(*light, "area"),
                                    "must be left, top, right, bottom, with left below right and top below bottom");
        return false;
    }
    return true;
}

}  // namespace

bool checkRigDocument(const json::Value& document, std::string& error)
{
    if (!uniqueIds(document, "", "rigs", error) || !namesAnId(document, "", "active_rig", "rigs", error)) {
        return false;
    }
    const std::vector<json::Value>* rigs = arrayMember(document, "rigs");
    if (rigs == nullptr) {
        return true;
    }
    for (std::size_t r = 0; r < rigs->size(); ++r) {
        const json::Value& rig = (*rigs)[r];
        const std::string rigPtr = json::appendPointer(std::string("/rigs"), r);
        if (!uniqueIds(rig, rigPtr, "wheels", error) || !uniqueIds(rig, rigPtr, "button_boxes", error)) {
            return false;
        }
        double rigSoft = 0.0;
        long long rigSteps = 0;
        if (const json::Value* edges = member(rig, "edges")) {
            rigSoft = numberOr(*edges, "soft_m", 0.0);
            rigSteps = static_cast<long long>(numberOr(*edges, "steps", 0.0));
        }
        if (!checkMasks(rig, rigPtr, false, rigSoft, rigSteps, error)) {
            return false;
        }
        for (const char* listName : {"wheels", "button_boxes"}) {
            const std::vector<json::Value>* devices = arrayMember(rig, listName);
            if (devices == nullptr) {
                continue;
            }
            for (std::size_t d = 0; d < devices->size(); ++d) {
                const std::string devicePtr = json::appendPointer(json::appendPointer(rigPtr, listName), d);
                if (!checkMasks((*devices)[d], devicePtr, listName == std::string("wheels"), rigSoft, rigSteps, error)) {
                    return false;
                }
            }
        }
        if (!checkLight(rig, rigPtr, error) || !checkMeshSize(rig, rigPtr, rigSoft, rigSteps, error)) {
            return false;
        }
    }
    return true;
}

// --- From JSON ---------------------------------------------------------------------------------

namespace {

class Reader {
public:
    explicit Reader(std::string& error) : error_(error) {}

    bool fail(const json::Value& at, const std::string& ptr, const std::string& what)
    {
        if (error_.empty()) {
            error_ = json::describeField(ptr, at, what);
        }
        return false;
    }

    const json::Value* field(const json::Value& object, const std::string& ptr, const char* name, json::Type type,
                             bool required)
    {
        const json::Value* v = member(object, name);
        if (v == nullptr) {
            if (required) {
                fail(object, json::appendPointer(ptr, name), "is missing (a required field)");
            }
            return nullptr;
        }
        if (v->type != type) {
            fail(*v, json::appendPointer(ptr, name), std::string("must be a ") + json::toString(type));
            return nullptr;
        }
        return v;
    }

    bool text(const json::Value& object, const std::string& ptr, const char* name, std::string& out, bool required)
    {
        const json::Value* v = field(object, ptr, name, json::Type::String, required);
        if (v == nullptr) {
            return !required && member(object, name) == nullptr;
        }
        out = v->text;
        return true;
    }

    bool optionalId(const json::Value& object, const std::string& ptr, const char* name, std::optional<std::string>& out)
    {
        const json::Value* v = member(object, name);
        if (v == nullptr) {
            return fail(object, json::appendPointer(ptr, name), "is missing (a required field)");
        }
        if (v->type == json::Type::Null) {
            out.reset();
            return true;
        }
        if (v->type != json::Type::String) {
            return fail(*v, json::appendPointer(ptr, name), "must be a string or null");
        }
        out = v->text;
        return true;
    }

    bool number(const json::Value& object, const std::string& ptr, const char* name, double& out)
    {
        const json::Value* v = field(object, ptr, name, json::Type::Number, true);
        if (v == nullptr) {
            return false;
        }
        out = v->number;
        return true;
    }

    bool optionalNumber(const json::Value& object, const std::string& ptr, const char* name, std::optional<double>& out)
    {
        out.reset();
        if (member(object, name) == nullptr) {
            return true;
        }
        double value = 0.0;
        if (!number(object, ptr, name, value)) {
            return false;
        }
        out = value;
        return true;
    }

    bool integer(const json::Value& object, const std::string& ptr, const char* name, long long& out)
    {
        const json::Value* v = field(object, ptr, name, json::Type::Number, true);
        if (v == nullptr) {
            return false;
        }
        if (!(std::floor(v->number) == v->number) || std::fabs(v->number) > 1e15) {
            return fail(*v, json::appendPointer(ptr, name), "must be an integer");
        }
        out = static_cast<long long>(v->number);
        return true;
    }

    bool smallInteger(const json::Value& object, const std::string& ptr, const char* name, int& out)
    {
        long long value = 0;
        if (!integer(object, ptr, name, value)) {
            return false;
        }
        if (value < 0 || value > 1000000) {
            return fail(*member(object, name), json::appendPointer(ptr, name), "is out of range");
        }
        out = static_cast<int>(value);
        return true;
    }

    bool triple(const json::Value& object, const std::string& ptr, const char* name, std::array<double, 3>& out)
    {
        const json::Value* v = field(object, ptr, name, json::Type::Array, true);
        if (v == nullptr) {
            return false;
        }
        if (v->items.size() != 3) {
            return fail(*v, json::appendPointer(ptr, name), "must have 3 numbers");
        }
        for (std::size_t k = 0; k < 3; ++k) {
            if (v->items[k].type != json::Type::Number) {
                return fail(v->items[k], json::appendPointer(json::appendPointer(ptr, name), k), "must be a number");
            }
            out[k] = v->items[k].number;
        }
        return true;
    }

    bool mask(const json::Value& v, const std::string& ptr, MaskConfig& out)
    {
        if (v.type != json::Type::Object) {
            return fail(v, ptr, "must be an object");
        }
        std::string shape;
        const json::Value* enabled = field(v, ptr, "enabled", json::Type::Bool, true);
        if (!text(v, ptr, "id", out.id, true) || !text(v, ptr, "name", out.name, false) || enabled == nullptr ||
            !text(v, ptr, "shape", shape, true) || !triple(v, ptr, "position_m", out.positionM) ||
            !triple(v, ptr, "rotation_deg", out.rotationDeg) || !number(v, ptr, "margin_m", out.marginM) ||
            !optionalNumber(v, ptr, "soft_m", out.softM) || !optionalNumber(v, ptr, "real_world", out.realWorld)) {
            return false;
        }
        out.enabled = enabled->boolean;
        if (member(v, "turns_with_wheel") != nullptr) {
            const json::Value* turns = field(v, ptr, "turns_with_wheel", json::Type::Bool, false);
            if (turns == nullptr) {
                return false;
            }
            out.turnsWithWheel = turns->boolean;
        }
        if (const json::Value* button = member(v, "button")) {
            const std::string buttonPtr = json::appendPointer(ptr, "button");
            if (button->type != json::Type::Object) {
                return fail(*button, buttonPtr, "must be an object");
            }
            MaskButton b;
            if (!text(*button, buttonPtr, "device", b.device, true) || !smallInteger(*button, buttonPtr, "button", b.button)) {
                return false;
            }
            out.button = std::move(b);
        }
        if (shape == "box") {
            out.shape = MaskShape::Box;
            return triple(v, ptr, "size_m", out.sizeM);
        }
        if (shape == "cylinder") {
            out.shape = MaskShape::Cylinder;
            return number(v, ptr, "radius_m", out.radiusM) && number(v, ptr, "length_m", out.lengthM) &&
                   smallInteger(v, ptr, "segments", out.segments);
        }
        if (shape == "torus") {
            out.shape = MaskShape::Torus;
            return number(v, ptr, "major_radius_m", out.majorRadiusM) &&
                   number(v, ptr, "minor_radius_m", out.minorRadiusM) &&
                   smallInteger(v, ptr, "major_segments", out.majorSegments) &&
                   smallInteger(v, ptr, "minor_segments", out.minorSegments);
        }
        return fail(*member(v, "shape"), json::appendPointer(ptr, "shape"), "must be box, cylinder or torus");
    }

    bool masks(const json::Value& owner, const std::string& ownerPtr, bool required, std::vector<MaskConfig>& out)
    {
        out.clear();
        const json::Value* list = field(owner, ownerPtr, "masks", json::Type::Array, required);
        if (list == nullptr) {
            return !required && member(owner, "masks") == nullptr;
        }
        const std::string listPtr = json::appendPointer(ownerPtr, "masks");
        for (std::size_t k = 0; k < list->items.size(); ++k) {
            MaskConfig m;
            if (!mask(list->items[k], json::appendPointer(listPtr, k), m)) {
                return false;
            }
            out.push_back(std::move(m));
        }
        return true;
    }

    bool devices(const json::Value& rig, const std::string& rigPtr, const char* name, std::vector<DeviceConfig>& out)
    {
        out.clear();
        const json::Value* list = field(rig, rigPtr, name, json::Type::Array, false);
        if (list == nullptr) {
            return member(rig, name) == nullptr;  // optional: none
        }
        const std::string listPtr = json::appendPointer(rigPtr, name);
        for (std::size_t k = 0; k < list->items.size(); ++k) {
            const json::Value& v = list->items[k];
            const std::string ptr = json::appendPointer(listPtr, k);
            if (v.type != json::Type::Object) {
                return fail(v, ptr, "must be an object");
            }
            DeviceConfig d;
            if (!text(v, ptr, "id", d.id, true) || !text(v, ptr, "name", d.name, false) ||
                !masks(v, ptr, true, d.masks)) {
                return false;
            }
            out.push_back(std::move(d));
        }
        return true;
    }

    bool outline(const json::Value& rig, const std::string& rigPtr, std::optional<OutlineConfig>& out)
    {
        out.reset();
        const json::Value* v = field(rig, rigPtr, "outline", json::Type::Object, false);
        if (v == nullptr) {
            return member(rig, "outline") == nullptr;  // optional
        }
        const std::string ptr = json::appendPointer(rigPtr, "outline");
        OutlineConfig config;
        if (!number(*v, ptr, "width_m", config.widthM) || !triple(*v, ptr, "color", config.color)) {
            return false;
        }
        out = config;
        return true;
    }

    bool hands(const json::Value& rig, const std::string& rigPtr, std::optional<HandsConfig>& out)
    {
        out.reset();
        const json::Value* v = field(rig, rigPtr, "hands", json::Type::Object, false);
        if (v == nullptr) {
            return member(rig, "hands") == nullptr;  // optional
        }
        const std::string ptr = json::appendPointer(rigPtr, "hands");
        HandsConfig c;
        // Newer than the rest, so a file from before them is good too.
        const auto newer = [&](const char* name, double& value) { return member(*v, name) == nullptr || number(*v, ptr, name, value); };
        if (!number(*v, ptr, "margin_m", c.marginM) || !number(*v, ptr, "soft_m", c.softM) || !smallInteger(*v, ptr, "steps", c.steps) ||
            !number(*v, ptr, "hold_s", c.holdS) || !number(*v, ptr, "wheel_grow_m", c.wheelGrowM) ||
            !number(*v, ptr, "min_cutoff_hz", c.minCutoffHz) || !number(*v, ptr, "speed_gain", c.speedGain) ||
            !number(*v, ptr, "speed_cutoff_hz", c.speedCutoffHz) || !newer("still_margin_m", c.stillMarginM) ||
            !newer("still_below_mps", c.stillBelowMps) || !newer("widen_s", c.widenS)) {
            return false;
        }
        out = c;
        return true;
    }

    bool light(const json::Value& rig, const std::string& rigPtr, std::optional<LightConfig>& out)
    {
        out.reset();
        const json::Value* v = field(rig, rigPtr, "light", json::Type::Object, false);
        if (v == nullptr) {
            return member(rig, "light") == nullptr;  // optional
        }
        const std::string ptr = json::appendPointer(rigPtr, "light");
        LightConfig c;
        const json::Value* enabled = field(*v, ptr, "enabled", json::Type::Bool, true);
        if (enabled == nullptr || !number(*v, ptr, "strength", c.strength) || !number(*v, ptr, "darkest", c.darkest) ||
            !number(*v, ptr, "tint", c.tint) || !number(*v, ptr, "dark_level", c.darkLevel) || !number(*v, ptr, "bright_level", c.brightLevel) ||
            !number(*v, ptr, "grey", c.grey) || !number(*v, ptr, "adapt_s", c.adaptS)) {
            return false;
        }
        c.enabled = enabled->boolean;
        const json::Value* area = field(*v, ptr, "area", json::Type::Array, true);
        if (area == nullptr) {
            return false;
        }
        const std::string areaPtr = json::appendPointer(ptr, "area");
        if (area->items.size() != c.area.size()) {
            return fail(*area, areaPtr, "must have 4 numbers");
        }
        for (std::size_t k = 0; k < c.area.size(); ++k) {
            if (area->items[k].type != json::Type::Number) {
                return fail(area->items[k], areaPtr, "must hold numbers");
            }
            c.area[k] = area->items[k].number;
        }
        out = c;
        return true;
    }

    bool rig(const json::Value& v, const std::string& ptr, RigProfile& out)
    {
        if (v.type != json::Type::Object) {
            return fail(v, ptr, "must be an object");
        }
        const json::Value* edges = field(v, ptr, "edges", json::Type::Object, true);
        if (!text(v, ptr, "id", out.id, true) || !text(v, ptr, "name", out.name, false) ||
            !optionalId(v, ptr, "active_wheel", out.activeWheel) ||
            !optionalId(v, ptr, "active_button_box", out.activeButtonBox) || edges == nullptr) {
            return false;
        }
        const std::string edgesPtr = json::appendPointer(ptr, "edges");
        return number(*edges, edgesPtr, "soft_m", out.edges.softM) &&
               smallInteger(*edges, edgesPtr, "steps", out.edges.steps) &&
               number(v, ptr, "real_world", out.realWorld) && outline(v, ptr, out.outline) && hands(v, ptr, out.hands) &&
               light(v, ptr, out.light) && masks(v, ptr, true, out.masks) &&
               devices(v, ptr, "wheels", out.wheels) && devices(v, ptr, "button_boxes", out.buttonBoxes);
    }

private:
    std::string& error_;
};

}  // namespace

bool rigFromJson(const json::Value& document, RigConfig& out, std::string& error)
{
    error.clear();
    RigConfig config;
    Reader read(error);
    if (document.type != json::Type::Object) {
        return read.fail(document, "", "must be an object");
    }
    const json::Value* rigs = read.field(document, "", "rigs", json::Type::Array, true);
    if (!read.text(document, "", "$schema", config.schemaRef, false) ||
        !read.integer(document, "", "version", config.version) ||
        !read.text(document, "", "active_rig", config.activeRig, true) || rigs == nullptr) {
        return false;
    }
    if (config.version > kRigFileVersion) {
        return read.fail(*document.find("version"), "/version",
                         "is " + std::to_string(config.version) + "; this SimRacingXR reads up to version " +
                             std::to_string(kRigFileVersion) + " (a newer file?)");
    }
    // Version 1 is the first format: nothing older to migrate from yet. A later version
    // adds its migration here, before the fields are read, and writes kRigFileVersion.
    for (std::size_t k = 0; k < rigs->items.size(); ++k) {
        RigProfile rig;
        if (!read.rig(rigs->items[k], json::appendPointer(std::string("/rigs"), k), rig)) {
            return false;
        }
        config.rigs.push_back(std::move(rig));
    }
    out = std::move(config);
    return true;
}

// --- To JSON -----------------------------------------------------------------------------------

namespace {

json::Value triple(const std::array<double, 3>& v)
{
    json::Value a = json::Value::makeArray();
    for (const double x : v) {
        a.push(json::Value::makeNumber(x));
    }
    return a;
}

json::Value maskValue(const MaskConfig& m)
{
    json::Value o = json::Value::makeObject();
    o.add("id", json::Value::makeString(m.id));
    if (!m.name.empty()) {
        o.add("name", json::Value::makeString(m.name));
    }
    o.add("enabled", json::Value::makeBool(m.enabled));
    o.add("shape", json::Value::makeString(toString(m.shape)));
    o.add("position_m", triple(m.positionM));
    o.add("rotation_deg", triple(m.rotationDeg));
    switch (m.shape) {
    case MaskShape::Box: o.add("size_m", triple(m.sizeM)); break;
    case MaskShape::Cylinder:
        o.add("radius_m", json::Value::makeNumber(m.radiusM));
        o.add("length_m", json::Value::makeNumber(m.lengthM));
        o.add("segments", json::Value::makeInteger(m.segments));
        break;
    case MaskShape::Torus:
        o.add("major_radius_m", json::Value::makeNumber(m.majorRadiusM));
        o.add("minor_radius_m", json::Value::makeNumber(m.minorRadiusM));
        o.add("major_segments", json::Value::makeInteger(m.majorSegments));
        o.add("minor_segments", json::Value::makeInteger(m.minorSegments));
        break;
    }
    o.add("margin_m", json::Value::makeNumber(m.marginM));
    if (m.softM) {
        o.add("soft_m", json::Value::makeNumber(*m.softM));
    }
    if (m.realWorld) {
        o.add("real_world", json::Value::makeNumber(*m.realWorld));
    }
    if (m.turnsWithWheel) {
        o.add("turns_with_wheel", json::Value::makeBool(true));
    }
    if (m.button) {
        json::Value b = json::Value::makeObject();
        b.add("device", json::Value::makeString(m.button->device));
        b.add("button", json::Value::makeInteger(m.button->button));
        o.add("button", std::move(b));
    }
    return o;
}

json::Value masksValue(const std::vector<MaskConfig>& masks)
{
    json::Value a = json::Value::makeArray();
    for (const MaskConfig& m : masks) {
        a.push(maskValue(m));
    }
    return a;
}

json::Value devicesValue(const std::vector<DeviceConfig>& devices)
{
    json::Value a = json::Value::makeArray();
    for (const DeviceConfig& d : devices) {
        json::Value o = json::Value::makeObject();
        o.add("id", json::Value::makeString(d.id));
        if (!d.name.empty()) {
            o.add("name", json::Value::makeString(d.name));
        }
        o.add("masks", masksValue(d.masks));
        a.push(std::move(o));
    }
    return a;
}

json::Value optionalIdValue(const std::optional<std::string>& id)
{
    return id ? json::Value::makeString(*id) : json::Value::makeNull();
}

}  // namespace

json::Value rigToJsonValue(const RigConfig& config)
{
    json::Value root = json::Value::makeObject();
    if (!config.schemaRef.empty()) {
        root.add("$schema", json::Value::makeString(config.schemaRef));
    }
    root.add("version", json::Value::makeInteger(config.version));
    root.add("active_rig", json::Value::makeString(config.activeRig));
    json::Value& rigs = root.add("rigs", json::Value::makeArray());
    for (const RigProfile& rig : config.rigs) {
        json::Value o = json::Value::makeObject();
        o.add("id", json::Value::makeString(rig.id));
        if (!rig.name.empty()) {
            o.add("name", json::Value::makeString(rig.name));
        }
        o.add("active_wheel", optionalIdValue(rig.activeWheel));
        o.add("active_button_box", optionalIdValue(rig.activeButtonBox));
        json::Value& edges = o.add("edges", json::Value::makeObject());
        edges.add("soft_m", json::Value::makeNumber(rig.edges.softM));
        edges.add("steps", json::Value::makeInteger(rig.edges.steps));
        o.add("real_world", json::Value::makeNumber(rig.realWorld));
        if (rig.outline) {
            json::Value& outline = o.add("outline", json::Value::makeObject());
            outline.add("width_m", json::Value::makeNumber(rig.outline->widthM));
            outline.add("color", triple(rig.outline->color));
        }
        if (rig.hands) {
            json::Value& hands = o.add("hands", json::Value::makeObject());
            hands.add("margin_m", json::Value::makeNumber(rig.hands->marginM));
            hands.add("soft_m", json::Value::makeNumber(rig.hands->softM));
            hands.add("steps", json::Value::makeInteger(rig.hands->steps));
            hands.add("hold_s", json::Value::makeNumber(rig.hands->holdS));
            hands.add("wheel_grow_m", json::Value::makeNumber(rig.hands->wheelGrowM));
            hands.add("min_cutoff_hz", json::Value::makeNumber(rig.hands->minCutoffHz));
            hands.add("speed_gain", json::Value::makeNumber(rig.hands->speedGain));
            hands.add("speed_cutoff_hz", json::Value::makeNumber(rig.hands->speedCutoffHz));
            hands.add("still_margin_m", json::Value::makeNumber(rig.hands->stillMarginM));
            hands.add("still_below_mps", json::Value::makeNumber(rig.hands->stillBelowMps));
            hands.add("widen_s", json::Value::makeNumber(rig.hands->widenS));
        }
        if (rig.light) {
            json::Value& light = o.add("light", json::Value::makeObject());
            light.add("enabled", json::Value::makeBool(rig.light->enabled));
            light.add("strength", json::Value::makeNumber(rig.light->strength));
            light.add("darkest", json::Value::makeNumber(rig.light->darkest));
            light.add("tint", json::Value::makeNumber(rig.light->tint));
            light.add("dark_level", json::Value::makeNumber(rig.light->darkLevel));
            light.add("bright_level", json::Value::makeNumber(rig.light->brightLevel));
            light.add("grey", json::Value::makeNumber(rig.light->grey));
            light.add("adapt_s", json::Value::makeNumber(rig.light->adaptS));
            json::Value& area = light.add("area", json::Value::makeArray());
            for (const double edge : rig.light->area) {
                area.push(json::Value::makeNumber(edge));
            }
        }
        o.add("masks", masksValue(rig.masks));
        o.add("wheels", devicesValue(rig.wheels));
        o.add("button_boxes", devicesValue(rig.buttonBoxes));
        rigs.push(std::move(o));
    }
    return root;
}

std::string rigToJson(const RigConfig& config) { return json::write(rigToJsonValue(config)); }

// --- With ConfigLoader -------------------------------------------------------------------------

bool registerRigFile(ConfigLoader& loader, std::string& error)
{
    return loader.registerFile(kRigFileName, embeddedSchema(kRigFileName), embeddedDefault(kRigFileName),
                               checkRigDocument, error);
}

RigLoad loadRigConfig(ConfigLoader& loader)
{
    RigLoad result;
    if (!loader.isRegistered(kRigFileName)) {
        std::string error;
        if (!registerRigFile(loader, error)) {
            result.load.error = error;
            result.load.logLines.push_back("config: can't check rig.json: " + error);
            return result;
        }
    }
    result.load = loader.load(kRigFileName);
    if (!result.load.config) {
        return result;
    }
    std::string error;
    if (!rigFromJson(*result.load.config, result.config, error)) {
        // Can't happen for a document that passed the schema and checkRigDocument.
        result.load.error = std::string(kRigFileName) + ": " + error;
        result.load.logLines.push_back("config: rig.json passed its checks but can't be read: " + error);
        return result;
    }
    result.ok = true;
    return result;
}

// --- The masks to draw ---------------------------------------------------------------------------

namespace {

det::Quat fromYawPitchRollDeg(double yawDeg, double pitchDeg, double rollDeg)
{
    // Same convention and float steps as the M3 test box (src/varjo MaskMath.h).
    constexpr float kRadPerDeg = 3.14159265358979323846f / 180.0f;
    const det::Quat yaw = det::fromAxisAngle({0.0f, 1.0f, 0.0f}, static_cast<float>(yawDeg) * kRadPerDeg);
    const det::Quat pitch = det::fromAxisAngle({1.0f, 0.0f, 0.0f}, static_cast<float>(pitchDeg) * kRadPerDeg);
    const det::Quat roll = det::fromAxisAngle({0.0f, 0.0f, 1.0f}, static_cast<float>(rollDeg) * kRadPerDeg);
    return yaw * (pitch * roll);
}

det::Pose poseOf(const MaskConfig& m)
{
    det::Pose pose;
    pose.orientation = fromYawPitchRollDeg(m.rotationDeg[0], m.rotationDeg[1], m.rotationDeg[2]);
    pose.position = {static_cast<float>(m.positionM[0]), static_cast<float>(m.positionM[1]),
                     static_cast<float>(m.positionM[2])};
    return pose;
}

std::uint32_t segmentCount(int n) { return n > 0 ? static_cast<std::uint32_t>(n) : 0u; }

void addMasks(const std::vector<MaskConfig>& masks, MaskOwner owner, const std::string& ownerId,
              const RigProfile& rig, ActiveMasks& out)
{
    for (const MaskConfig& m : masks) {
        if (!m.enabled) {
            continue;
        }
        ActiveMask a;
        a.owner = owner;
        a.ownerId = ownerId;
        a.id = m.id;
        a.shape = m.shape;
        a.marginM = static_cast<float>(m.marginM);
        a.softM = static_cast<float>(m.softM.value_or(rig.edges.softM));
        a.edgeSteps = segmentCount(rig.edges.steps);
        a.realWorld = static_cast<float>(m.realWorld.value_or(rig.realWorld));
        const bool turns = owner == MaskOwner::Wheel && m.turnsWithWheel;
        a.turnsWithWheel = turns && out.hub.has_value();
        a.button = m.button;
        if (turns && !out.hub) {
            out.problems.push_back(std::string(toString(owner)) + " " + ownerId + " mask " + m.id +
                                   " stays still: the wheel has no torus mask, so there is no axis to turn it about");
        }
        bool valid = false;
        switch (m.shape) {
        case MaskShape::Box: {
            det::Box box;
            box.pose = poseOf(m);
            box.halfExtents = {0.5f * static_cast<float>(m.sizeM[0]), 0.5f * static_cast<float>(m.sizeM[1]),
                               0.5f * static_cast<float>(m.sizeM[2])};
            if (const std::optional<det::Box> grown = det::inflate(box, a.marginM)) {
                a.box = *grown;
                valid = true;
            }
            break;
        }
        case MaskShape::Cylinder: {
            det::Cylinder cylinder;
            cylinder.pose = poseOf(m);
            cylinder.radius = static_cast<float>(m.radiusM);
            cylinder.halfHeight = 0.5f * static_cast<float>(m.lengthM);
            a.segments = segmentCount(m.segments);
            if (const std::optional<det::Cylinder> grown = det::inflate(cylinder, a.marginM)) {
                a.cylinder = *grown;
                valid = a.segments >= det::kMinSegments;
            }
            break;
        }
        case MaskShape::Torus: {
            det::Torus torus;
            torus.pose = poseOf(m);
            torus.majorRadius = static_cast<float>(m.majorRadiusM);
            torus.minorRadius = static_cast<float>(m.minorRadiusM);
            a.majorSegments = segmentCount(m.majorSegments);
            a.minorSegments = segmentCount(m.minorSegments);
            if (const std::optional<det::Torus> grown = det::inflate(torus, a.marginM)) {
                a.torus = *grown;
                valid = a.majorSegments >= det::kMinSegments && a.minorSegments >= det::kMinSegments;
            }
            break;
        }
        }
        if (!valid) {
            out.problems.push_back(std::string(toString(owner)) + " " + ownerId + " mask " + m.id +
                                   " left out: not a valid " + toString(m.shape) + " after its margin of " +
                                   json::formatNumber(m.marginM) + " m");
            continue;
        }
        out.masks.push_back(std::move(a));
    }
}

const DeviceConfig* findDevice(const std::vector<DeviceConfig>& devices, const std::optional<std::string>& id)
{
    if (!id) {
        return nullptr;
    }
    for (const DeviceConfig& d : devices) {
        if (d.id == *id) {
            return &d;
        }
    }
    return nullptr;
}

// The shortest text that reads back as the same float: -0.35, not -0.3499999940395355.
std::string f(float v)
{
    if (!std::isfinite(v)) {
        return json::formatNumber(static_cast<double>(v));
    }
    std::string text;
    for (int precision = 1; precision <= 9; ++precision) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out.precision(precision);
        out << v;
        text = out.str();
        std::istringstream in(text);
        in.imbue(std::locale::classic());
        float back = 0.0f;
        in >> back;
        if (back == v) {
            break;
        }
    }
    return text;
}

}  // namespace

std::uint64_t maskMeshVertices(const RigProfile& rig)
{
    std::uint64_t total = 0;
    auto add = [&](const std::vector<MaskConfig>& masks) {
        for (const MaskConfig& m : masks) {
            if (!m.enabled) {
                continue;
            }
            std::uint64_t shell = 0;
            switch (m.shape) {
            case MaskShape::Box:
                shell = det::boxMeshSize().vertices;
                break;
            case MaskShape::Cylinder:
                shell = det::cylinderMeshSize(segmentCount(m.segments)).vertices;
                break;
            case MaskShape::Torus:
                shell = det::torusMeshSize(segmentCount(m.majorSegments), segmentCount(m.minorSegments)).vertices;
                break;
            }
            const double soft = m.softM.value_or(rig.edges.softM);
            const std::uint64_t rings = soft > 0.0 && rig.edges.steps > 0 ? static_cast<std::uint64_t>(rig.edges.steps) : 0u;
            total += (1u + rings) * shell;
        }
    };
    add(rig.masks);
    if (const DeviceConfig* w = findDevice(rig.wheels, rig.activeWheel)) {
        add(w->masks);
    }
    if (const DeviceConfig* b = findDevice(rig.buttonBoxes, rig.activeButtonBox)) {
        add(b->masks);
    }
    return total;
}

ActiveMasks activeMasks(const RigConfig& config)
{
    ActiveMasks out;
    const RigProfile* rig = config.activeRigProfile();
    if (rig == nullptr) {
        out.problems.push_back("active_rig \"" + config.activeRig + "\" is not one of the rigs");
        return out;
    }
    out.ok = true;
    out.rigId = rig->id;
    out.outline = rig->outline.value_or(OutlineConfig{});
    out.hands = rig->hands.value_or(HandsConfig{});
    out.handsRealWorld = static_cast<float>(rig->realWorld);
    const LightConfig light = rig->light.value_or(LightConfig{});
    out.light.enabled = light.enabled;
    out.light.strength = static_cast<float>(light.strength);
    out.light.darkest = static_cast<float>(light.darkest);
    out.light.tint = static_cast<float>(light.tint);
    out.light.darkLevel = static_cast<float>(light.darkLevel);
    out.light.brightLevel = static_cast<float>(light.brightLevel);
    out.light.grey = static_cast<float>(light.grey);
    out.light.adaptS = static_cast<float>(light.adaptS);
    for (std::size_t k = 0; k < light.area.size(); ++k) {
        out.light.area[k] = static_cast<float>(light.area[k]);
    }
    addMasks(rig->masks, MaskOwner::Rig, rig->id, *rig, out);
    if (const DeviceConfig* wheel = findDevice(rig->wheels, rig->activeWheel)) {
        for (const MaskConfig& m : wheel->masks) {
            if (m.shape == MaskShape::Torus) {
                det::Torus rim;
                rim.pose = poseOf(m);
                rim.majorRadius = static_cast<float>(m.majorRadiusM);
                rim.minorRadius = static_cast<float>(m.minorRadiusM + m.marginM);
                out.hub = det::hubFromRim(rim);
                out.rim = rim;
                break;
            }
        }
        addMasks(wheel->masks, MaskOwner::Wheel, wheel->id, *rig, out);
    } else if (rig->activeWheel) {
        out.problems.push_back("active_wheel \"" + *rig->activeWheel + "\" is not one of rig " + rig->id + "'s wheels");
    }
    if (const DeviceConfig* box = findDevice(rig->buttonBoxes, rig->activeButtonBox)) {
        addMasks(box->masks, MaskOwner::ButtonBox, box->id, *rig, out);
    } else if (rig->activeButtonBox) {
        out.problems.push_back("active_button_box \"" + *rig->activeButtonBox + "\" is not one of rig " + rig->id +
                               "'s button boxes");
    }
    return out;
}

std::string describe(const ActiveMask& mask)
{
    const det::Pose& pose = mask.shape == MaskShape::Box        ? mask.box.pose
                            : mask.shape == MaskShape::Cylinder ? mask.cylinder.pose
                                                                : mask.torus.pose;
    std::string out = std::string(toString(mask.owner)) + " " + mask.ownerId + "/" + mask.id + " " + toString(mask.shape) +
                      " centre (" + f(pose.position.x) + ", " + f(pose.position.y) + ", " + f(pose.position.z) +
                      ") m, orientation (" + f(pose.orientation.x) + ", " + f(pose.orientation.y) + ", " +
                      f(pose.orientation.z) + ", " + f(pose.orientation.w) + ")";
    switch (mask.shape) {
    case MaskShape::Box:
        out += ", size with margin " + f(2.0f * mask.box.halfExtents.x) + " x " + f(2.0f * mask.box.halfExtents.y) +
               " x " + f(2.0f * mask.box.halfExtents.z) + " m";
        break;
    case MaskShape::Cylinder:
        out += ", radius with margin " + f(mask.cylinder.radius) + " m, length with margin " +
               f(2.0f * mask.cylinder.halfHeight) + " m, " + std::to_string(mask.segments) + " segments";
        break;
    case MaskShape::Torus:
        out += ", major radius " + f(mask.torus.majorRadius) + " m, minor radius with margin " +
               f(mask.torus.minorRadius) + " m, " + std::to_string(mask.majorSegments) + " x " +
               std::to_string(mask.minorSegments) + " segments";
        break;
    }
    out += ", margin " + f(mask.marginM) + " m, soft edge " + f(mask.softM) + " m in " + std::to_string(mask.edgeSteps) +
           " steps, real world " + f(mask.realWorld);
    return out;
}

}  // namespace srxr::config
