#include "stdafx.h"

#include "CrashReports.hpp"

#include "ConfigStore.h"
#include "CrashReporter.h"
#include "DiagnosticsConfig.h"

#include <cstdio>
#include <ctime>
#include <string>

namespace
{
std::string now(const char* format, bool utc)
{
    const std::time_t time = std::time(nullptr);
    std::tm parts{};
    if (utc) {
        gmtime_s(&parts, &time);
    } else {
        localtime_s(&parts, &time);
    }
    char text[40] = "";
    std::strftime(text, sizeof(text), format, &parts);
    return text;
}
}  // namespace

void startCrashReports()
{
    namespace dg = srxr::diagnostics;
    namespace cfg = srxr::config;
    const cfg::ConfigFolder folder = cfg::resolveConfigFolderFromSystem();
    std::string error = folder.error;
    dg::CrashSetup setup;
    if (folder.ok) {
        setup.folder = folder.path.parent_path() / "logs";
        setup.program = "bench";
        setup.fileStamp = now("%Y%m%d-%H%M%S", false);
        setup.date = now("%Y-%m-%dT%H:%M:%SZ", true);
        setup.wholeProgram = true;
        cfg::ConfigLoader loader(folder.path);
        if (const cfg::DiagnosticsLoad load = cfg::loadDiagnosticsConfig(loader); load.ok) {
            setup.keep = load.config.keepCrashes;
            setup.withData = load.config.crashDumpWithData;
        }
    }
    if (!folder.ok || !dg::startCrashReporter(setup, error)) {
        printf("A crash would leave no report (%s)\n", error.c_str());
    }
}

void crashOnPurpose()
{
    printf("--crash-test: the bench crashes now, on purpose\n");
    volatile int* const nowhere = nullptr;
    *nowhere = 1;
}
