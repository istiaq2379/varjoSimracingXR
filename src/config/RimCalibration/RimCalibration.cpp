// RimCalibration: calibration.json (SR-02, SR-10, SR-14, IF-06; UT-01, UT-18).
#include "RimCalibration.h"

#include "EmbeddedConfig.h"
#include "JsonSchema.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace srxr::config {

namespace det = srxr::detection;

const WheelRecord* CalibrationConfig::find(const std::string& rig, const std::string& wheel) const
{
    for (const WheelRecord& record : wheels) {
        if (record.rig == rig && record.wheel == wheel) {
            return &record;
        }
    }
    return nullptr;
}

double CalibrationConfig::rotationRangeDeg(const std::string& rig, const std::string& wheel) const
{
    const WheelRecord* record = find(rig, wheel);
    return record != nullptr && record->rotationRangeDeg ? *record->rotationRangeDeg : defaultRotationRangeDeg;
}

bool operator==(const CaptureConfig& a, const CaptureConfig& b)
{
    return a.holdS == b.holdS && a.holdRadiusM == b.holdRadiusM && a.minSpacingM == b.minSpacingM &&
           a.maxPoints == b.maxPoints && a.minPoints == b.minPoints && a.maxRmsM == b.maxRmsM &&
           a.minRadiusM == b.minRadiusM && a.maxRadiusM == b.maxRadiusM && a.minArcDeg == b.minArcDeg;
}

bool operator==(const WheelRecord& a, const WheelRecord& b)
{
    return a.rig == b.rig && a.wheel == b.wheel && a.mask == b.mask && a.hubCenterM == b.hubCenterM &&
           a.hubAxis == b.hubAxis && a.rimRadiusM == b.rimRadiusM && a.rmsM == b.rmsM && a.maxErrorM == b.maxErrorM &&
           a.points == b.points && a.rotationRangeDeg == b.rotationRangeDeg;
}

bool operator==(const CalibrationConfig& a, const CalibrationConfig& b)
{
    return a.schemaRef == b.schemaRef && a.version == b.version && a.defaultRotationRangeDeg == b.defaultRotationRangeDeg &&
           a.capture == b.capture && a.wheels == b.wheels;
}

det::RimFitLimits rimFitLimits(const CaptureConfig& capture)
{
    det::RimFitLimits limits;
    limits.minPoints = static_cast<std::size_t>(std::max(capture.minPoints, 0));
    limits.maxRmsM = capture.maxRmsM;
    limits.minRadiusM = capture.minRadiusM;
    limits.maxRadiusM = capture.maxRadiusM;
    limits.minArcDeg = capture.minArcDeg;
    return limits;
}

det::RimSamplerSettings rimSamplerSettings(const CaptureConfig& capture)
{
    det::RimSamplerSettings settings;
    settings.holdSeconds = static_cast<float>(capture.holdS);
    settings.holdRadiusM = static_cast<float>(capture.holdRadiusM);
    settings.minSpacingM = static_cast<float>(capture.minSpacingM);
    settings.maxPoints = static_cast<std::size_t>(std::max(capture.maxPoints, 0));
    return settings;
}

// --- Reading -------------------------------------------------------------------------------------

namespace {

const json::Value* member(const json::Value& object, const char* name, json::Type type)
{
    const json::Value* v = object.type == json::Type::Object ? object.find(name) : nullptr;
    return v != nullptr && v->type == type ? v : nullptr;
}

// Reads typed fields; the first one missing or of the wrong type is named in error.
class Fields {
public:
    Fields(const json::Value& object, std::string pointer, std::string& error)
        : object_(object), pointer_(std::move(pointer)), error_(error)
    {
    }

