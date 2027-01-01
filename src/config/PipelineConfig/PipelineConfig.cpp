// PipelineConfig: pipeline.json (SR-14, IF-07; UT-19).
#include "PipelineConfig.h"

#include "EmbeddedConfig.h"

namespace srxr::config {

namespace {

const json::Value* member(const json::Value& object, const char* name, json::Type type)
{
    const json::Value* v = object.type == json::Type::Object ? object.find(name) : nullptr;
    return v != nullptr && v->type == type ? v : nullptr;
}

bool checkPipelineDocument(const json::Value& document, std::string& error)
{
    PipelineConfig ignored;
    return pipelineFromJson(document, ignored, error);
}

}  // namespace

bool operator==(const PipelineConfig& a, const PipelineConfig& b)
{
    return a.angleSource == b.angleSource && a.cabin == b.cabin && a.wheel == b.wheel && a.buttonBox == b.buttonBox && a.hands == b.hands &&
           a.handFilter == b.handFilter;
}

bool pipelineFromJson(const json::Value& document, PipelineConfig& out, std::string& error)
{
    error.clear();
    PipelineConfig config;
    const json::Value* angle = member(document, "angle_source", json::Type::String);
    if (angle != nullptr && angle->text == "directinput") {
        config.angleSource = AngleSource::DirectInput;
    } else if (angle != nullptr && angle->text == "iracing") {
        config.angleSource = AngleSource::IRacing;
    } else if (angle != nullptr && angle->text == "none") {
        config.angleSource = AngleSource::None;
    } else {
        error = json::describeField("/angle_source", angle != nullptr ? *angle : document, "is not a known angle source");
        return false;
    }

    const json::Value* masks = member(document, "mask_sources", json::Type::Array);
    if (masks == nullptr) {
        error = json::describeField("/mask_sources", document, "is missing");
        return false;
    }
    config.cabin = config.wheel = config.buttonBox = config.hands = false;
    for (std::size_t i = 0; i < masks->items.size(); ++i) {
        const std::string& name = masks->items[i].text;
        bool* source = name == "cabin"        ? &config.cabin
                       : name == "wheel"      ? &config.wheel
                       : name == "button_box" ? &config.buttonBox
                       : name == "hands"      ? &config.hands
                                              : nullptr;
        if (source == nullptr) {
            error = json::describeField("/mask_sources/" + std::to_string(i), masks->items[i], "is not a known mask source");
            return false;
        }
        if (*source) {
            error = json::describeField("/mask_sources/" + std::to_string(i), masks->items[i], "is there twice");
            return false;
        }
        *source = true;
    }

    const json::Value* filters = member(document, "filters", json::Type::Object);
    const json::Value* hands = filters != nullptr ? member(*filters, "hands", json::Type::String) : nullptr;
    if (hands == nullptr || (hands->text != "one_euro" && hands->text != "none")) {
        error = json::describeField("/filters/hands", hands != nullptr ? *hands : document, "is not a known filter");
        return false;
    }
    config.handFilter = hands->text == "none" ? HandFilter::None : HandFilter::OneEuro;
    out = config;
    return true;
}

bool registerPipelineFile(ConfigLoader& loader, std::string& error)
{
    return loader.registerFile(kPipelineFileName, embeddedSchema(kPipelineFileName), embeddedDefault(kPipelineFileName), checkPipelineDocument, error);
}

PipelineLoad loadPipeline(const std::filesystem::path& folder, const FileReader& reader)
{
    PipelineLoad result;
    bool missing = false;
    ConfigLoader loader(folder, [&](const std::filesystem::path& file) {
        FileRead read = reader(file);
        missing = read.status == FileRead::Status::Missing;
        return read;
    });
    if (!registerPipelineFile(loader, result.error)) {
        return result;
    }
    result.load = loader.load(kPipelineFileName);
    std::string error;
    if (result.load.config) {
        pipelineFromJson(*result.load.config, result.config, error);
    }
    result.error = result.load.accepted || missing ? error : result.load.error;
    return result;
}

}  // namespace srxr::config
