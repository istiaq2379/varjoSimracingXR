// MaskCalibration (M8; SR-14, IF-06, UT-09, UT-10).
#include "MaskCalibration.h"

#include "ConfigStore.h"  // pathToUtf8
#include "RigKinematics.h"
#include "RimCalibration.h"  // yawPitchRollDeg

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace srxr::frontend::calibration {

namespace cfg = srxr::config;
namespace det = srxr::detection;

namespace {

constexpr const char* kAxisNames[3] = {"left/right", "up/down", "toward/away"};
constexpr const char* kTurnNames[3] = {"pitch", "yaw", "roll"};
constexpr int kFileAngle[3] = {1, 0, 2};  // x, y, z in rotation_deg's order (yaw, pitch, roll)

const det::Pose& poseOf(const cfg::ActiveMask& m)
{
    return m.shape == cfg::MaskShape::Box ? m.box.pose : m.shape == cfg::MaskShape::Cylinder ? m.cylinder.pose : m.torus.pose;
}

det::Vec3 unit(int axis) { return {axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f}; }

float component(det::Vec3 v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

// How far the mask reaches from its middle in a direction.
float reach(const cfg::ActiveMask& m, det::Vec3 direction)
{
    const det::Vec3 d = det::rotate(det::conjugate(poseOf(m).orientation), direction);
    const float across = std::hypot(d.x, d.z);
    switch (m.shape) {
    case cfg::MaskShape::Box: return std::fabs(d.x) * m.box.halfExtents.x + std::fabs(d.y) * m.box.halfExtents.y + std::fabs(d.z) * m.box.halfExtents.z;
    case cfg::MaskShape::Cylinder: return across * m.cylinder.radius + std::fabs(d.y) * m.cylinder.halfHeight;
    case cfg::MaskShape::Torus: return across * m.torus.majorRadius + m.torus.minorRadius;
    }
    return 0.0f;
}

// From the surface of a box (2D for a cylinder's side and ends) with these half sizes.
float boxDistance(float qx, float qy, float qz)
{
    const float outside = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f) + std::max(qz, 0.0f) * std::max(qz, 0.0f));
    return outside + std::min(std::max(qx, std::max(qy, qz)), 0.0f);
}

std::string maskName(const cfg::MaskConfig& m) { return m.name.empty() ? m.id : m.name; }

std::string centimetres(double metres)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", 100.0 * metres);
    return text;
}

}  // namespace

float surfaceDistance(const cfg::ActiveMask& m, det::Vec3 pointInRig)
{
    const det::Vec3 p = det::transformPoint(det::inverse(poseOf(m)), pointInRig);
    float d = 0.0f;
    switch (m.shape) {
    case cfg::MaskShape::Box:
        d = boxDistance(std::fabs(p.x) - m.box.halfExtents.x, std::fabs(p.y) - m.box.halfExtents.y, std::fabs(p.z) - m.box.halfExtents.z);
        break;
    case cfg::MaskShape::Cylinder: {
        const float side = std::hypot(p.x, p.z) - m.cylinder.radius;
        d = boxDistance(side, std::fabs(p.y) - m.cylinder.halfHeight, side);
        if (side > 0.0f) {  // counted once only
            d = std::hypot(side, std::max(std::fabs(p.y) - m.cylinder.halfHeight, 0.0f));
        }
        break;
    }
    case cfg::MaskShape::Torus: d = std::hypot(std::hypot(p.x, p.z) - m.torus.majorRadius, p.y) - m.torus.minorRadius; break;
    }
    return std::fabs(d);
}

MaskCalibration::MaskCalibration(rigmask::RigMaskStore& store, const cfg::BenchConfig& bench, std::function<void(const std::string&)> say)
    : store_(store), bench_(bench), say_(std::move(say))
{
}

void MaskCalibration::start()
{
    store_.reload();
    if (!store_.editable()) {
        say_("rig.json can't be used, so there are no masks: " + store_.readError());
    } else {
        say_(store_.state() == rigmask::FileState::Missing ? "No rig.json yet: these are the built-in masks. The first change saves them."
                                                           : "Masks from " + cfg::pathToUtf8(store_.file()));
    }
    rebuild();
    saySelection();
}

// ---- What is drawn ---------------------------------------------------------------------------