    const json::Value* get(const char* name, json::Type type)
    {
        const json::Value* v = member(object_, name, type);
        if (v == nullptr && error_.empty()) {
            error_ = json::describeField(json::appendPointer(pointer_, name), object_, std::string("must be a ") + json::toString(type));
        }
        return v;
    }
    bool text(const char* name, std::string& out)
    {
        const json::Value* v = get(name, json::Type::String);
        if (v != nullptr) {
            out = v->text;
        }
        return v != nullptr;
    }
    bool number(const char* name, double& out)
    {
        const json::Value* v = get(name, json::Type::Number);
        if (v != nullptr) {
            out = v->number;
        }
        return v != nullptr;
    }
    bool count(const char* name, int& out)
    {
        double value = 0.0;
        if (!number(name, value)) {
            return false;
        }
        if (!(value >= 0.0 && value <= 1.0e6) || std::floor(value) != value) {
            error_ = json::describeField(json::appendPointer(pointer_, name), object_, "must be a whole number");
            return false;
        }
        out = static_cast<int>(value);
        return true;
    }
    bool triple(const char* name, std::array<double, 3>& out)
    {
        const json::Value* v = get(name, json::Type::Array);
        if (v == nullptr) {
            return false;
        }
        for (std::size_t k = 0; k < 3; ++k) {
            if (v->items.size() != 3 || v->items[k].type != json::Type::Number) {
                error_ = json::describeField(json::appendPointer(pointer_, name), *v, "must be 3 numbers");
                return false;
            }
            out[k] = v->items[k].number;
        }
        return true;
    }

private:
    const json::Value& object_;
    std::string pointer_;
    std::string& error_;
};

json::Value triple(const std::array<double, 3>& v)
{
    json::Value a = json::Value::makeArray();
    for (const double x : v) {
        a.push(json::Value::makeNumber(x));
    }
    return a;
}

}  // namespace

bool checkCalibrationDocument(const json::Value& document, std::string& error)
{
    CalibrationConfig config;
    if (!calibrationFromJson(document, config, error)) {
        return false;
    }
    const json::Value& capture = *document.find("capture");
    if (config.capture.minPoints > config.capture.maxPoints) {
        error = json::describeField("/capture/min_points", *capture.find("min_points"),
                                    "must not be above max_points (" + std::to_string(config.capture.maxPoints) + ")");
        return false;
    }
    if (!(config.capture.minRadiusM < config.capture.maxRadiusM)) {
        error = json::describeField("/capture/min_radius_m", *capture.find("min_radius_m"),
                                    "must be below max_radius_m (" + json::formatNumber(config.capture.maxRadiusM) + ")");
        return false;
    }
    const std::vector<json::Value>& wheels = document.find("wheels")->items;
    for (std::size_t k = 0; k < config.wheels.size(); ++k) {
        const WheelRecord& record = config.wheels[k];
        const std::string ptr = json::appendPointer(std::string("/wheels"), k);
        for (std::size_t j = 0; j < k; ++j) {
            if (config.wheels[j].rig == record.rig && config.wheels[j].wheel == record.wheel) {
                error = json::describeField(json::appendPointer(ptr, "wheel"), *wheels[k].find("wheel"),
                                            "wheel \"" + record.wheel + "\" of rig \"" + record.rig + "\" is there twice (first at " +
                                                json::appendPointer(std::string("/wheels"), j) + ")");
                return false;
            }
        }
        const std::array<double, 3>& a = record.hubAxis;
        const double size = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (!(std::fabs(size - 1.0) <= 0.01)) {
            error = json::describeField(json::appendPointer(ptr, "hub_axis"), *wheels[k].find("hub_axis"),
                                        "must have length 1, not " + json::formatNumber(size));
            return false;
        }
    }
    return true;
}

bool calibrationFromJson(const json::Value& document, CalibrationConfig& out, std::string& error)
{
    error.clear();
    CalibrationConfig config;
    Fields top(document, "", error);
    double version = 0.0;
    const json::Value* capture = top.get("capture", json::Type::Object);
    const json::Value* wheels = top.get("wheels", json::Type::Array);
    if (!top.number("version", version) || capture == nullptr || wheels == nullptr) {
        return false;
    }
    if (version != static_cast<double>(kCalibrationFileVersion)) {
        error = json::describeField("/version", *document.find("version"), "must be " + std::to_string(kCalibrationFileVersion));
        return false;
    }
    if (const json::Value* schema = member(document, "$schema", json::Type::String)) {
        config.schemaRef = schema->text;
    }
    if (document.find("default_rotation_range_deg") != nullptr && !top.number("default_rotation_range_deg", config.defaultRotationRangeDeg)) {
        return false;
    }
    CaptureConfig& c = config.capture;
    Fields in(*capture, "/capture", error);
    if (!in.number("hold_s", c.holdS) || !in.number("hold_radius_m", c.holdRadiusM) || !in.number("min_spacing_m", c.minSpacingM) ||
        !in.count("max_points", c.maxPoints) || !in.count("min_points", c.minPoints) || !in.number("max_rms_m", c.maxRmsM) ||
        !in.number("min_radius_m", c.minRadiusM) || !in.number("max_radius_m", c.maxRadiusM) || !in.number("min_arc_deg", c.minArcDeg)) {
        return false;
    }
    for (std::size_t k = 0; k < wheels->items.size(); ++k) {
        WheelRecord record;
        Fields w(wheels->items[k], json::appendPointer(std::string("/wheels"), k), error);
        if (!w.text("rig", record.rig) || !w.text("wheel", record.wheel) || !w.text("mask", record.mask) ||
            !w.triple("hub_center_m", record.hubCenterM) || !w.triple("hub_axis", record.hubAxis) ||
            !w.number("rim_radius_m", record.rimRadiusM) || !w.number("rms_m", record.rmsM) ||
            !w.number("max_error_m", record.maxErrorM) || !w.count("points", record.points)) {
            return false;
        }
        if (wheels->items[k].find("rotation_range_deg") != nullptr) {
            double range = 0.0;
            if (!w.number("rotation_range_deg", range)) {
                return false;
            }
            record.rotationRangeDeg = range;
        }
        config.wheels.push_back(std::move(record));
    }
    out = std::move(config);
    return true;
}

