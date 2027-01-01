#pragma once

// HandMask: the mask volumes of the person's hands (M9; SR-05, UT-13). Each tracked hand is
// capsules along its bones; a hand that isn't tracked keeps its last capsules for holdS, and
// after that the rim's tube, grown by wheelGrowM, shows whatever holds the wheel.
//
// Plain C++17, no OpenXR: joints come in as the runtime's 26 in the order of
// XR_EXT_hand_tracking (XrHandJointEXT). The constructor allocates; update never does, so the
// layer calls it on the frame path.
//
// The mesh always has the same layout, so its indices go to the GPU once: shell after shell
// (the core, then each soft ring), in each shell every capsule of both hands, then the rim.
// What isn't shown is squeezed into one point with alpha 1. Triangles wind counter-clockwise
// seen from outside, as MaskGeometry's.

#include "MaskGeometry.h"
#include "PoseFilter.h"
#include "RigMath.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace srxr::detection
{
inline constexpr std::size_t kHandJoints = 26;
inline constexpr std::size_t kHandBones = 28;  // 24 along the fingers and palm, 4 across the knuckles
inline constexpr uint32_t kMaxHandSoftSteps = 3;

struct HandJoint {
    Vec3 position;
    float radius = 0.0f;
    bool valid = false;
};

struct HandJoints {
    bool tracked = false;
    std::array<HandJoint, kHandJoints> joints;
};

struct HandMaskSettings {
    bool enabled = false;
    float marginM = 0.0f;     // added to every joint's radius
    float softM = 0.0f;       // soft edge outside that, in softSteps rings
    uint32_t softSteps = 0;   // 0 to kMaxHandSoftSteps
    float realWorld = 1.0f;
    float holdS = 0.0f;       // how long a lost hand keeps its last place
    float wheelGrowM = 0.0f;  // the rim's tube grows by this much while a hand is lost
    float stillMarginM = 0.0f;   // more margin for the hands while the car is still
    float stillBelowMps = 0.0f;  // for the caller, who knows the speed
    float widenS = 0.0f;         // how long the margin takes to get there and back
    PointFilterSettings filter;
    std::optional<Torus> rim;  // rig space; empty: nothing shows for a lost hand
};

class HandMask
{
public:
    static constexpr uint32_t kCapsuleSegments = 8;
    static constexpr uint32_t kCapsuleVertices = 2 + 4 * kCapsuleSegments;
    static constexpr uint32_t kRimMajorSegments = 32;
    static constexpr uint32_t kRimMinorSegments = 8;
    static constexpr uint32_t kShellVertices =
        static_cast<uint32_t>(2 * kHandBones) * kCapsuleVertices + kRimMajorSegments * kRimMinorSegments;
    static constexpr uint32_t kShellIndices =
        static_cast<uint32_t>(2 * kHandBones) * 24 * kCapsuleSegments + 6 * kRimMajorSegments * kRimMinorSegments;
    static constexpr uint32_t kMaxVertices = (1 + kMaxHandSoftSteps) * kShellVertices;

    HandMask();

    // Forgets where the hands were (a new session, or another space).
    void reset();

    // The mesh for this frame, in the space the joints are in. rigInSpace: where the rig is
    // in it. still: the car stands still or is in the pits. False: nothing to show.
    bool update(const HandMaskSettings& settings, const std::array<HandJoints, 2>& hands, int64_t timeNs, const Pose& rigInSpace, bool still = false);

    const std::vector<uint32_t>& indices() const { return m_indices; }  // for every shell there can be
    const std::vector<Vec3>& positions() const { return m_positions; }
    const std::vector<float>& alphas() const { return m_alphas; }
    uint32_t vertexCount() const { return m_shells * kShellVertices; }  // of the latest update
    uint32_t indexCount() const { return m_shells * kShellIndices; }
    uint32_t coreIndexCount() const { return m_shells > 0 ? kShellIndices : 0; }

    bool handShown(std::size_t hand) const { return m_shown[hand]; }
    bool rimShown() const { return m_rimShown; }
    bool widened() const { return m_wide > 0.0f; }

private:
    struct Hand {
        std::array<PointFilter, kHandJoints> filters;
        std::array<HandJoint, kHandJoints> joints;  // filtered
        bool seen = false;
        int64_t seenNs = 0;
    };

    std::array<Hand, 2> m_hands;
    std::vector<uint32_t> m_indices;
    std::vector<Vec3> m_positions;
    std::vector<float> m_alphas;
    uint32_t m_shells = 0;
    std::array<bool, 2> m_shown{};
    bool m_rimShown = false;
    float m_wide = 0.0f;  // 0 to 1: how much of stillMarginM is there
    std::optional<int64_t> m_lastNs;
};
}  // namespace srxr::detection
