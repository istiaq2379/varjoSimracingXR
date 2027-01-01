#pragma once

// MaskCalibration: lining up rig.json's masks with the real rig on the bench, by keys, by
// pinching a mask and by three handles around it (M8; SR-14, IF-06, UT-09, UT-10). Owner:
// frontend-dev.
//
// Everything is in rig space, as rig.json. A mask that turns with the wheel is taken hold of
// where it is drawn, at the wheel's angle, and saved as it is with the wheel straight.
// Changes go through the launcher's RigMaskStore: the same limits and checks, and rig.json is
// written by itself, so the launcher and a running game follow.
//
// Plain C++17, no OpenXR or Direct3D: the bench hands in hands and draws view(). Bench setup,
// not a game's frame path: it may allocate.

#include "InputConfig.h"
#include "RigConfig.h"
#include "RigMaskStore.h"
#include "RigMath.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::calibration {

class MaskCalibration {
public:
    enum class Mode { Move, Turn, Size };

    // store and say (one line for the person, without a line end) must outlive this.
    MaskCalibration(rigmask::RigMaskStore& store, const config::BenchConfig& bench, std::function<void(const std::string&)> say);

    // Reads rig.json and says what it found.
    void start();

    // False when the action isn't for this (the bench's own: see_masks, recenter, ...).
    bool act(config::BenchAction action);

    struct Hand {
        bool pinching = false;
        bool pinchStarted = false;  // this frame
        bool fistStarted = false;   // this frame: lets go and puts the mask back
        detection::Vec3 pinchInRig;
    };
    using Hands = std::array<Hand, 2>;

    // Once per frame: moves what is held, saves when due, and picks up a change made in the
    // launcher. wheelAngleRad: 0 while the wheel isn't read.
    void update(const Hands& hands, float wheelAngleRad, std::int64_t nowMs);

    // Writes at once what isn't written yet. When the bench ends.
    void flush() { store_.flush(); }

    struct View {
        config::ActiveMasks masks;  // switched on and not hidden, as the layer draws them
        int selected = -1;          // in masks.masks; -1 when it is off, hidden or there is none
    };
    const View& view() const { return view_; }
    // True once after view changed.
    bool takeViewChanged();

    // The selected mask's handles for x, y and z, where they are drawn. Empty without one.
    std::vector<detection::Vec3> handles() const;
    // The handle held now, 0 to 2, or -1.
    int heldHandle() const { return drag_ ? drag_->axis : -1; }

    Mode mode() const { return mode_; }
    bool holding() const { return drag_.has_value(); }
    std::string help() const;

private:
    struct Drag {
        std::size_t hand = 0;
        int axis = -1;  // a handle's, or -1: the mask itself
        detection::Vec3 from;
        config::MaskConfig mask;     // as it was
        config::RigConfig config;    // as it was, for a fist
        double span = 0.0;           // between both hands when the second took hold; 0: one hand
    };

    void rebuild();
    void changed(bool edited);
    void step(double sign);
    bool resize(int axis, double deltaM, const config::MaskConfig& from);
    void grab(std::size_t hand, detection::Vec3 pinch);
    void drag(const Hands& hands);
    void release();
    void putBack();
    void toggleShown(config::MaskOwner owner, const char* name);
    void saySelection();
    const config::ActiveMask* selectedActive() const;
    // From where a mask is drawn to where it is with the wheel straight.
    detection::Pose toStraight(const config::ActiveMask& mask) const;
    std::array<detection::Vec3, 3> handleDirections(const config::ActiveMask& mask) const;
    std::array<detection::Vec3, 3> handlesStraight(const config::ActiveMask& mask) const;

    rigmask::RigMaskStore& store_;
    const config::BenchConfig bench_;
    std::function<void(const std::string&)> say_;

    Mode mode_ = Mode::Move;
    int axis_ = 0;
    double stepFactor_ = 1.0;
    bool handsOn_ = true;
    std::array<bool, 3> shown_{{true, true, true}};  // by MaskOwner
    float wheelAngle_ = 0.0f;
    std::optional<Drag> drag_;
    View view_;
    bool viewChanged_ = false;
    bool unsaved_ = false;
    std::string lastWriteError_;
    std::int64_t lastLookMs_ = 0;
};

// How far a point is from the mask's surface, inside or outside, metres.
float surfaceDistance(const config::ActiveMask& mask, detection::Vec3 pointInRig);

}  // namespace srxr::frontend::calibration
