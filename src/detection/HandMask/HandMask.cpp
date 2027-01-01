// HandMask (M9; SR-05, UT-13).
#include "HandMask.h"

#include <algorithm>
#include <cmath>

namespace srxr::detection
{
namespace
{
struct Bone {
    uint8_t from;
    uint8_t to;
};
// Joints: 0 palm, 1 wrist, thumb 2 to 5, then index, middle, ring and little finger, five each.
constexpr Bone kBones[] = {
    {1, 2}, {2, 3}, {3, 4}, {4, 5},
    {1, 6}, {6, 7}, {7, 8}, {8, 9}, {9, 10},
    {1, 11}, {11, 12}, {12, 13}, {13, 14}, {14, 15},
    {1, 16}, {16, 17}, {17, 18}, {18, 19}, {19, 20},
    {1, 21}, {21, 22}, {22, 23}, {23, 24}, {24, 25},
    {3, 7}, {7, 12}, {12, 17}, {17, 22},  // across: thumb to index, then the knuckles
};
static_assert(sizeof(kBones) / sizeof(kBones[0]) == kHandBones, "one capsule per bone");

constexpr uint32_t kSegments = HandMask::kCapsuleSegments;
constexpr float kTwoPi = 6.2831853f;
constexpr float kDiagonal = 0.70710678f;

// Points evenly round a circle.
template <std::size_t N>
std::array<std::array<float, 2>, N> circle()
{
    std::array<std::array<float, 2>, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        const float angle = kTwoPi * static_cast<float>(i) / static_cast<float>(N);
        out[i] = {std::cos(angle), std::sin(angle)};
    }
    return out;
}

// A ball at each end and the surface between: pole, four rings, pole.
void capsule(Vec3* out, Vec3 a, float radiusA, Vec3 b, float radiusB)
{
    static const auto round = circle<kSegments>();
    Vec3 axis = b - a;
    const float n = length(axis);
    axis = n > 1e-6f ? axis * (1.0f / n) : Vec3{0.0f, 1.0f, 0.0f};
    Vec3 u = cross(axis, std::fabs(axis.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f});
    u = u * (1.0f / length(u));
    const Vec3 v = cross(axis, u);
    const auto ring = [&](Vec3 center, float radius, float along) {
        const float across = std::sqrt(1.0f - along * along) * radius;
        for (const auto& p : round) {
            *out++ = center + axis * (along * radius) + u * (across * p[0]) + v * (across * p[1]);
        }
    };
    *out++ = a - axis * radiusA;
    ring(a, radiusA, -kDiagonal);
    ring(a, radiusA, 0.0f);
    ring(b, radiusB, 0.0f);
    ring(b, radiusB, kDiagonal);
    *out = b + axis * radiusB;
}

void capsuleIndices(std::vector<uint32_t>& out, uint32_t first)
{
    const uint32_t last = first + HandMask::kCapsuleVertices - 1;
    const auto at = [first](uint32_t ring, uint32_t segment) { return first + 1 + ring * kSegments + segment % kSegments; };
    for (uint32_t j = 0; j < kSegments; ++j) {
        out.insert(out.end(), {first, at(0, j + 1), at(0, j)});
        for (uint32_t ring = 0; ring < 3; ++ring) {
            out.insert(out.end(), {at(ring, j), at(ring, j + 1), at(ring + 1, j + 1), at(ring, j), at(ring + 1, j + 1), at(ring + 1, j)});
        }
        out.insert(out.end(), {last, at(3, j), at(3, j + 1)});
    }
}

void rimTube(Vec3* out, const Pose& pose, float major, float minor)
{
    static const auto round = circle<HandMask::kRimMajorSegments>();
    static const auto tube = circle<HandMask::kRimMinorSegments>();
    for (const auto& a : round) {
        for (const auto& b : tube) {
            const float across = major + minor * b[0];
            *out++ = transformPoint(pose, {across * a[0], minor * b[1], across * a[1]});
        }
    }
}

void rimIndices(std::vector<uint32_t>& out, uint32_t first)
{
    constexpr uint32_t kMajor = HandMask::kRimMajorSegments;
    constexpr uint32_t kMinor = HandMask::kRimMinorSegments;
    const auto at = [first](uint32_t i, uint32_t j) { return first + (i % kMajor) * kMinor + j % kMinor; };
    for (uint32_t i = 0; i < kMajor; ++i) {
        for (uint32_t j = 0; j < kMinor; ++j) {
            out.insert(out.end(), {at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i, j), at(i + 1, j + 1), at(i + 1, j)});
        }
    }
}

bool usable(const HandJoint& joint) { return joint.valid && isFinite(joint.position) && std::isfinite(joint.radius); }
}  // namespace

