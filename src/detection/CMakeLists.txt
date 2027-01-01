# Detection subsystem (model-algorithm-dev), IF-02 to IF-05.
# Today: MaskGeometry (meshes for the mask volumes, UT-08), Anchoring (the rig's place in
# the room, UT-11, UT-12), WheelCalibration (the wheel rim from points on it, UT-20),
# RigKinematics (the hub and how the wheel turns, UT-04 to UT-06), WheelInput (the steering
# axis as -1 to 1, UT-07), OutlineFinder (a part's outline from a picture, and where the part
# is in the camera pictures, UT-40), PartDetector (the wheel and the button boxes in a loaded
# picture, UT-48; its model runner is a library of its own, for the launcher only), HandMask
# (the hands, UT-13), PoseFilter (UT-21), GameLight (the shade of the masks, UT-49),
# BodyOutline (your outline from the camera pictures, UT-50; not used yet) and the shared math types in Math/RigMath.h.
#
# Plain C++17 with no OpenXR, Varjo, D3D or third-party headers, so CI unit-tests it
# without a headset. Builds on its own (cmake -S src/detection -B build/detection) or
# through add_subdirectory from another project such as tests/unit.
cmake_minimum_required(VERSION 3.20)
project(SimRacingXRDetection VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

add_library(srxr_detection STATIC
    Anchoring/RigAnchor.cpp
    BodyOutline/BodyOutline.cpp
    HandMask/HandMask.cpp
    MaskGeometry/MaskGeometry.cpp
    OutlineFinder/OutlineFinder.cpp
    PartDetector/PartDetector.cpp
    WheelCalibration/WheelCalibration.cpp)
target_include_directories(srxr_detection PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Anchoring"
    "${CMAKE_CURRENT_SOURCE_DIR}/BodyOutline"
    "${CMAKE_CURRENT_SOURCE_DIR}/GameLight"
    "${CMAKE_CURRENT_SOURCE_DIR}/HandMask"
    "${CMAKE_CURRENT_SOURCE_DIR}/Math"
    "${CMAKE_CURRENT_SOURCE_DIR}/MaskGeometry"
    "${CMAKE_CURRENT_SOURCE_DIR}/OutlineFinder"
    "${CMAKE_CURRENT_SOURCE_DIR}/PoseFilter"
    "${CMAKE_CURRENT_SOURCE_DIR}/PartDetector"
    "${CMAKE_CURRENT_SOURCE_DIR}/RigKinematics"
    "${CMAKE_CURRENT_SOURCE_DIR}/WheelInput"
    "${CMAKE_CURRENT_SOURCE_DIR}/WheelCalibration")
target_compile_features(srxr_detection PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(srxr_detection PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(srxr_detection PRIVATE -Wall -Wextra -Wpedantic)
endif()
