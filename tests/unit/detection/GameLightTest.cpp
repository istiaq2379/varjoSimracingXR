// UT-49 GameLight: the game picture's brightness and colour -> the shade over the masks.
// A bright picture gives none, a dark one the darkest allowed, a coloured one a tint; changes
// take the time set; nothing measured or nonsense gives no shade. Written from GameLight.h.

#include <gtest/gtest.h>

#include "GameLight.h"

#include <limits>

namespace
{
using namespace srxr::detection;
using Rgb = std::array<float, 3>;

GameLightSettings on()
{
    GameLightSettings s;
    s.enabled = true;
    return s;
}

// What a surface of this brightness in the camera picture looks like under the veil.
float seen(const LightVeil& veil, std::size_t c, float camera) { return camera * (1.0f - veil.alpha) + veil.color[c]; }
}  // namespace

TEST(GameLight, UT49_BrightGivesNoShadeAndDarkTheDarkest)
{
    const GameLightSettings s = on();
    for (const float g : lightGains(s, {0.5f, 0.5f, 0.5f})) EXPECT_FLOAT_EQ(1.0f, g);
    for (const Rgb& dark : {Rgb{0.0f, 0.0f, 0.0f}, Rgb{0.001f, 0.001f, 0.001f}}) {
        for (const float g : lightGains(s, dark)) EXPECT_FLOAT_EQ(s.darkest, g);
    }
    float last = 0.0f;
    for (float v = 0.004f; v < 0.3f; v *= 1.3f) {  // never a step back on the way up
        const float g = lightGains(s, {v, v, v})[0];
        EXPECT_GE(g, last - 1e-6f);
        last = g;
    }
    EXPECT_FLOAT_EQ(1.0f, last);
}

TEST(GameLight, UT49_AColourTintsAndNeverHidesTheWheel)
{
    GameLightSettings s = on();
    const Rgb dusk = lightGains(s, {0.4f, 0.2f, 0.1f});
    EXPECT_FLOAT_EQ(1.0f, dusk[0]);
    EXPECT_NEAR(0.75f, dusk[1], 1e-5f);
    EXPECT_NEAR(0.625f, dusk[2], 1e-5f);
    s.tint = 1.0f;
    for (const Rgb& pure : {Rgb{1.0f, 0.0f, 0.0f}, Rgb{0.01f, 0.0f, 0.0f}, Rgb{0.0f, 0.0f, 0.0001f}}) {
        for (const float g : lightGains(s, pure)) EXPECT_GE(g, s.darkest - 1e-6f);
    }
    s.tint = 0.0f;
    const Rgb plain = lightGains(s, {0.4f, 0.2f, 0.1f});
    EXPECT_FLOAT_EQ(plain[0], plain[2]);
    s.tint = 1.0f;
    s.strength = 0.0f;
    for (const float g : lightGains(s, {0.01f, 0.0f, 0.0f})) EXPECT_FLOAT_EQ(1.0f, g);
}

TEST(GameLight, UT49_TheVeilIsExactForGreyAndNeverBrightens)
{
    const Rgb gains{{0.8f, 0.6f, 0.4f}};
    const LightVeil veil = veilFor(gains, 0.18f);
    for (std::size_t c = 0; c < 3; ++c) {
        EXPECT_NEAR(0.18f * gains[c], seen(veil, c, 0.18f), 1e-6f);
        EXPECT_LE(veil.color[c], veil.alpha + 1e-6f) << "a colour multiplied by alpha is at most alpha";
        EXPECT_LE(seen(veil, c, 1.0f), 1.0f);
    }
    const LightVeil even = veilFor({{0.25f, 0.25f, 0.25f}}, 0.18f);
    EXPECT_FLOAT_EQ(0.75f, even.alpha);
    for (const float part : even.color) EXPECT_FLOAT_EQ(0.0f, part);
    EXPECT_FLOAT_EQ(0.0f, veilFor({{1.0f, 1.0f, 1.0f}}, 0.18f).alpha);
}

TEST(GameLight, UT49_ChangesTakeTheirTime)
{
    const GameLightSettings s = on();
    GameLight light;
    EXPECT_FLOAT_EQ(0.0f, light.update(s, 0.011f).alpha) << "nothing measured yet";
    light.measured({0.0f, 0.0f, 0.0f});
    float last = 0.0f, t = 0.0f;
    for (; t < s.adaptS; t += 0.01f) {
        const float alpha = light.update(s, 0.01f).alpha;
        EXPECT_GT(alpha, last);
        last = alpha;
    }
    EXPECT_NEAR((1.0f - s.darkest) * 0.632f, last, 0.02f) << "about two thirds after the time set";
    for (int i = 0; i < 400; ++i) last = light.update(s, 0.01f).alpha;
    EXPECT_NEAR(1.0f - s.darkest, last, 1e-3f);

    const float before = light.update(s, 0.0f).alpha;
    EXPECT_NEAR(before, light.update(s, -1.0f).alpha, 1e-6f) << "time never runs back";
    light.measured({1.0f, 1.0f, 1.0f});
    EXPECT_GT(light.update(s, 60.0f).alpha, 0.2f) << "a long gap isn't one big step";
    light.reset();
    EXPECT_FLOAT_EQ(0.0f, light.update(s, 1.0f).alpha);

    GameLightSettings atOnce = s;
    atOnce.adaptS = 0.0f;
    light.measured({0.0f, 0.0f, 0.0f});
    EXPECT_FLOAT_EQ(1.0f - s.darkest, light.update(atOnce, 0.01f).alpha);
}

TEST(GameLight, UT49_NonsenseGivesNoShade)
{
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (const Rgb& bad : {Rgb{nan, 0.1f, 0.1f}, Rgb{0.1f, inf, 0.1f}, Rgb{0.1f, 0.1f, -1.0f}}) {
        for (const float g : lightGains(on(), bad)) EXPECT_FLOAT_EQ(1.0f, g);
    }
}