void MaskCalibration::rebuild()
{
    view_ = View{};
    viewChanged_ = true;
    if (!store_.editable()) {
        return;
    }
    const rigmask::RigMaskEditor& editor = store_.editor();
    view_.masks = cfg::activeMasks(editor.config());
    std::vector<cfg::ActiveMask>& masks = view_.masks.masks;
    masks.erase(std::remove_if(masks.begin(), masks.end(), [this](const cfg::ActiveMask& m) { return !shown_[static_cast<std::size_t>(m.owner)]; }), masks.end());
    const cfg::MaskConfig* selected = editor.selectedMask();
    for (std::size_t i = 0; selected != nullptr && i < masks.size(); ++i) {
        if (masks[i].owner == editor.selected()->owner && masks[i].id == selected->id) {
            view_.selected = static_cast<int>(i);
        }
    }
}

bool MaskCalibration::takeViewChanged() { return std::exchange(viewChanged_, false); }

const cfg::ActiveMask* MaskCalibration::selectedActive() const
{
    return view_.selected >= 0 ? &view_.masks.masks[static_cast<std::size_t>(view_.selected)] : nullptr;
}

det::Pose MaskCalibration::toStraight(const cfg::ActiveMask& mask) const
{
    return mask.turnsWithWheel && view_.masks.hub ? det::inverse(det::wheelTurn(*view_.masks.hub, wheelAngle_)) : det::Pose{};
}

// Move and turn: the rig's axes. Size: the mask's own, along which its sizes run. A turn's
// handle sits beside the axis it turns about, where it can be swung round it.
std::array<det::Vec3, 3> MaskCalibration::handleDirections(const cfg::ActiveMask& mask) const
{
    std::array<det::Vec3, 3> out;
    for (int a = 0; a < 3; ++a) {
        out[static_cast<std::size_t>(a)] = mode_ == Mode::Move ? unit(a) : mode_ == Mode::Turn ? unit((a + 1) % 3) : det::rotate(poseOf(mask).orientation, unit(a));
    }
    return out;
}

std::array<det::Vec3, 3> MaskCalibration::handlesStraight(const cfg::ActiveMask& mask) const
{
    std::array<det::Vec3, 3> out = handleDirections(mask);
    for (det::Vec3& h : out) {
        h = poseOf(mask).position + h * (reach(mask, h) + static_cast<float>(bench_.handleM));
    }
    return out;
}

std::vector<det::Vec3> MaskCalibration::handles() const
{
    const cfg::ActiveMask* mask = selectedActive();
    if (mask == nullptr || !handsOn_) {
        return {};
    }
    const det::Pose drawn = det::inverse(toStraight(*mask));
    std::vector<det::Vec3> out;
    for (const det::Vec3& h : handlesStraight(*mask)) {
        out.push_back(det::transformPoint(drawn, h));
    }
    return out;
}

// ---- Keys --------------------------------------------------------------------------------------

void MaskCalibration::changed(bool edited)
{
    for (const std::string& notice : store_.editor().notices()) {
        say_(notice);
    }
    if (edited) {
        store_.edited();
        unsaved_ = true;
        rebuild();
    }
}

bool MaskCalibration::act(cfg::BenchAction action)
{
    using A = cfg::BenchAction;
    rigmask::RigMaskEditor& editor = store_.editor();
    const cfg::MaskConfig* mask = store_.editable() ? editor.selectedMask() : nullptr;
    switch (action) {
    case A::NextMask: {
        release();
        const std::vector<rigmask::MaskListEntry> list = rigmask::listMasks(editor.config());
        if (mask != nullptr && !list.empty()) {
            const auto at = std::find_if(list.begin(), list.end(), [&](const rigmask::MaskListEntry& e) { return e.ref == *editor.selected(); });
            const std::size_t next = at == list.end() ? 0 : (static_cast<std::size_t>(at - list.begin()) + 1) % list.size();
            editor.select(list[next].ref);
            rebuild();
        }
        break;
    }
    case A::Move: release(); mode_ = Mode::Move; break;
    case A::Turn: release(); mode_ = Mode::Turn; break;
    case A::Size: release(); mode_ = Mode::Size; break;
    case A::AxisX: axis_ = 0; break;
    case A::AxisY: axis_ = 1; break;
    case A::AxisZ: axis_ = 2; break;
    case A::More: step(1.0); break;
    case A::Less: step(-1.0); break;
    case A::Finer: stepFactor_ = std::max(stepFactor_ * 0.5, 1.0 / 16.0); break;
    case A::Coarser: stepFactor_ = std::min(stepFactor_ * 2.0, 16.0); break;
    case A::MaskOnOff:
        release();  // a mask that is off must not follow the hand
        if (mask != nullptr) {
            changed(editor.setEnabled(*editor.selected(), !mask->enabled));
        }
        break;
    case A::WithWheel:
        release();
        if (mask != nullptr && !editor.setTurnsWithWheel(*editor.selected(), !mask->turnsWithWheel)) {
            say_("Only a wheel's mask can turn with the wheel.");
        } else if (mask != nullptr) {
            changed(true);
        }
        break;
    case A::Hands:
        release();
        handsOn_ = !handsOn_;
        say_(std::string("Editing by pinching: ") + (handsOn_ ? "on" : "off"));
        return true;
    case A::ShowCabin: toggleShown(cfg::MaskOwner::Rig, "cabin"); return true;
    case A::ShowWheel: toggleShown(cfg::MaskOwner::Wheel, "wheel"); return true;
    case A::ShowButtonBox: toggleShown(cfg::MaskOwner::ButtonBox, "button box"); return true;
    case A::Help: say_(help()); return true;
    case A::SeeMasks:
    case A::Surroundings:
    case A::MeasureRim:
    case A::Recenter:
    case A::Passthrough:
    case A::ViewOffset:
    case A::AddAnchor:
    case A::DeleteAnchors: return false;
    }
    saySelection();
    return true;
}