json::Value calibrationToJsonValue(const CalibrationConfig& config)
{
    json::Value root = json::Value::makeObject();
    if (!config.schemaRef.empty()) {
        root.add("$schema", json::Value::makeString(config.schemaRef));
    }
    root.add("version", json::Value::makeInteger(config.version));
    root.add("default_rotation_range_deg", json::Value::makeNumber(config.defaultRotationRangeDeg));
    json::Value& c = root.add("capture", json::Value::makeObject());
    c.add("hold_s", json::Value::makeNumber(config.capture.holdS));
    c.add("hold_radius_m", json::Value::makeNumber(config.capture.holdRadiusM));
    c.add("min_spacing_m", json::Value::makeNumber(config.capture.minSpacingM));
    c.add("max_points", json::Value::makeInteger(config.capture.maxPoints));
    c.add("min_points", json::Value::makeInteger(config.capture.minPoints));
    c.add("max_rms_m", json::Value::makeNumber(config.capture.maxRmsM));
    c.add("min_radius_m", json::Value::makeNumber(config.capture.minRadiusM));
    c.add("max_radius_m", json::Value::makeNumber(config.capture.maxRadiusM));
    c.add("min_arc_deg", json::Value::makeNumber(config.capture.minArcDeg));
    json::Value& wheels = root.add("wheels", json::Value::makeArray());
    for (const WheelRecord& record : config.wheels) {
        json::Value o = json::Value::makeObject();
        o.add("rig", json::Value::makeString(record.rig));
        o.add("wheel", json::Value::makeString(record.wheel));
        o.add("mask", json::Value::makeString(record.mask));
        o.add("hub_center_m", triple(record.hubCenterM));
        o.add("hub_axis", triple(record.hubAxis));
        o.add("rim_radius_m", json::Value::makeNumber(record.rimRadiusM));
        o.add("rms_m", json::Value::makeNumber(record.rmsM));
        o.add("max_error_m", json::Value::makeNumber(record.maxErrorM));
        o.add("points", json::Value::makeInteger(record.points));
        if (record.rotationRangeDeg) {
            o.add("rotation_range_deg", json::Value::makeNumber(*record.rotationRangeDeg));
        }
        wheels.push(std::move(o));
    }
    return root;
}

std::string calibrationToJson(const CalibrationConfig& config) { return json::write(calibrationToJsonValue(config)); }

bool registerCalibrationFile(ConfigLoader& loader, std::string& error)
{
    return loader.registerFile(kCalibrationFileName, embeddedSchema(kCalibrationFileName), embeddedDefault(kCalibrationFileName),
                               checkCalibrationDocument, error);
}

CalibrationLoad loadCalibration(ConfigLoader& loader)
{
    CalibrationLoad result;
    std::string error;
    if (!loader.isRegistered(kCalibrationFileName) && !registerCalibrationFile(loader, error)) {
        result.load.error = error;
        result.load.logLines.push_back("config: can't check calibration.json: " + error);
        return result;
    }
    result.load = loader.load(kCalibrationFileName);
    result.ok = result.load.config && calibrationFromJson(*result.load.config, result.config, error);
    return result;
}

// --- A fit into the files ------------------------------------------------------------------------

