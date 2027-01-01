#pragma once

// MaskSwitches: the person's on/off switch for each mask, as the launcher writes them to
// %LOCALAPPDATA%\SimRacingXR\config\mask-switches.cfg (SR-01, SR-11), and whether a line is
// drawn around each mask, to check its fit (M6, SR-02).
//
// The file is UTF-8 text with one "key = value" per line:
//   # comment
//   cabin = on
//   wheel = off
//   button_box = on
//   outline = off
//   hands = on
// "#" starts a comment anywhere on a line. Blank lines, CRLF, a byte order mark and spaces
// around the key and value are fine. Keys and values are lower case. A missing key means
// on (for outline: off), and so does a missing file (the caller's case: parse an empty text). An unknown key,
// a bad value or a repeated key loses only its own line, with a warning: a newer launcher
// may write keys this layer doesn't know. The first good line for a key counts.
//
// Plain C++ with no OpenXR, file or platform dependency, so it is unit-tested on its own.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace srxr
{
struct MaskSwitches {
    bool cabin = true;
    bool wheel = true;
    bool buttonBox = true;
    bool outline = false;  // a coloured line around every mask drawn; the masks are hard-edged and fully cut then
    bool hands = true;     // the person's own hands (M9)
};

constexpr bool operator==(const MaskSwitches& a, const MaskSwitches& b) noexcept
{
    return a.cabin == b.cabin && a.wheel == b.wheel && a.buttonBox == b.buttonBox && a.outline == b.outline && a.hands == b.hands;
}
constexpr bool operator!=(const MaskSwitches& a, const MaskSwitches& b) noexcept { return !(a == b); }

// The largest file accepted. A reader needs at most one byte more to know a file is too large.
inline constexpr std::size_t kMaskSwitchesMaxBytes = 4096;
// Warnings kept from one file; when there are more, one last line says how many.
inline constexpr std::size_t kMaskSwitchesMaxWarnings = 8;

struct MaskSwitchesParse {
    std::optional<MaskSwitches> switches;  // nullopt: refused (too large), keep the last state
    std::vector<std::string> warnings;     // printable ASCII, one log line each; one per ignored line
};

MaskSwitchesParse parseMaskSwitches(std::string_view text);

// For the log: "cabin off, wheel on, button box on", with ", outlines on" and ", hands off" when they are.
std::string describeMaskSwitches(const MaskSwitches& switches);

// The switches in one word, so the frame path reads them all from one lock-free
// std::atomic<uint32_t>. 0 is the default: every mask on, no outlines.
inline constexpr uint32_t kMaskSwitchCabinOff = 1u << 0;
inline constexpr uint32_t kMaskSwitchWheelOff = 1u << 1;
inline constexpr uint32_t kMaskSwitchButtonBoxOff = 1u << 2;
inline constexpr uint32_t kMaskOutlineOn = 1u << 3;
inline constexpr uint32_t kMaskSwitchHandsOff = 1u << 4;

constexpr uint32_t packMaskSwitches(const MaskSwitches& switches) noexcept
{
    return (switches.cabin ? 0u : kMaskSwitchCabinOff) | (switches.wheel ? 0u : kMaskSwitchWheelOff) |
           (switches.buttonBox ? 0u : kMaskSwitchButtonBoxOff) | (switches.outline ? kMaskOutlineOn : 0u) |
           (switches.hands ? 0u : kMaskSwitchHandsOff);
}

// Ignores bits it doesn't know.
constexpr MaskSwitches unpackMaskSwitches(uint32_t bits) noexcept
{
    return MaskSwitches{(bits & kMaskSwitchCabinOff) == 0, (bits & kMaskSwitchWheelOff) == 0,
                        (bits & kMaskSwitchButtonBoxOff) == 0, (bits & kMaskOutlineOn) != 0,
                        (bits & kMaskSwitchHandsOff) == 0};
}
}  // namespace srxr
