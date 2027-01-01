#pragma once

// GameLight: from the brightness and colour of the game's picture to the shade that is laid
// over what shows through the masks (M21; SR-23, UT-49). Plain C++17, no allocation.
//
// The camera picture is the runtime's: the layer can't read or multiply it, only blend over
// it. Through a mask you see camera x (1 - alpha) + veil. To look lit by gains g (one per
// colour, 0 to 1), alpha is 1 - the smallest gain, and the veil adds back what the other
// colours lost, for a surface of middle grey. So darkening is exact, a tint is right for grey
// and weaker or stronger on other surfaces, and nothing can get brighter than the camera shows it.

#include <algorithm>
#include <array>
#include <cmath>

namespace srxr::detection
{
struct GameLightSettings {
    bool enabled = false;
    float strength = 1.0f;      // 0: no shade, 1: all of it
    float darkest = 0.25f;      // the least light left, as a share of the camera picture
    float tint = 0.5f;          // how much of the game light's colour is taken over
    float darkLevel = 0.005f;   // the game picture's linear brightness that gives darkest,
    float brightLevel = 0.2f;   // and the one from which on there is no shade
    float grey = 0.18f;         // linear brightness of a middle grey surface in the camera picture
    float adaptS = 0.4f;        // time constant of a change
    std::array<float, 4> area{{0.2f, 0.2f, 0.8f, 0.6f}};  // where the game's picture is measured: left, top, right, bottom
};

// Blended over the camera picture: colour already multiplied by alpha, linear.
struct LightVeil {
    std::array<float, 3> color{};
    float alpha = 0.0f;
};

// The gains for a picture of this mean linear colour. Nothing usable: no shade.
inline std::array<float, 3> lightGains(const GameLightSettings& s, const std::array<float, 3>& rgb)
{
    const std::array<float, 3> none{{1.0f, 1.0f, 1.0f}};
    for (const float part : rgb) {
        if (!std::isfinite(part) || part < 0.0f) {
            return none;
        }
    }
    const float brightness = 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
    // Even steps in stops, as an eye sees them.
    const float from = std::log2(s.darkLevel), to = std::log2(s.brightLevel);
    const float level = brightness <= s.darkLevel ? 0.0f : std::clamp((std::log2(brightness) - from) / (to - from), 0.0f, 1.0f);
    const float gain = 1.0f - s.strength * (1.0f - (s.darkest + (1.0f - s.darkest) * level));
    const float strongest = (std::max)({rgb[0], rgb[1], rgb[2]});
    std::array<float, 3> gains{{gain, gain, gain}};
    if (strongest > 0.0f) {
        for (std::size_t c = 0; c < 3; ++c) {
            // Never below darkest: a pure colour must not hide the wheel.
            gains[c] = (std::max)(gain * (1.0f - s.strength * s.tint * (1.0f - rgb[c] / strongest)), (std::min)(gain, s.darkest));
        }
    }
    return gains;
}

inline LightVeil veilFor(const std::array<float, 3>& gains, float grey)
{
    const float least = (std::min)({gains[0], gains[1], gains[2]});
    LightVeil veil;
    veil.alpha = 1.0f - least;
    for (std::size_t c = 0; c < 3; ++c) {
        veil.color[c] = grey * (gains[c] - least);
    }
    return veil;
}

// The shade over time. One sample of the game's picture every few frames, one update a frame.
class GameLight
{
public:
    void reset() { *this = GameLight{}; }

    void measured(const std::array<float, 3>& rgb)
    {
        m_rgb = rgb;
        m_has = true;
    }

    // dtS: since the last update. No shade before the first sample; the first one fades in too.
    LightVeil update(const GameLightSettings& s, float dtS)
    {
        if (m_has) {
            const std::array<float, 3> wanted = lightGains(s, m_rgb);
            const float dt = std::isfinite(dtS) ? std::clamp(dtS, 0.0f, 0.25f) : 0.0f;
            const float share = s.adaptS > 0.0f ? 1.0f - std::exp(-dt / s.adaptS) : 1.0f;
            for (std::size_t c = 0; c < 3; ++c) {
                m_gains[c] += (wanted[c] - m_gains[c]) * share;
            }
        }
        return veilFor(m_gains, s.grey);
    }

    const std::array<float, 3>& gains() const { return m_gains; }

private:
    std::array<float, 3> m_rgb{};
    std::array<float, 3> m_gains{{1.0f, 1.0f, 1.0f}};
    bool m_has = false;
};
}  // namespace srxr::detection
