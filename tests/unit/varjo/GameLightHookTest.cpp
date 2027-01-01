// UT-49 in the layer (M21, SR-23): with the light on, the renderer gets one shade a frame for
// both eyes and the frame goes down as premultiplied; off, or with a renderer that can't,
// everything is as before; rig.json switches it while the game runs; no allocation per frame.

#include "FrameHookTestGame.hpp"

namespace
{
std::string litRig(bool on, const char* adapt = "0")
{
    std::string text = rigJson(0.5, true, false);
    const std::string light = std::string("\"light\": { \"enabled\": ") + (on ? "true" : "false") +
        ", \"strength\": 1, \"darkest\": 0.25, \"tint\": 0.5, \"dark_level\": 0.005, \"bright_level\": 0.2, \"grey\": 0.18, \"adapt_s\": " + adapt +
        ", \"area\": [0.1, 0.2, 0.9, 0.7] },\n      ";
    text.insert(text.find("\"masks\""), light);
    return text;
}
constexpr XrCompositionLayerFlags kAlphaOnly = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
}  // namespace

class FrameHookLight : public FrameHookMaskRigSwitches
{
protected:
    static srxr_test::FakeRenderer& renderer() { return srxr_test::fakeRenderer(); }
    static XrCompositionLayerFlags sentFlags() { return fakeNext().endProjectionCopy.layerFlags & kMaskFlags; }
};

TEST_F(FrameHookLight, UT49_TheShadeIsOneForBothEyesAndGoesDownPremultiplied)
{
    m_rig->write(litRig(false), ++m_stamp);
    MaskGame g;
    auto layer = rigGame(g, switchSettings());  // off: the frame as ever
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(0, renderer().setLightCalls);

    change(*layer, litRig(true));
    ASSERT_EQ(0, g.frames(2));
    EXPECT_TRUE(renderer().light.on);
    EXPECT_FLOAT_EQ(0.0f, renderer().light.veil[3]) << "nothing measured yet";
    EXPECT_FLOAT_EQ(0.9f, renderer().light.area[2]);
    EXPECT_EQ(kAlphaOnly, sentFlags());

    renderer().lightMeasured = true;  // a black picture
    const int calls = renderer().setLightCalls, draws = renderer().drawCalls;
    ASSERT_EQ(0, g.frames(4));
    EXPECT_EQ(calls + 4, renderer().setLightCalls);
    EXPECT_EQ(draws + 8, renderer().drawCalls);
    EXPECT_NEAR(0.75f, renderer().light.veil[3], 1e-5f);
    EXPECT_TRUE(g.gameStructsUnchanged());

    g.gameFlags |= XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;  // a game's own flag doesn't survive either
    ASSERT_EQ(0, g.frames(1));
    EXPECT_EQ(kAlphaOnly, sentFlags());
    g.gameFlags &= ~static_cast<XrCompositionLayerFlags>(XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT);

    change(*layer, litRig(false));
    ASSERT_EQ(0, g.frames(2));
    EXPECT_FALSE(renderer().light.on);
    expectMaskedFrameWentDown(g);
    const int off = renderer().setLightCalls;
    ASSERT_EQ(0, g.frames(3));
    EXPECT_EQ(off, renderer().setLightCalls) << "off costs nothing";

    change(*layer, litRig(true));
    ASSERT_EQ(0, g.frames(2));
    EXPECT_FLOAT_EQ(0.0f, renderer().light.veil[3]) << "the old measurement is forgotten";
}

TEST_F(FrameHookLight, UT49_ARendererThatCantLeavesTheMasksAsTheyWere)
{
    m_rig->write(litRig(true), ++m_stamp);
    renderer().canLight = false;
    MaskGame g;
    auto layer = rigGame(g, switchSettings());  // expects the unshaded masked frame
    ASSERT_FALSE(HasFatalFailure());
    EXPECT_EQ(0, renderer().setLightCalls);
}

TEST_F(FrameHookLight, UT49_NothingIsAllocatedPerFrame)
{
    m_rig->write(litRig(false), ++m_stamp);
    MaskGame g;
    srxr::FrameHookSettings settings = switchSettings();
    settings.timingWindowNs = 100'000 * kMs;
    auto layer = rigGame(g, settings);
    ASSERT_FALSE(HasFatalFailure());
    change(*layer, litRig(true, "0.4"));
    ASSERT_EQ(0, g.frames(3));
    renderer().lightMeasured = true;
    srxr_test::startCountingAllocations();
    const int failures = g.frames(30);
    const uint64_t allocations = srxr_test::stopCountingAllocations();
    EXPECT_EQ(0, failures);
    EXPECT_EQ(0u, allocations);
    EXPECT_GT(renderer().light.veil[3], 0.0f);
}