void MaskCalibration::toggleShown(cfg::MaskOwner owner, const char* name)
{
    release();
    bool& shown = shown_[static_cast<std::size_t>(owner)];
    shown = !shown;
    say_(std::string("The ") + name + " masks are " + (shown ? "shown" : "hidden") + " on the bench (not saved).");
    rebuild();
}

void MaskCalibration::step(double sign)
{
    rigmask::RigMaskEditor& editor = store_.editor();
    const cfg::MaskConfig* mask = store_.editable() ? editor.selectedMask() : nullptr;
    if (mask == nullptr) {
        return;
    }
    release();
    const std::size_t axis = static_cast<std::size_t>(axis_);
    if (mode_ == Mode::Turn) {
        const int angle = kFileAngle[axis_];
        changed(editor.setRotationDeg(angle, mask->rotationDeg[static_cast<std::size_t>(angle)] + sign * stepFactor_ * bench_.turnStepDeg));
    } else if (mode_ == Mode::Move) {
        changed(editor.setPositionCm(axis_, 100.0 * (mask->positionM[axis] + sign * stepFactor_ * bench_.moveStepM)));
    } else {
        changed(resize(axis_, sign * stepFactor_ * bench_.moveStepM, cfg::MaskConfig(*mask)));
    }
}

// The size along one of the mask's own axes, from what it was; deltaM is at one side, so a box
// or a cylinder's length changes by twice that and its middle stays.
bool MaskCalibration::resize(int axis, double deltaM, const cfg::MaskConfig& from)
{
    int slot = axis;
    double size = deltaM;
    if (from.shape == cfg::MaskShape::Box) {
        size *= 2.0;
    } else if (from.shape == cfg::MaskShape::Cylinder) {
        slot = axis == 1 ? 1 : 0;
        size *= axis == 1 ? 2.0 : 1.0;
    } else {
        slot = axis == 1 ? 1 : 0;  // along the axis: the grip's thickness
    }
    rigmask::RigMaskEditor& editor = store_.editor();
    editor.select(*editor.selected());  // the sizes as they are now are the base
    return editor.setBaseSizeCm(slot, std::max(100.0 * (rigmask::sizeSlotM(from, slot) + size), 0.1));
}

// ---- Hands ----------------------------------------------------------------------------------------

void MaskCalibration::update(const Hands& hands, float wheelAngleRad, std::int64_t nowMs)
{
    wheelAngle_ = std::isfinite(wheelAngleRad) ? wheelAngleRad : 0.0f;
    if (!drag_ && nowMs - lastLookMs_ >= bench_.saveMs) {
        lastLookMs_ = nowMs;
        if (store_.refresh()) {
            say_("rig.json was changed outside the bench and is read again.");
            rebuild();
        }
    }
    if (handsOn_ && store_.editable()) {
        if (drag_ && (hands[0].fistStarted || hands[1].fistStarted)) {
            putBack();
        } else if (drag_) {
            drag(hands);
        } else {
            for (const std::size_t h : {std::size_t{1}, std::size_t{0}}) {
                if (hands[h].pinchStarted && !drag_) {
                    grab(h, hands[h].pinchInRig);
                }
            }
        }
    }
    using Outcome = rigmask::RigMaskStore::Outcome;
    switch (store_.writeIfDue(nowMs, drag_.has_value())) {
    case Outcome::Written: lastWriteError_.clear(); break;
    case Outcome::Failed:
        if (store_.writeError() != lastWriteError_) {
            lastWriteError_ = store_.writeError();
            say_(lastWriteError_);
        }
        return;
    case Outcome::Conflict:
    case Outcome::ReadAgain:
        drag_.reset();
        store_.reload();
        unsaved_ = false;
        say_("rig.json was changed outside the bench at the same time: that version is kept, and your last change is dropped.");
        rebuild();
        return;
    case Outcome::Nothing: return;
    }
    if (unsaved_ && !drag_) {
        unsaved_ = false;
        say_("Saved.");
    }
}