namespace {

constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;

double rounded(double value, double perUnit)
{
    const double r = std::round(value * perUnit) / perUnit;
    return r == 0.0 ? 0.0 : r;  // no -0
}
double metres(double value) { return rounded(value, 1.0e5); }

std::array<double, 3> metres(det::Vec3 v) { return {metres(v.x), metres(v.y), metres(v.z)}; }

// Yaw, pitch and roll in degrees, as rig.json's rotation_deg applies them (yaw * pitch * roll).
std::array<double, 3> yawPitchRollDeg(det::Quat q)
{
    const det::Vec3 x = det::rotate(q, {1.0f, 0.0f, 0.0f});
    const det::Vec3 y = det::rotate(q, {0.0f, 1.0f, 0.0f});
    const det::Vec3 z = det::rotate(q, {0.0f, 0.0f, 1.0f});
    const double pitch = std::atan2(-static_cast<double>(z.y), std::hypot(z.x, z.z));
    double yaw = 0.0;
    double roll = 0.0;
    if (std::hypot(z.x, z.z) > 1e-5) {
        yaw = std::atan2(z.x, z.z);
        roll = std::atan2(x.y, y.y);
    } else {
        yaw = std::atan2(-x.z, x.x);  // straight up or down: yaw and roll turn the same way
    }
    return {rounded(yaw * kDegPerRad, 1000.0), rounded(pitch * kDegPerRad, 1000.0), rounded(roll * kDegPerRad, 1000.0)};
}

const MaskConfig* firstOf(const std::vector<MaskConfig>& masks, MaskShape shape)
{
    const auto at = std::find_if(masks.begin(), masks.end(), [shape](const MaskConfig& m) { return m.shape == shape; });
    return at != masks.end() ? &*at : nullptr;
}

// The first mask of this shape in the built-in rig.json, a wheel's or button box's before the
// rig's own. False when there is none.
bool defaultMask(MaskShape shape, MaskConfig& out)
{
    const json::ParseResult parsed = json::parse(embeddedDefault(kRigFileName));
    RigConfig config;
    std::string error;
    if (!parsed.ok || !rigFromJson(parsed.value, config, error)) {
        return false;
    }
    for (const RigProfile& rig : config.rigs) {
        std::vector<const std::vector<MaskConfig>*> lists;
        for (const DeviceConfig& wheel : rig.wheels) {
            lists.push_back(&wheel.masks);
        }
        for (const DeviceConfig& box : rig.buttonBoxes) {
            lists.push_back(&box.masks);
        }
        lists.push_back(&rig.masks);
        for (const std::vector<MaskConfig>* masks : lists) {
            if (const MaskConfig* mask = firstOf(*masks, shape)) {
                out = *mask;
                return true;
            }
        }
    }
    return false;
}

template <class T>
T* byId(std::vector<T>& list, const std::string& id)
{
    for (T& one : list) {
        if (one.id == id) {
            return &one;
        }
    }
    return nullptr;
}

// The device's first mask of this shape, made like the built-in rig.json's when it has none.
MaskConfig* firstOrMade(DeviceConfig& device, MaskShape shape, std::string& error)
{
    if (firstOf(device.masks, shape) == nullptr) {
        MaskConfig made;
        if (!defaultMask(shape, made)) {
            error = std::string("The built-in rig.json has no ") + toString(shape) + " to start from.";
            return nullptr;
        }
        const std::string base = made.id;
        for (int n = 2; byId(device.masks, made.id) != nullptr; ++n) {
            made.id = base + "_" + std::to_string(n);
        }
        device.masks.push_back(std::move(made));
    }
    return byId(device.masks, firstOf(device.masks, shape)->id);
}

// Changes the active wheel's or button box's mask of this shape and takes the result if
// rig.json's checks do.
template <class Change>
bool placeFound(RigConfig& rig, MaskOwner owner, MaskShape shape, const det::Pose* pose, Change&& change, std::string& error)
{
    error.clear();
    RigConfig next = rig;
    RigProfile* profile = byId(next.rigs, next.activeRig);
    DeviceConfig* device = nullptr;
    if (profile != nullptr && owner == MaskOwner::Wheel && profile->activeWheel) {
        device = byId(profile->wheels, *profile->activeWheel);
    } else if (profile != nullptr && owner == MaskOwner::ButtonBox && profile->activeButtonBox) {
        device = byId(profile->buttonBoxes, *profile->activeButtonBox);
    }
    if (device == nullptr) {
        error = std::string("rig.json has no active ") + (owner == MaskOwner::ButtonBox ? "button box" : "wheel") + ". Choose one in the launcher's Masks panel.";
        return false;
    }
    MaskConfig* mask = firstOrMade(*device, shape, error);
    if (mask == nullptr) {
        return false;
    }
    mask->enabled = true;
    if (pose != nullptr) {  // else it stays where it is
        mask->positionM = metres(pose->position);
        mask->rotationDeg = yawPitchRollDeg(pose->orientation);
    }
    change(*mask);
    ConfigLoader checker{std::filesystem::path()};
    if (!registerRigFile(checker, error)) {
        return false;
    }
    const LoadResult checked = checker.check(kRigFileName, rigToJson(next));
    if (!checked.accepted) {
        error = checked.error;
        return false;
    }
    rig = std::move(next);
    return true;
}

}  // namespace

