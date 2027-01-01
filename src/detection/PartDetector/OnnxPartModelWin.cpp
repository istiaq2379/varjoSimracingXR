#include "OnnxPartModelWin.h"

#define ORT_API_MANUAL_INIT  // the DLL is loaded below, not linked
#include <onnxruntime_cxx_api.h>

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace srxr::detection
{
namespace
{
constexpr const char* kInput = "input";
constexpr const char* kBoxes = "dets";
constexpr const char* kScores = "labels";

// Loads the DLL once; it stays for the rest of the program.
bool loadRuntime(const std::filesystem::path& dll, std::string& error)
{
    static bool loaded = false;
    if (loaded) {
        return true;
    }
    // Only this file and what Windows itself has: Windows may hold an older onnxruntime.dll.
    const HMODULE module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module == nullptr) {
        error = "onnxruntime.dll beside the launcher can't be loaded (code " + std::to_string(GetLastError()) +
                "). It may be missing, or Microsoft's Visual C++ Redistributable (x64) is missing or too old.";
        return false;
    }
    using GetBase = const OrtApiBase*(ORT_API_CALL*)();
    const auto getBase = reinterpret_cast<GetBase>(reinterpret_cast<void*>(GetProcAddress(module, "OrtGetApiBase")));
    const OrtApi* api = getBase != nullptr ? getBase()->GetApi(ORT_API_VERSION) : nullptr;
    if (api == nullptr) {
        error = "onnxruntime.dll beside the launcher is too old.";
        return false;
    }
    Ort::InitApi(api);
    loaded = true;
    return true;
}

struct Session {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "SimRacingXR"};
    Ort::Session session{nullptr};
    std::array<std::int64_t, 4> shape{};
};

bool takeFloats(const Ort::Value& value, std::size_t lastSize, std::vector<float>& out, std::size_t& last)
{
    const auto info = value.GetTensorTypeAndShapeInfo();
    const std::vector<std::int64_t> shape = info.GetShape();
    if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || shape.size() != 3 || shape[0] != 1 || shape[2] <= 0) {
        return false;
    }
    last = static_cast<std::size_t>(shape[2]);
    const float* data = value.GetTensorData<float>();
    out.assign(data, data + info.GetElementCount());
    return lastSize == 0 || last == lastSize;
}

bool run(Session& s, const std::vector<float>& input, PartModelOutput& output, std::string& error)
{
    try {
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        // ONNX Runtime takes the input as not const, but only reads it.
        const Ort::Value tensor = Ort::Value::CreateTensor<float>(memory, const_cast<float*>(input.data()), input.size(), s.shape.data(), s.shape.size());
        const std::array<const char*, 1> in = {kInput};
        const std::array<const char*, 2> out = {kBoxes, kScores};  // by name: their order isn't fixed
        const std::vector<Ort::Value> result = s.session.Run(Ort::RunOptions{nullptr}, in.data(), &tensor, 1, out.data(), out.size());
        std::size_t four = 0;
        if (!takeFloats(result.at(0), 4, output.boxes, four) || !takeFloats(result.at(1), 0, output.scores, output.classes)) {
            error = "The model's answer has an unknown form.";
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        error = std::string("The model can't be run: ") + e.what() + ".";
        return false;
    }
}
}  // namespace

std::optional<PartModel> openPartModel(const std::filesystem::path& file, const std::filesystem::path& runtimeDll, std::string& error)
{
    error.clear();
    if (!loadRuntime(runtimeDll, error)) {
        return std::nullopt;
    }
    try {
        const auto s = std::make_shared<Session>();
        Ort::SessionOptions options;
        options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        s->session = Ort::Session(s->env, file.c_str(), options);
        const std::vector<std::int64_t> shape = s->session.GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
        if (shape.size() != 4 || shape[1] != 3 || shape[2] <= 0 || shape[3] <= 0 || shape[2] > 4096 || shape[3] > 4096) {
            error = "The model in the models folder takes another kind of input than this launcher gives.";
            return std::nullopt;
        }
        s->shape = {1, 3, shape[2], shape[3]};
        PartModel model;
        model.size = {static_cast<int>(shape[3]), static_cast<int>(shape[2])};
        model.run = [s](const std::vector<float>& input, PartModelOutput& output, std::string& why) { return run(*s, input, output, why); };
        return model;
    } catch (const std::exception& e) {
        error = std::string("The model in the models folder can't be opened: ") + e.what() + ".";
        return std::nullopt;
    }
}
}  // namespace srxr::detection
