#pragma once

// PoseFilter: steadies a tracked point without making it lag (M9; SR-05, UT-21). The One
// Euro filter (Casiez, Roussel, Vogel, CHI 2012): a low-pass whose cutoff rises with speed,
// so a still hand doesn't shiver and a fast one isn't left behind. Header only, plain C++17;
// nothing allocates or throws.

#include "RigMath.h"

#include <cstdint>

namespace srxr::detection
{
struct PointFilterSettings {
    float minCutoffHz = 1.5f;    // at rest: lower is steadier
    float speedGain = 30.0f;     // Hz added per m/s: higher lags less
    float speedCutoffHz = 5.0f;  // the low-pass on the speed itself
};

class PointFilter
{
public:
    void reset() { m_set = false; }

    // The filtered point at timeNs. A time that doesn't move on gives the last result.
    Vec3 filter(const PointFilterSettings& settings, Vec3 raw, int64_t timeNs)
    {
        if (!m_set) {
            m_set = true;
            m_timeNs = timeNs;
            m_raw = m_value = raw;
            m_velocity = {};
            return raw;
        }
        if (timeNs <= m_timeNs) {
            return m_value;
        }
        const float dt = static_cast<float>(static_cast<double>(timeNs - m_timeNs) * 1.0e-9);
        const Vec3 velocity = (raw - m_raw) * (1.0f / dt);
        m_velocity = m_velocity + (velocity - m_velocity) * share(settings.speedCutoffHz, dt);
        m_value = m_value + (raw - m_value) * share(settings.minCutoffHz + settings.speedGain * length(m_velocity), dt);
        m_raw = raw;
        m_timeNs = timeNs;
        return m_value;
    }

private:
    // How much of the new sample a low-pass with this cutoff takes, 0 to 1.
    static float share(float cutoffHz, float dt)
    {
        const float turn = 6.2831853f * cutoffHz * dt;
        return std::isfinite(turn) ? turn / (turn + 1.0f) : 1.0f;  // no filter: an infinite cutoff
    }

    bool m_set = false;
    int64_t m_timeNs = 0;
    Vec3 m_raw;
    Vec3 m_value;
    Vec3 m_velocity;
};
}  // namespace srxr::detection
