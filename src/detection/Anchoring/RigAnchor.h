#pragma once

// RigAnchor: keeps the rig where it is in the room (plan: Module design, Anchoring;
// SR-04, IF-04, UT-11, UT-12).
//
// Two spaces:
//   - Anchor space is fixed to the room (OpenXR STAGE). The anchor is stored in it.
//   - Game space is whatever the game draws in. A recentre may move it at any time.
// Each frame the caller says where anchor space is in game space, and
//   rig in game space = anchor space in game space * anchor.
// A recentre changes the first factor by the opposite of what it does to game space, so
// the rig stays where it is in the room.
//
// This module knows no OpenXR and does no file access: poses come in through IF-02, and
// the caller reads and writes the text form.

#include "RigMath.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace srxr::detection
{
// The level head pose: the head's position, turned only by the head's yaw (about +Y of
// the space the pose is given in). Pitch and roll are dropped, so looking down while
// pressing the key does not tilt the rig. Looking straight up or down gives yaw 0. The
// same rule as seatedAnchorFromHeadPose in the bench. No result when the pose is not
// finite or its quaternion is zero.
std::optional<Pose> levelHeadPose(const Pose& head);

// Not thread-safe: use one instance from one thread (the frame thread). No member
// allocates, locks or throws.
class RigAnchor
{
public:
    // The centre key: the anchor becomes the level head pose, expressed in anchor space.
    // The head is levelled in anchor space, so the rig is level to the room even when game
    // space is tilted. Both poses must be from the same moment. Returns false and keeps the
    // old anchor when either pose is not finite or has a zero quaternion. The anchor space
    // given here also becomes the held one, so a tracking loss right after the key holds.
    bool recenter(const Pose& headInGame, const Pose& anchorSpaceInGame) noexcept;

    // A loaded anchor, given in anchor space and used as it is (not levelled). Returns
    // false and keeps the old anchor when the pose is not finite or has a zero quaternion.
    bool set(const Pose& anchorInAnchorSpace) noexcept;

    bool isSet() const noexcept { return anchor_.has_value(); }

    // The anchor in anchor space, for saving. Empty until recenter or set succeeds.
    const std::optional<Pose>& anchor() const noexcept { return anchor_; }

    // The rig pose in game space for this frame. Pass std::nullopt when anchor space could
    // not be located; an invalid pose counts as not located. The last located anchor space
    // is then used again, so the rig pose holds. Call it every frame, also before an anchor
    // is set. No result while no anchor is set or anchor space was never located.
    //
    // Holding is right for a short tracking loss, because game space did not move. It is
    // wrong when a recentre happens during the loss: game space jumped, and the held pose
    // is off by that jump until anchor space is located again (the first located frame is
    // right again, and the anchor itself is never affected). This class cannot see that
    // jump; a caller that is told about it calls forgetHeldPose().
    std::optional<Pose> rigPoseInGame(const std::optional<Pose>& anchorSpaceInGame) noexcept;

    // Game space moved (OpenXR: a reference space change event, once its change time is
    // reached): there is no rig pose until anchor space is located again. No pose is better
    // than a wrong one, which would cut the mask out of the wrong part of the game's
    // picture. Keeps the anchor.
    void forgetHeldPose() noexcept { anchorSpaceInGame_.reset(); }

private:
    std::optional<Pose> anchor_;             // in anchor space, unit quaternion
    std::optional<Pose> anchorSpaceInGame_;  // last located, unit quaternion
};

// --- Text form (UT-12) -----------------------------------------------------------
//
// One JSON object, the content of rig-anchor.json, which only the layer writes:
//   {"version": 1, "position_m": [x, y, z], "orientation": [x, y, z, w]}
// The numbers do not depend on the locale and keep every bit of the floats. These two
// allocate, so they do not belong on the per-frame path.

inline constexpr int kAnchorTextVersion = 1;

// Longest text the parser looks at. A limit of the format, several times what
// anchorToText writes, so a wrong file is refused before it is read through.
inline constexpr std::size_t kMaxAnchorTextLength = 1024;

// How far the length of a stored quaternion may be from 1. A limit of the format: wide
// enough for values rounded by hand to four decimals, and narrow enough to refuse most
// damaged digits.
inline constexpr double kAnchorUnitTolerance = 1e-3;

// No result when the pose is not finite or has a zero quaternion (or memory runs out), so
// a bad anchor never reaches the file.
std::optional<std::string> anchorToText(const Pose& anchor) noexcept;

struct AnchorParse {
    std::optional<Pose> anchor;  // empty when the text was refused
    std::string error;           // why, starting with the field where there is one
};

// Reads the text form. Fields may be in any order, with JSON whitespace anywhere. Refuses
// anything else: damaged, truncated or over-long text, a missing, repeated or unknown
// field, a wrong count, a number that is not finite as a float, a quaternion that is not
// near unit length, another version. Never throws; when memory runs out the anchor and
// possibly the error are empty.
AnchorParse anchorFromText(std::string_view text) noexcept;
}  // namespace srxr::detection
