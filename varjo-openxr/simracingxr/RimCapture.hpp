#pragma once

// RimCapture: measures the real wheel rim on the bench (M6; SR-02, SR-10, IF-06, UT-20).
//
// The person holds the rim between thumb and index finger and keeps still: the middle
// between the two fingertips is the middle of the grip there, and becomes a point. After
// enough points around the rim, Enter fits a ring through them and puts it into rig.json
// (the active wheel's rim mask) and calibration.json (how good the fit was).
//
// Points are in rig space, so the same rig.json fits in the game: rig space is the centre
// the layer saved in rig-anchor.json, in the room's space (STAGE). Without that centre
// there is nothing to measure against, and start says so.
//
// Plain C++17, no OpenXR or Direct3D: main.cpp hands in poses and draws the result. Files go
// through Access, so a test needs no disk. Bench setup, not a game's frame path: it may
// allocate.

#include "ConfigLoader.h"
#include "RigMath.h"
#include "WheelCalibration.h"

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The centre, as the layer saves it (RigAnchorStore).
inline constexpr const char* kAnchorFileName = "rig-anchor.json";

class RimCapture
{
public:
    struct Access {
        std::filesystem::path folder;  // the config folder; empty: there is none
        srxr::config::FileReader read;
        // Replaces a whole file in one step.
        std::function<bool(const std::filesystem::path& file, const std::string& text, std::string& error)> write;
        std::function<void(const std::string& line)> say;  // for the person, without a line end
    };
    // handTracking: the runtime gives hand joints (--use-hands).
    RimCapture(Access access, bool handTracking);

    bool active() const { return m_sampler.has_value(); }

    // True when the key was for this: o always; while active also p (add now), u (undo),
    // l (the other hand) and Enter (fit and save).
    bool handleKey(char key);

    // Left and right: the middle between thumb and index tip, in the bench's app space;
    // nullopt while not tracked.
    using Hands = std::array<std::optional<srxr::detection::Vec3>, 2>;

    // Once per frame while active. stageInApp: nullopt while STAGE can't be located.
    void update(const std::optional<srxr::detection::Pose>& stageInApp, const Hands& handsInApp, double timeSeconds);

    // What to draw over passthrough, in app space. Empty while STAGE isn't located.
    struct Drawing {
        std::vector<srxr::detection::Vec3> points;
        std::vector<srxr::detection::Vec3> ring;  // along the fitted circle; empty without a fit
        std::optional<srxr::detection::Vec3> hand;
    };
    Drawing drawing() const;

private:
    void start();
    void stop();
    void save();
    void pointsChanged();  // fits again and says how good it is
    const char* handName() const { return m_hand == 0 ? "left" : "right"; }

    Access m_access;
    bool m_handTracking = false;
    std::size_t m_hand = 1;

    // While active:
    std::optional<srxr::detection::RimSampler> m_sampler;
    srxr::detection::RimFitLimits m_limits;
    srxr::detection::Pose m_anchorInStage;
    std::optional<srxr::detection::RimFit> m_fit;
    std::string m_whyNoFit;
    bool m_undoWritten = false;  // of this capture
    std::optional<srxr::detection::Pose> m_rigInApp;
    std::optional<srxr::detection::Vec3> m_handInApp;
    bool m_saidNoStage = false;
};
