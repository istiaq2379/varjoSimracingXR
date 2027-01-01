#pragma once

// OnnxPartModelWin: runs PartDetector's trained model with ONNX Runtime on the processor
// (M7b; SR-20). Windows only. onnxruntime.dll is loaded from the program's own folder when a
// model is first opened, so the launcher starts and works without it. Nothing leaves the PC.

#include "PartDetector.h"

#include <filesystem>
#include <optional>
#include <string>

namespace srxr::detection
{
// The model in file, ready to run from any one thread at a time; runtimeDll is the full path of
// onnxruntime.dll. nullopt with the cause, one sentence for the person.
std::optional<PartModel> openPartModel(const std::filesystem::path& file, const std::filesystem::path& runtimeDll, std::string& error);
}  // namespace srxr::detection