bool applyRimFit(RigConfig& rig, CalibrationConfig& calibration, const det::RimFit& fit, std::string& error)
{
    error.clear();
    RigConfig newRig = rig;
    CalibrationConfig newCalibration = calibration;
    RigProfile* profile = byId(newRig.rigs, newRig.activeRig);
    DeviceConfig* wheel = profile != nullptr && profile->activeWheel ? byId(profile->wheels, *profile->activeWheel) : nullptr;
    if (wheel == nullptr) {
        error = "rig.json has no active wheel to calibrate. Choose one in the launcher's Masks panel.";
        return false;
    }
    MaskConfig* const found = firstOrMade(*wheel, MaskShape::Torus, error);
    if (found == nullptr) {
        return false;
    }
    MaskConfig& rim = *found;
    const det::Pose pose = det::rimPose(fit);
    rim.enabled = true;
    rim.positionM = metres(pose.position);
    rim.rotationDeg = yawPitchRollDeg(pose.orientation);
    rim.majorRadiusM = metres(fit.radiusM);

    WheelRecord record;
    record.rig = profile->id;
    record.wheel = wheel->id;
    record.mask = rim.id;
    record.hubCenterM = rim.positionM;
    record.hubAxis = {rounded(fit.axis.x, 1.0e6), rounded(fit.axis.y, 1.0e6), rounded(fit.axis.z, 1.0e6)};
    record.rimRadiusM = rim.majorRadiusM;
    record.rmsM = metres(fit.rmsM);
    record.maxErrorM = metres(fit.maxErrorM);
    record.points = static_cast<int>(std::min<std::size_t>(fit.points, 1000000));
    const auto same = std::find_if(newCalibration.wheels.begin(), newCalibration.wheels.end(),
                                   [&record](const WheelRecord& w) { return w.rig == record.rig && w.wheel == record.wheel; });
    if (same != newCalibration.wheels.end()) {
        record.rotationRangeDeg = same->rotationRangeDeg;
        *same = std::move(record);
    } else {
        newCalibration.wheels.push_back(std::move(record));
    }

    // The same checks the readers run, so neither file can be written in a state they refuse.
    ConfigLoader checker{std::filesystem::path()};
    if (!registerRigFile(checker, error) || !registerCalibrationFile(checker, error)) {
        return false;
    }
    LoadResult checked = checker.check(kRigFileName, rigToJson(newRig));
    if (checked.accepted) {
        checked = checker.check(kCalibrationFileName, calibrationToJson(newCalibration));
    }
    if (!checked.accepted) {
        error = checked.error;
        return false;
    }
    rig = std::move(newRig);
    calibration = std::move(newCalibration);
    return true;
}

bool applyFoundRing(RigConfig& rig, const det::Torus& ring, std::string& error)
{
    return placeFound(rig, MaskOwner::Wheel, MaskShape::Torus, &ring.pose, [&ring](MaskConfig& mask) {
        mask.majorRadiusM = metres(ring.majorRadius);
        mask.minorRadiusM = metres(ring.minorRadius);
    }, error);
}

bool applyFoundBox(RigConfig& rig, MaskOwner owner, const det::Box& box, std::string& error)
{
    return placeFound(rig, owner, MaskShape::Box, &box.pose, [&box](MaskConfig& mask) {
        mask.sizeM = metres(box.halfExtents * 2.0f);
    }, error);
}

bool applyWheelWidth(RigConfig& rig, double widthM, std::string& error)
{
    bool fits = true;
    RigConfig next = rig;
    const bool taken = placeFound(next, MaskOwner::Wheel, MaskShape::Torus, nullptr, [widthM, &fits](MaskConfig& mask) {
        const double radius = metres(widthM * 0.5 - mask.minorRadiusM);
        fits = radius > mask.minorRadiusM;
        mask.majorRadiusM = fits ? radius : mask.majorRadiusM;
    }, error);
    if (taken && !fits) {
        error = "That width is too small for the thickness of the wheel's ring mask.";
    }
    if (!taken || !fits) {
        return false;
    }
    rig = std::move(next);
    return true;
}

bool applyBoxSize(RigConfig& rig, MaskOwner owner, double widthM, double heightM, std::string& error)
{
    return placeFound(rig, owner, MaskShape::Box, nullptr, [widthM, heightM](MaskConfig& mask) {
        mask.sizeM[0] = metres(widthM);
        mask.sizeM[1] = metres(heightM);
    }, error);
}

}  // namespace srxr::config