void MaskCalibration::grab(std::size_t hand, det::Vec3 pinch)
{
    Drag d;
    d.hand = hand;
    rigmask::RigMaskEditor& editor = store_.editor();
    float nearest = static_cast<float>(bench_.pinchReachM);
    if (const cfg::ActiveMask* mask = selectedActive()) {
        const det::Vec3 p = det::transformPoint(toStraight(*mask), pinch);
        const std::array<det::Vec3, 3> at = handlesStraight(*mask);
        for (int a = 0; a < 3; ++a) {
            const float distance = det::length(p - at[static_cast<std::size_t>(a)]);
            if (distance <= nearest) {
                nearest = distance;
                d.axis = a;
                d.from = p;
            }
        }
    }
    if (d.axis < 0) {
        const cfg::ActiveMask* hit = nullptr;
        for (const cfg::ActiveMask& mask : view_.masks.masks) {
            const det::Vec3 p = det::transformPoint(toStraight(mask), pinch);
            const float distance = surfaceDistance(mask, p);
            if (distance <= nearest) {
                nearest = distance;
                hit = &mask;
                d.from = p;
            }
        }
        if (hit == nullptr) {
            return;
        }
        for (const rigmask::MaskListEntry& entry : rigmask::listMasks(editor.config())) {
            if (entry.ref.owner == hit->owner && entry.id == hit->id) {
                editor.select(entry.ref);
            }
        }
        rebuild();
    }
    d.mask = *editor.selectedMask();
    d.config = editor.config();
    drag_ = std::move(d);
    say_("Holding " + maskName(drag_->mask) + (drag_->axis < 0 ? "" : std::string(", ") + (mode_ == Mode::Turn ? kTurnNames : kAxisNames)[drag_->axis] + " only"));
}

void MaskCalibration::drag(const Hands& hands)
{
    const Hand& hand = hands[drag_->hand];
    const Hand& other = hands[1 - drag_->hand];
    if (!hand.pinching) {
        release();
        saySelection();
        return;
    }
    const cfg::ActiveMask* mask = selectedActive();
    if (mask == nullptr) {
        drag_.reset();
        return;
    }
    rigmask::RigMaskEditor& editor = store_.editor();
    const det::Vec3 to = det::transformPoint(toStraight(*mask), hand.pinchInRig);
    const det::Vec3 by = to - drag_->from;
    bool edited = false;
    if (drag_->axis < 0 && other.pinching) {  // both hands: the size
        const double span = det::length(hand.pinchInRig - other.pinchInRig);
        if (drag_->span <= 0.0) {
            drag_->span = std::max(span, 0.01);
            editor.select(*editor.selected());
        }
        edited = editor.setScalePercent(100.0 * std::max(span / drag_->span, 0.1));
    } else if (drag_->span > 0.0) {  // one hand let go: carry on moving from here
        drag_->span = 0.0;
        drag_->from = to;
        drag_->mask = *editor.selectedMask();
    } else if (drag_->axis < 0 || mode_ == Mode::Move) {
        for (int a = 0; a < 3; ++a) {
            if (drag_->axis < 0 || drag_->axis == a) {
                edited = editor.setPositionCm(a, 100.0 * (drag_->mask.positionM[static_cast<std::size_t>(a)] + component(by, a))) || edited;
            }
        }
    } else if (mode_ == Mode::Size) {
        edited = resize(drag_->axis, det::dot(by, handleDirections(*mask)[static_cast<std::size_t>(drag_->axis)]), drag_->mask);
    } else {
        // How far the hand swung round the axis, seen along it.
        const int b = (drag_->axis + 1) % 3, c = (drag_->axis + 2) % 3;
        const det::Vec3 was = drag_->from - poseOf(*mask).position, is = to - poseOf(*mask).position;
        const float angle = std::atan2(component(was, b) * component(is, c) - component(was, c) * component(is, b),
                                       component(was, b) * component(is, b) + component(was, c) * component(is, c));
        const std::array<double, 3>& r = drag_->mask.rotationDeg;
        const auto about = [](det::Vec3 axis, double deg) { return det::fromAxisAngle(axis, static_cast<float>(deg * det::kPi / 180.0)); };
        const std::array<double, 3> turned =
            cfg::yawPitchRollDeg(det::fromAxisAngle(unit(drag_->axis), angle) * (about(unit(1), r[0]) * (about(unit(0), r[1]) * about(unit(2), r[2]))));
        for (int a = 0; a < 3; ++a) {
            edited = editor.setRotationDeg(a, turned[static_cast<std::size_t>(a)]) || edited;
        }
    }
    if (edited) {
        store_.edited();
        unsaved_ = true;
        rebuild();
    }
}

