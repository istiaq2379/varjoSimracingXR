cmake_minimum_required(VERSION 3.20)

project(SimRacingXR)
set(CMAKE_CXX_STANDARD 17)

# If running on cmake > 3.19, set cmp0111 to old to avoid spamming
# warnings/error to console when generating a project.
if (POLICY CMP0111)
  cmake_policy(SET CMP0111 OLD)
endif()

if(NOT CMAKE_CL_64)
    message(FATAL_ERROR "Expecting 64bit build")
endif()

set(_target "SimRacingXR")
set(_arch "x86_64")

set(_src_dir "${CMAKE_CURRENT_SOURCE_DIR}/simracingxr")
file(
    GLOB_RECURSE _source_list
    LIST_DIRECTORIES false
    "${_src_dir}/*.[ch]*"
)

add_executable(${_target} ${_source_list})
target_precompile_headers(${_target} PRIVATE ${_src_dir}/stdafx.h)
target_include_directories(${_target} PUBLIC ${_src_dir})

# Add library: OpenXR
add_library(OpenXR INTERFACE)
target_include_directories(OpenXR INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/vendor/OpenXR/include)
add_library(OpenXR::OpenXR ALIAS OpenXR)

# Add library: OpenXRLoader
add_library(OpenXRLoader STATIC  IMPORTED GLOBAL)
set_target_properties(OpenXRLoader PROPERTIES
    IMPORTED_LOCATION_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/vendor/OpenXRLoader/lib/${_arch}/Debug/openxr_loaderd.lib"
    IMPORTED_LOCATION_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/OpenXRLoader/lib/${_arch}/Release/openxr_loader.lib"
    IMPORTED_LOCATION_RELWITHDEBINFO "${CMAKE_CURRENT_SOURCE_DIR}/vendor/OpenXRLoader/lib/${_arch}/RelWithDebInfo/openxr_loader.lib"
    INTERFACE_COMPILE_DEFINITIONS "OpenXRLoader_STATIC"
)
add_library(OpenXRLoader::OpenXRLoader ALIAS OpenXRLoader)

# Add library: GLM
add_library(GLM INTERFACE)
target_include_directories(GLM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/vendor/GLM/include)
add_library(GLM::GLM ALIAS GLM)

# The API layer's name and enable and disable variables, from the layer's own build
# (src/varjo/LayerIdentity.cmake), so the bench can report whether the layer is in
# its chain (IT-01) without repeating the names.
include("${CMAKE_CURRENT_SOURCE_DIR}/../src/varjo/LayerIdentity.cmake")
target_compile_definitions(${_target} PRIVATE
    SRXR_LAYER_NAME="${SRXR_LAYER_NAME}"
    SRXR_LAYER_ENABLE_ENV="${SRXR_LAYER_ENABLE_ENV}"
    SRXR_LAYER_DISABLE_ENV="${SRXR_LAYER_DISABLE_ENV}")

# The bench lines up rig.json's masks (MaskCalibration, M8), measures the rim (RimCapture, M6)
# and turns the wheel's masks (WheelShare, M7) with the code the launcher and the layer use.
set(SRXR_FRONTEND_BUILD_APP OFF)  # its libraries only
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../src/detection" "${CMAKE_CURRENT_BINARY_DIR}/detection" EXCLUDE_FROM_ALL)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../src/config" "${CMAKE_CURRENT_BINARY_DIR}/config" EXCLUDE_FROM_ALL)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../src/frontend" "${CMAKE_CURRENT_BINARY_DIR}/frontend" EXCLUDE_FROM_ALL)

# d3d11, dxgi and d3dcompiler are linked with #pragma comment(lib, ...) in main.cpp.
# The report of a crash (M19, SR-16), and symbols for the release build so that it can be read.
if(NOT TARGET srxr_crash)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../src/diagnostics/CrashReporter" "${CMAKE_CURRENT_BINARY_DIR}/crash" EXCLUDE_FROM_ALL)
endif()
target_compile_options(${_target} PRIVATE "$<$<CONFIG:Release>:/Zi>")
target_link_options(${_target} PRIVATE "$<$<CONFIG:Release>:/DEBUG>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>")

target_link_libraries(${_target} srxr_crash srxr_calibration_logic srxr_panelshare srxr_config srxr_detection OpenXR OpenXRLoader GLM "pathcch.lib" "shlwapi.lib" windowscodecs)
