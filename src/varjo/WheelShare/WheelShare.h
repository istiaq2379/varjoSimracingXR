#pragma once

// WheelShare: the steering angle on its way from the launcher, which reads the wheel, to the
// layer inside the game, which turns the wheel's masks with it (M7; SR-03, IF-14 in
// docs/v-model/architecture.md, UT-15). No input code runs in the game's process.
//
// Plain C++17 with no Windows headers. Windows is behind WheelShareOs (WheelShareWin.h), so
// a test runs both sides on a block in its own memory.
//
// The angle and its time are one 64-bit number, written and read in one go. So there is
// nothing to lock, neither side ever waits, and a reader never sees half a change. The layer
// maps the block read-only and treats it as untrusted: it takes an angle only when the magic,
// the version and the angle itself are right, and keeps the last one otherwise. A launcher that
// stops, or a wheel that is unplugged, leaves the masks where they were.

#include "PanelError.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace srxr::wheel
{
using panel::PanelError;

inline constexpr uint32_t kWheelMagic = 0x57585253u;  // "SRXW" in memory
inline constexpr uint32_t kWheelVersion = 1;
inline constexpr size_t kWheelMappingBytes = 4096;  // in every version
// More than three turns to a side: no wheel does that.
inline constexpr float kMaxWheelAngleRad = 20.0f;

// The buttons that light a mask and are held now (M17, IF-05), each as one number made from the
// controller's name and the button's, so that neither side needs the other's list. 0: none.
inline constexpr size_t kMaxPressedButtons = 8;
using PressedButtons = std::array<uint64_t, kMaxPressedButtons>;

constexpr uint64_t buttonKey(std::string_view device, int button) noexcept  // FNV-1a, never 0
{
    uint64_t hash = 0xcbf29ce484222325u;
    for (const char c : device) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3u;
    }
    hash = (hash ^ static_cast<uint64_t>(button + 256)) * 0x100000001b3u;
    return hash == 0 ? 1 : hash;
}

// New sections are all zeros.
struct WheelShareBlock {
    std::atomic<uint32_t> magic;
    std::atomic<uint32_t> version;
    // Low half: the angle's float bits. High half: when it was read, in kWheelTickNs of the
    // steady clock (the same clock for every process), wrapping after 11.9 hours. 0: none yet.
    std::atomic<uint64_t> sample;
    // The car, since M12: low half the speed in cm/s with kCarInPits on top, high half the time as
    // above. 0: nothing known (also an older launcher).
    std::atomic<uint64_t> car;
    // Since M17: when the buttons were looked at last (ticks as above, never 0), and which are held.
    std::atomic<uint64_t> buttonsAt;
    std::atomic<uint64_t> buttons[kMaxPressedButtons];
};
static_assert(std::atomic<uint64_t>::is_always_lock_free && sizeof(std::atomic<uint64_t>) == 8, "the block is shared between processes");
static_assert(sizeof(WheelShareBlock) == 96 && offsetof(WheelShareBlock, car) == 16 && offsetof(WheelShareBlock, buttonsAt) == 24, "a changed layout needs a new kWheelVersion");

inline constexpr int64_t kWheelTickNs = 10000;

inline constexpr uint32_t kCarInPits = 0x80000000u;
inline constexpr int64_t kCarMaxAgeNs = 2000000000;  // older: the launcher or the game stopped telling

struct CarState {
    float speedMps = 0.0f;  // never negative
    bool inPits = false;
};

struct WheelAngle {
    float angleRad = 0.0f;  // positive: to the right
    int64_t ageNs = 0;      // since the wheel was read
};

// Windows, or a test's stand-in. One object serves one writer or one reader.
class WheelShareOs
{
public:
    virtual ~WheelShareOs() = default;
    // Writer: creates the block, or opens the one that is there. nullptr with the cause.
    virtual WheelShareBlock* createBlock(PanelError& error) noexcept = 0;
    // Reader: read-only; nullptr when there is none or it can't be opened. Must not wait or
    // allocate on the heap.
    virtual const WheelShareBlock* openBlock() noexcept = 0;
    virtual void closeBlock() noexcept = 0;  // safe without one
};

// The launcher's side. One thread at a time; no member throws.
class WheelShareWriter
{
public:
    explicit WheelShareWriter(WheelShareOs& os) noexcept : m_os(os) {}
    ~WheelShareWriter() { stop(); }
    WheelShareWriter(const WheelShareWriter&) = delete;
    WheelShareWriter& operator=(const WheelShareWriter&) = delete;

    bool start(PanelError& error) noexcept;
    bool started() const noexcept { return m_block != nullptr; }
    // False, and nothing written, when not started or the angle is out of range or not finite.
    bool publish(float angleRad, int64_t steadyNs) noexcept;
    // The same for a speed that is negative, not finite or above 1000 m/s.
    bool publishCar(const CarState& car, int64_t steadyNs) noexcept;
    // At every look, also when nothing is held: the layer forgets buttons older than kCarMaxAgeNs.
    // Another writer on the same block may publish the angle and the car meanwhile.
    bool publishButtons(const PressedButtons& pressed, int64_t steadyNs) noexcept;
    void stop() noexcept;

private:
    WheelShareOs& m_os;
    WheelShareBlock* m_block = nullptr;
};

// The layer's side. One thread at a time; no member throws, waits or allocates.
class WheelShareReader
{
public:
    // lookupIntervalNs: the least time between two looks for a block while there is none.
    WheelShareReader(WheelShareOs& os, int64_t lookupIntervalNs) noexcept : m_os(os), m_lookupIntervalNs(lookupIntervalNs) {}
    ~WheelShareReader() { m_os.closeBlock(); }
    WheelShareReader(const WheelShareReader&) = delete;
    WheelShareReader& operator=(const WheelShareReader&) = delete;

    // The latest good angle, its age as of steadyNs; nullopt while there never was one.
    std::optional<WheelAngle> read(int64_t steadyNs) noexcept;
    // What the game said about the car; nullopt when that is older than kCarMaxAgeNs, or never came.
    std::optional<CarState> car(int64_t steadyNs) noexcept;
    // The buttons held; none when that is older than kCarMaxAgeNs, or never came.
    PressedButtons buttons(int64_t steadyNs) noexcept;

private:
    bool attached(int64_t steadyNs) noexcept;  // a good block is there

    WheelShareOs& m_os;
    const int64_t m_lookupIntervalNs;
    const WheelShareBlock* m_block = nullptr;
    std::optional<int64_t> m_lastLookupNs;
    std::optional<uint64_t> m_sample;  // the latest good one
};
}  // namespace srxr::wheel