HandMask::HandMask()
    : m_positions(kMaxVertices)
    , m_alphas(kMaxVertices, 1.0f)
{
    m_indices.reserve((1 + kMaxHandSoftSteps) * static_cast<std::size_t>(kShellIndices));
    for (uint32_t shell = 0; shell <= kMaxHandSoftSteps; ++shell) {
        uint32_t first = shell * kShellVertices;
        for (std::size_t k = 0; k < 2 * kHandBones; ++k, first += kCapsuleVertices) {
            capsuleIndices(m_indices, first);
        }
        rimIndices(m_indices, first);
    }
}

void HandMask::reset()
{
    m_hands = {};
    m_shells = 0;
    m_shown = {};
    m_rimShown = false;
    m_lastNs.reset();  // the margin stays as it is: the car is where it was
}

bool HandMask::update(const HandMaskSettings& settings, const std::array<HandJoints, 2>& hands, int64_t timeNs, const Pose& rigInSpace, bool still)
{
    const float dt = m_lastNs ? std::max(static_cast<float>(static_cast<double>(timeNs - *m_lastNs) * 1.0e-9), 0.0f) : 0.0f;
    m_lastNs = timeNs;
    const float step = settings.widenS > 0.0f ? dt / settings.widenS : 1.0f;
    m_wide = std::clamp(m_wide + (still ? step : -step), 0.0f, 1.0f);
    m_shells = 0;
    m_shown = {};
    m_rimShown = false;
    if (!settings.enabled || settings.realWorld <= 0.0f) {
        return false;
    }
    bool lost = false;
    for (std::size_t h = 0; h < 2; ++h) {
        Hand& hand = m_hands[h];
        bool boneThere = false;
        for (const Bone& bone : kBones) {
            boneThere |= usable(hands[h].joints[bone.from]) && usable(hands[h].joints[bone.to]);
        }
        if (hands[h].tracked && boneThere) {
            for (std::size_t j = 0; j < kHandJoints; ++j) {
                const HandJoint& raw = hands[h].joints[j];
                hand.joints[j].valid = usable(raw);
                if (!hand.joints[j].valid) {
                    hand.filters[j].reset();
                    continue;
                }
                hand.joints[j].position = hand.filters[j].filter(settings.filter, raw.position, timeNs);
                hand.joints[j].radius = std::max(raw.radius, 0.0f);
            }
            hand.seen = true;
            hand.seenNs = timeNs;
        } else if (hand.seen) {
            const double ageS = static_cast<double>(timeNs - hand.seenNs) * 1.0e-9;
            if (ageS < 0.0 || ageS > static_cast<double>(settings.holdS)) {
                hand = Hand{};
            }
        }
        m_shown[h] = hand.seen;
        lost |= !hand.seen;
    }
    m_rimShown = lost && settings.rim && isValid(*settings.rim);
    if (!m_shown[0] && !m_shown[1] && !m_rimShown) {
        return false;
    }

    const uint32_t rings = settings.softM > 0.0f ? std::min(settings.softSteps, kMaxHandSoftSteps) : 0;
    const float wide = m_wide * settings.stillMarginM;
    const float core = 1.0f - std::min(settings.realWorld, 1.0f);
    Vec3* out = m_positions.data();
    float* alpha = m_alphas.data();
    const auto hide = [&](uint32_t count) {
        std::fill_n(out, count, Vec3{});
        std::fill_n(alpha, count, 1.0f);
        out += count;
        alpha += count;
    };
    for (uint32_t shell = 0; shell <= rings; ++shell) {
        const float grow = settings.marginM + (rings > 0 ? settings.softM * static_cast<float>(shell) / static_cast<float>(rings) : 0.0f);
        const float shellAlpha = core + (1.0f - core) * static_cast<float>(shell) / static_cast<float>(rings + 1);
        for (std::size_t h = 0; h < 2; ++h) {
            for (const Bone& bone : kBones) {
                const HandJoint& a = m_hands[h].joints[bone.from];
                const HandJoint& b = m_hands[h].joints[bone.to];
                if (!m_shown[h] || !a.valid || !b.valid) {
                    hide(kCapsuleVertices);
                    continue;
                }
                capsule(out, a.position, a.radius + wide + grow, b.position, b.radius + wide + grow);
                std::fill_n(alpha, kCapsuleVertices, shellAlpha);
                out += kCapsuleVertices;
                alpha += kCapsuleVertices;
            }
        }
        constexpr uint32_t kRimVertices = kRimMajorSegments * kRimMinorSegments;
        if (!m_rimShown) {
            hide(kRimVertices);
            continue;
        }
        // Never so thick that the ring closes.
        const float minor = std::min(settings.rim->minorRadius + settings.wheelGrowM + grow, 0.95f * settings.rim->majorRadius);
        rimTube(out, compose(rigInSpace, settings.rim->pose), settings.rim->majorRadius, minor);
        std::fill_n(alpha, kRimVertices, shellAlpha);
        out += kRimVertices;
        alpha += kRimVertices;
    }
    m_shells = rings + 1;
    return true;
}
}  // namespace srxr::detection
