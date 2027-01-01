// DiagnosticsConfig: diagnostics.json (SR-14, SR-15, IF-06; UT-16).
#include "DiagnosticsConfig.h"

#include "EmbeddedConfig.h"

namespace srxr::config {

namespace {

const json::Value* member(const json::Value& object, const char* name, json::Type type)
{
    const json::Value* v = object.type == json::Type::Object ? object.find(name) : nullptr;
    return v != nullptr && v->type == type ? v : nullptr;
}

bool checkDiagnosticsDocument(const json::Value& document, std::string& error)
{
    DiagnosticsConfig ignored;
    return diagnosticsFromJson(document, ignored, error);
}

}  // namespace

bool diagnosticsFromJson(const json::Value& document, DiagnosticsConfig& out, std::string& error)
{
    error.clear();
    const json::Value* mode = member(document, "mode", json::Type::String);
    const json::Value* sample = member(document, "sample_ms", json::Type::Number);
    const json::Value* keep = member(document, "keep_csv", json::Type::Number);
    const json::Value* warmup = member(document, "warmup_s", json::Type::Number);
    const json::Value* budgets = member(document, "budgets", json::Type::Object);
    const json::Value* hook = budgets != nullptr ? member(*budgets, "hook_cpu_ms", json::Type::Number) : nullptr;
    const json::Value* mask = budgets != nullptr ? member(*budgets, "mask_gpu_ms", json::Type::Number) : nullptr;
    if (mode == nullptr || warmup == nullptr || hook == nullptr || mask == nullptr || sample == nullptr || keep == nullptr ||
        !(sample->number >= 1.0 && sample->number <= 1.0e6) || !(keep->number >= 1.0 && keep->number <= 1.0e6)) {
        error = json::describeField("", document, "must have mode, sample_ms, keep_csv, warmup_s and its budgets");  // the schema names the field
        return false;
    }
    out.development = mode->text == "development";
    out.sampleMs = static_cast<int>(sample->number);
    out.keepCsv = static_cast<int>(keep->number);
    out.warmupS = warmup->number;
    const json::Value* times = member(document, "times_mb", json::Type::Number);  // files from before M20 have none
    out.timesMb = times != nullptr && times->number >= 0.0 && times->number <= 1000.0 ? static_cast<int>(times->number) : 50;
    const json::Value* tracy = member(document, "tracy", json::Type::Bool);
    out.tracy = tracy != nullptr && tracy->boolean;
    const json::Value* crash = member(document, "crash", json::Type::Object);  // files from before M19 have none
    const json::Value* keepCrashes = crash != nullptr ? member(*crash, "keep", json::Type::Number) : nullptr;
    const json::Value* dump = crash != nullptr ? member(*crash, "dump", json::Type::String) : nullptr;
    out.keepCrashes = keepCrashes != nullptr && keepCrashes->number >= 1.0 && keepCrashes->number <= 1000.0 ? static_cast<int>(keepCrashes->number) : 10;
    out.crashDumpWithData = dump != nullptr && dump->text == "with_data";
    out.hookCpuBudgetMs = hook->number;
    out.maskGpuBudgetMs = mask->number;
    return true;
}

bool registerDiagnosticsFile(ConfigLoader& loader, std::string& error)
{
    return loader.registerFile(
        kDiagnosticsFileName, embeddedSchema(kDiagnosticsFileName), embeddedDefault(kDiagnosticsFileName), checkDiagnosticsDocument, error);
}

DiagnosticsLoad loadDiagnosticsConfig(ConfigLoader& loader)
{
    DiagnosticsLoad result;
    std::string error;
    if (!loader.isRegistered(kDiagnosticsFileName) && !registerDiagnosticsFile(loader, error)) {
        result.load.error = error;
        result.load.logLines.push_back("config: can't check diagnostics.json: " + error);
        return result;
    }
    result.load = loader.load(kDiagnosticsFileName);
    result.ok = result.load.config && diagnosticsFromJson(*result.load.config, result.config, error);
    return result;
}

}  // namespace srxr::config
