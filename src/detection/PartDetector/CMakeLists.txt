# srxr_partmodel: runs PartDetector's trained model with ONNX Runtime (M7b, SR-20). Windows
# only, and only for the launcher: src/frontend adds this folder. The rest of PartDetector is
# plain C++ in srxr_detection.
#
# ONNX Runtime (Microsoft, MIT licence) comes as Microsoft's own release, checked by its hash.
# Only its headers are used to build; onnxruntime.dll goes beside the launcher, which loads it
# when a model is opened. SRXR_ONNXRUNTIME_DIR tells the caller where the DLL and licences are.
include(FetchContent)
FetchContent_Declare(onnxruntime
    URL      https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-win-x64-1.32.0.zip
    URL_HASH SHA256=aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(onnxruntime)
set(SRXR_ONNXRUNTIME_DIR "${onnxruntime_SOURCE_DIR}" PARENT_SCOPE)

add_library(srxr_partmodel STATIC OnnxPartModelWin.cpp)
target_include_directories(srxr_partmodel SYSTEM PRIVATE "${onnxruntime_SOURCE_DIR}/include")
target_link_libraries(srxr_partmodel PUBLIC srxr_detection)
target_compile_definitions(srxr_partmodel PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_features(srxr_partmodel PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(srxr_partmodel PRIVATE /W4 /permissive- /utf-8 /external:W0)
endif()
