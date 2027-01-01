// UT-01 and UT-18: the button that lights a mask (M17; UR-08, SR-14, IF-05, IF-06), written from
// rig.schema.json and RigConfig.h.

#include <gtest/gtest.h>

#include <string>

#include "ConfigLoader.h"
#include "ConfigTestSupport.hpp"
#include "JsonValue.h"
#include "RigConfig.h"

namespace cfg = srxr::config;
using srxr_config_test::replaceOnce;

namespace
{
cfg::LoadResult check(const std::string& text)
{
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder());
    std::string error;
    EXPECT_TRUE(cfg::registerRigFile(loader, error)) << error;
    return loader.check(cfg::kRigFileName, text);
}

std::string withButton(const std::string& button)
{
    return replaceOnce(srxr_config_test::shippedRigJson(), "\"id\": \"test_box\",", "\"id\": \"test_box\", \"button\": " + button + ",");
}
}  // namespace

TEST(MaskButton, UT01_SurvivesSavingAndReachesTheActiveMasks)
{
    EXPECT_EQ(std::string::npos, srxr_config_test::shippedRigJson().find("\"button\"")) << "none is built in";
    const cfg::LoadResult loaded = check(withButton("{ \"device\": \"Box #2\", \"button\": 128 }"));
    ASSERT_TRUE(loaded.accepted) << loaded.error;
    cfg::RigConfig rig, again;
    std::string error;
    ASSERT_TRUE(cfg::rigFromJson(*loaded.config, rig, error)) << error;
    const cfg::ActiveMasks active = cfg::activeMasks(rig);
    ASSERT_FALSE(active.masks.empty());
    ASSERT_TRUE(active.masks[0].button.has_value());
    EXPECT_EQ("Box #2", active.masks[0].button->device);
    EXPECT_EQ(128, active.masks[0].button->button);

    const cfg::LoadResult saved = check(cfg::rigToJson(rig));
    ASSERT_TRUE(saved.accepted) << saved.error;
    ASSERT_TRUE(cfg::rigFromJson(*saved.config, again, error)) << error;
    EXPECT_TRUE(again == rig);
    again.rigs[0].masks[0].button->button = 1;
    EXPECT_TRUE(again != rig);
    again.rigs[0].masks[0].button.reset();
    EXPECT_TRUE(again != rig);
}

TEST(MaskButton, UT18_HalfAButtonIsRefusedByName)
{
    for (const char* bad : {"{ \"device\": \"Box\" }", "{ \"button\": 1 }", "{ \"device\": \"\", \"button\": 1 }",
             "{ \"device\": \"Box\", \"button\": 0 }", "{ \"device\": \"Box\", \"button\": 129 }",
             "{ \"device\": \"Box\", \"button\": 1.5 }", "3", "{ \"device\": \"Box\", \"button\": 1, \"x\": 1 }"}) {
        const cfg::LoadResult result = check(withButton(bad));
        EXPECT_FALSE(result.accepted) << bad;
        EXPECT_NE(std::string::npos, result.error.find("/rigs/0/masks/0/button")) << result.error;
    }
}
