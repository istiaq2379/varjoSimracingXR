// UT-16 (settings): diagnostics.json gives its values; a bad one leaves the built-in ones.
// Written from DiagnosticsConfig.h and the schema.

#include <gtest/gtest.h>

#include "ConfigTestSupport.hpp"
#include "DiagnosticsConfig.h"

#include <string>
#include <utility>
#include <vector>

namespace cfg = srxr::config;

namespace
{
cfg::DiagnosticsLoad load(cfg::FileRead::Status status, const std::string& content = "")
{
    cfg::ConfigLoader loader(srxr_config_test::absoluteTestFolder(), [&](const std::filesystem::path&) {
        cfg::FileRead read;
        read.status = status;
        read.text = content;
        return read;
    });
    return cfg::loadDiagnosticsConfig(loader);
}

std::string text(const char* mode, const char* sampleMs)
{
    return std::string("{\"version\": 1, \"mode\": \"") + mode + "\", \"sample_ms\": " + sampleMs +
           ", \"keep_csv\": 3, \"warmup_s\": 5.5, \"budgets\": {\"hook_cpu_ms\": 0.2, \"mask_gpu_ms\": 0.4}}";
}
}  // namespace

TEST(DiagnosticsConfig, UT16_ValuesAndTheBuiltInFile)
{
    cfg::DiagnosticsLoad got = load(cfg::FileRead::Status::Ok, text("development", "500"));
    ASSERT_TRUE(got.ok && got.load.accepted) << got.load.error;
    EXPECT_TRUE(got.config.development);
    EXPECT_EQ(500, got.config.sampleMs);
    EXPECT_EQ(3, got.config.keepCsv);
    EXPECT_EQ(5.5, got.config.warmupS);
    EXPECT_EQ(0.2, got.config.hookCpuBudgetMs);
    EXPECT_EQ(0.4, got.config.maskGpuBudgetMs);
    EXPECT_EQ(10, got.config.keepCrashes) << "a file from before M19 has no crash part";
    EXPECT_FALSE(got.config.crashDumpWithData);

    std::string crash = text("production", "1000");
    crash.insert(1, "\"crash\": {\"keep\": 2, \"dump\": \"with_data\"}, ");
    got = load(cfg::FileRead::Status::Ok, crash);
    ASSERT_TRUE(got.load.accepted) << got.load.error;
    EXPECT_EQ(2, got.config.keepCrashes);
    EXPECT_TRUE(got.config.crashDumpWithData);
    crash.replace(crash.find("with_data"), 9, "everything");
    EXPECT_NE(std::string::npos, load(cfg::FileRead::Status::Ok, crash).load.error.find("/crash/dump"));

    EXPECT_EQ(50, got.config.timesMb) << "a file from before M20 has neither of these";
    EXPECT_FALSE(got.config.tracy);
    std::string more = text("development", "1000");
    more.insert(1, "\"times_mb\": 7, \"tracy\": true, ");
    got = load(cfg::FileRead::Status::Ok, more);
    ASSERT_TRUE(got.load.accepted) << got.load.error;
    EXPECT_EQ(7, got.config.timesMb);
    EXPECT_TRUE(got.config.tracy);

    got = load(cfg::FileRead::Status::Missing);
    ASSERT_TRUE(got.ok);
    EXPECT_FALSE(got.config.tracy);
    EXPECT_FALSE(got.config.development);
    EXPECT_EQ(1000, got.config.sampleMs);
    EXPECT_EQ(0.3, got.config.hookCpuBudgetMs);  // SR-07
    EXPECT_EQ(0.5, got.config.maskGpuBudgetMs);
}

TEST(DiagnosticsConfig, UT16_BadValuesAreRefusedAndNamed)
{
    const std::vector<std::pair<std::string, const char*>> cases = {{text("verbose", "1000"), "/mode"}, {text("production", "10"), "/sample_ms"},
        {text("production", "500.5"), "/sample_ms"}, {"{\"version\": 1}", "mode"}};
    for (const auto& c : cases) {
        SCOPED_TRACE(c.first);
        const cfg::DiagnosticsLoad got = load(cfg::FileRead::Status::Ok, c.first);
        EXPECT_FALSE(got.load.accepted);
        EXPECT_NE(std::string::npos, got.load.error.find(c.second)) << got.load.error;
        EXPECT_TRUE(got.ok);
        EXPECT_EQ(1000, got.config.sampleMs);
    }
}
