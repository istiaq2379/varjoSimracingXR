#pragma once

// GpuTimes: the GPU times of one timing window (SR-07, UT-14). Fixed room, no allocation.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace srxr
{
class GpuTimes
{
public:
    static constexpr std::size_t kRoom = 512;  // over a second at any refresh rate; later ones only count in mean and max

    void add(double ms)
    {
        if (m_count < kRoom) {
            m_ms[m_count] = ms;
        }
        ++m_count;
        m_sum += ms;
        m_max = (std::max)(m_max, ms);
    }

    // p99 by nearest rank, as FrameTimer's. 0 without samples. Starts the next window.
    void take(uint32_t& count, double& mean, double& p99, double& max)
    {
        count = static_cast<uint32_t>(m_count);
        mean = m_count > 0 ? m_sum / static_cast<double>(m_count) : 0.0;
        max = m_max;
        const std::size_t stored = (std::min)(m_count, kRoom);
        p99 = 0.0;
        if (stored > 0) {
            double* at = m_ms + ((stored * 99 + 99) / 100 - 1);
            std::nth_element(m_ms, at, m_ms + stored);
            p99 = *at;
        }
        m_count = 0;
        m_sum = 0.0;
        m_max = 0.0;
    }

private:
    double m_ms[kRoom] = {};
    std::size_t m_count = 0;
    double m_sum = 0.0;
    double m_max = 0.0;
};
}  // namespace srxr
