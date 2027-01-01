#include "WheelShare.h"

#include <cmath>
#include <cstring>

namespace srxr::wheel
{
namespace
{
uint32_t ticksOf(int64_t steadyNs) noexcept { return static_cast<uint32_t>(static_cast<uint64_t>(steadyNs / kWheelTickNs)); }

bool isGood(float angleRad) noexcept { return std::isfinite(angleRad) && std::fabs(angleRad) <= kMaxWheelAngleRad; }

// A time of the block that is at most kCarMaxAgeNs away from now.
bool isFresh(uint32_t ticks, int64_t steadyNs) noexcept
{
    const int32_t age = static_cast<int32_t>(ticksOf(steadyNs) - ticks);
    return age <= kCarMaxAgeNs / kWheelTickNs && age >= -(kCarMaxAgeNs / kWheelTickNs);
}

float angleOf(uint64_t sample) noexcept
{
    const uint32_t bits = static_cast<uint32_t>(sample);
    float angle = 0.0f;
    std::memcpy(&angle, &bits, sizeof(angle));
    return angle;
}
}  // namespace

bool WheelShareWriter::start(PanelError& error) noexcept
{
    stop();
    m_block = m_os.createBlock(error);
    if (m_block == nullptr) {
        return false;
    }
    // A block a game still holds keeps its last angle until the first publish.
    if (m_block->magic.load(std::memory_order_relaxed) != kWheelMagic || m_block->version.load(std::memory_order_relaxed) != kWheelVersion) {
        m_block->sample.store(0, std::memory_order_relaxed);
        m_block->car.store(0, std::memory_order_relaxed);
        m_block->buttonsAt.store(0, std::memory_order_relaxed);
        m_block->version.store(kWheelVersion, std::memory_order_relaxed);
        m_block->magic.store(kWheelMagic, std::memory_order_release);
    }
    return true;
}

bool WheelShareWriter::publish(float angleRad, int64_t steadyNs) noexcept
{
    if (m_block == nullptr || !isGood(angleRad)) {
        return false;
    }
    uint32_t bits = 0;
    std::memcpy(&bits, &angleRad, sizeof(bits));
    const uint32_t ticks = ticksOf(steadyNs);
    // "| 1": straight ahead at tick 0 must not look like "none yet".
    m_block->sample.store((static_cast<uint64_t>(ticks | 1u) << 32) | bits, std::memory_order_release);
    return true;
}

bool WheelShareWriter::publishCar(const CarState& car, int64_t steadyNs) noexcept
{
    if (m_block == nullptr || !(car.speedMps >= 0.0f && car.speedMps <= 1000.0f)) {
        return false;
    }
    const uint32_t low = static_cast<uint32_t>(car.speedMps * 100.0f) | (car.inPits ? kCarInPits : 0u);
    m_block->car.store((static_cast<uint64_t>(ticksOf(steadyNs) | 1u) << 32) | low, std::memory_order_release);
    return true;
}

bool WheelShareWriter::publishButtons(const PressedButtons& pressed, int64_t steadyNs) noexcept
{
    if (m_block == nullptr) {
        return false;
    }
    for (size_t i = 0; i < kMaxPressedButtons; ++i) {
        m_block->buttons[i].store(pressed[i], std::memory_order_relaxed);
    }
    m_block->buttonsAt.store(ticksOf(steadyNs) | 1u, std::memory_order_release);
    return true;
}

void WheelShareWriter::stop() noexcept
{
    m_block = nullptr;
    m_os.closeBlock();
}

bool WheelShareReader::attached(int64_t steadyNs) noexcept
{
    if (m_block == nullptr && (!m_lastLookupNs || steadyNs - *m_lastLookupNs >= m_lookupIntervalNs)) {
        m_lastLookupNs = steadyNs;
        m_block = m_os.openBlock();
    }
    return m_block != nullptr && m_block->magic.load(std::memory_order_acquire) == kWheelMagic &&
           m_block->version.load(std::memory_order_relaxed) == kWheelVersion;
}

std::optional<CarState> WheelShareReader::car(int64_t steadyNs) noexcept
{
    const uint64_t car = attached(steadyNs) ? m_block->car.load(std::memory_order_acquire) : 0;
    if (car == 0 || !isFresh(static_cast<uint32_t>(car >> 32), steadyNs)) {
        return std::nullopt;
    }
    const uint32_t low = static_cast<uint32_t>(car);
    return CarState{static_cast<float>(low & ~kCarInPits) / 100.0f, (low & kCarInPits) != 0};
}

PressedButtons WheelShareReader::buttons(int64_t steadyNs) noexcept
{
    PressedButtons pressed{};
    const uint64_t at = attached(steadyNs) ? m_block->buttonsAt.load(std::memory_order_acquire) : 0;
    if (at != 0 && isFresh(static_cast<uint32_t>(at), steadyNs)) {
        for (size_t i = 0; i < kMaxPressedButtons; ++i) {
            pressed[i] = m_block->buttons[i].load(std::memory_order_relaxed);
        }
    }
    return pressed;
}

std::optional<WheelAngle> WheelShareReader::read(int64_t steadyNs) noexcept
{
    if (attached(steadyNs)) {
        const uint64_t sample = m_block->sample.load(std::memory_order_acquire);
        if (sample != 0 && isGood(angleOf(sample))) {
            m_sample = sample;
        }
    }
    if (!m_sample) {
        return std::nullopt;
    }
    // A time just ahead of ours ("| 1", or another core's clock) is age 0.
    const int32_t age = static_cast<int32_t>(ticksOf(steadyNs) - static_cast<uint32_t>(*m_sample >> 32));
    return WheelAngle{angleOf(*m_sample), age > 0 ? age * kWheelTickNs : 0};
}
}  // namespace srxr::wheel
