// UT-19: pipeline.json with known and unknown names -> the known ones give their parts, an
// unknown one fails at load and is named. Written from PipelineConfig.h and the schema.

#include <gtest/gtest.h>

#include "ConfigTestSupport.hpp"
#include "PipelineConfig.h"

#include <string>

namespace cfg = srxr::config;

namespace
{
std::string text(const char* angle, const char* masks, const char* filter = "one_euro", const char* route = "alpha_in_game_frame")
{
    return std::string("{\"version\": 1, \"angle_source\": \"") + angle + "\", \"anchor_source\": \"stage_space\", \"mask_sources\": [" + masks +
           "], \"filters\": {\"hands\": \"" + filter + "\"}, \"render_route\": \"" + route + "\"}";
}

cfg::PipelineLoad load(cfg::FileRead::Status status, const std::string& content = "")
{
    return cfg::loadPipeline(srxr_config_test::absoluteTestFolder(), [&](const std::filesystem::path& file) {
        EXPECT_EQ("pipeline.json", file.filename().string());
        cfg::FileRead read;
        read.status = status;
        read.text = content;
        read.error = "locked";
        return read;
    });
}
}  // namespace

TEST(Pipeline, UT19_KnownNamesGiveTheirParts)
{
    cfg::PipelineLoad got = load(cfg::FileRead::Status::Ok, text("iracing", "\"wheel\", \"cabin\"", "none"));
    EXPECT_TRUE(got.error.empty()) << got.error;
    EXPECT_EQ(cfg::AngleSource::IRacing, got.config.angleSource);
    EXPECT_TRUE(got.config.cabin && got.config.wheel);
    EXPECT_FALSE(got.config.buttonBox || got.config.hands);
    EXPECT_EQ(cfg::HandFilter::None, got.config.handFilter);
    got = load(cfg::FileRead::Status::Ok, text("none", ""));
    EXPECT_TRUE(got.error.empty()) << got.error;
    EXPECT_EQ(cfg::AngleSource::None, got.config.angleSource);
    EXPECT_FALSE(got.config.cabin || got.config.wheel || got.config.buttonBox || got.config.hands);
}

TEST(Pipeline, UT19_AnUnknownNameFailsTheLoadAndIsNamed)
{
    const struct {
        std::string content;
        const char* names;
    } cases[] = {
        {text("simhub", "\"wheel\""), "/angle_source"},
        {text("directinput", "\"wheel\", \"feet\""), "/mask_sources/1"},
        {text("directinput", "\"wheel\", \"wheel\""), "/mask_sources"},
        {text("directinput", "\"wheel\"", "kalman"), "/filters/hands"},
        {text("directinput", "\"wheel\"", "one_euro", "passthrough_mesh"), "/render_route"},
        {"{\"version\": 1}", "angle_source"},
        {"{ broken", "pipeline.json"},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.content);
        const cfg::PipelineLoad got = load(cfg::FileRead::Status::Ok, c.content);
        EXPECT_NE(std::string::npos, got.error.find(c.names)) << got.error;
        EXPECT_TRUE(got.config == cfg::PipelineConfig{}) << "the built-in pipeline runs";
    }
    EXPECT_NE(std::string::npos, load(cfg::FileRead::Status::Failed).error.find("locked"));
}

TEST(Pipeline, UT19_NoFileIsTheBuiltInPipelineWithoutAnError)
{
    const cfg::PipelineLoad got = load(cfg::FileRead::Status::Missing);
    EXPECT_TRUE(got.error.empty()) << got.error;
    EXPECT_EQ(cfg::Source::BuiltInDefault, got.load.source);
    EXPECT_TRUE(got.config == cfg::PipelineConfig{}) << "config/pipeline.json and the struct's own defaults agree";
}