void MaskCalibration::release() { drag_.reset(); }

void MaskCalibration::putBack()
{
    store_.editor().load(std::move(drag_->config));
    drag_.reset();
    say_("Let go: the mask is back where it was.");
    changed(true);
}

// ---- Words -------------------------------------------------------------------------------------------

void MaskCalibration::saySelection()
{
    const cfg::MaskConfig* m = store_.editable() ? store_.editor().selectedMask() : nullptr;
    if (m == nullptr) {
        say_("There is no mask to change.");
        return;
    }
    std::string line = maskName(*m) + (m->enabled ? "" : " (off)") + (m->turnsWithWheel ? " (turns with the wheel)" : "") + ": ";
    char step[48];
    if (mode_ == Mode::Turn) {
        std::snprintf(step, sizeof step, "%.2f degrees", stepFactor_ * bench_.turnStepDeg);
    } else {
        std::snprintf(step, sizeof step, "%.2f mm", 1000.0 * stepFactor_ * bench_.moveStepM);
    }
    line += std::string(mode_ == Mode::Move ? "move" : mode_ == Mode::Turn ? "turn" : "size") + ", " + (mode_ == Mode::Turn ? kTurnNames : kAxisNames)[axis_] +
            ", step " + step + "; at " + centimetres(m->positionM[0]) + ", " + centimetres(m->positionM[1]) + ", " + centimetres(m->positionM[2]) + " cm; size";
    for (int s = 0; s < rigmask::sizeSlotCount(m->shape); ++s) {
        line += (s == 0 ? " " : " x ") + centimetres(rigmask::sizeSlotM(*m, s));
    }
    say_(line + " cm");
}

std::string MaskCalibration::help() const
{
    using A = cfg::BenchAction;
    const auto key = [this](A a) { return cfg::keyName(bench_.keys[static_cast<std::size_t>(a)]); };
    return "Bench keys (input.json, \"bench\"), typed in this console or the mirror window:\n"
           "  " + key(A::NextMask) + "  next mask; " + key(A::MaskOnOff) + "  on or off; " + key(A::WithWheel) + "  turns with the wheel or not\n"
           "  " + key(A::Move) + " / " + key(A::Turn) + " / " + key(A::Size) + "  move, turn or resize with " + key(A::More) + " and " + key(A::Less) + " or the three handles\n"
           "  " + key(A::AxisX) + " / " + key(A::AxisY) + " / " + key(A::AxisZ) + "  left/right, up/down, toward/away from you; " + key(A::Finer) + " / " + key(A::Coarser) + "  smaller or bigger steps\n"
           "  " + key(A::SeeMasks) + "  the real world through the masks, or solid shapes; " + key(A::Surroundings) + "  dark surroundings; " + key(A::Passthrough) + "  passthrough\n"
           "  " + key(A::ShowCabin) + " / " + key(A::ShowWheel) + " / " + key(A::ShowButtonBox) + "  hide or show the cabin, wheel or button box masks here\n"
           "  " + key(A::MeasureRim) + "  measure the real wheel rim with your hand; " + key(A::Recenter) + "  put the rig where you sit\n"
           "  " + key(A::Hands) + "  pinching on or off; " + key(A::Help) + "  this help; Esc  quit\n"
           "Hands (--use-hands): pinch a mask to move it, a handle for one direction only, with both hands to resize; a fist puts it back.\n"
           "Every change is saved to rig.json by itself.";
}

}  // namespace srxr::frontend::calibration
