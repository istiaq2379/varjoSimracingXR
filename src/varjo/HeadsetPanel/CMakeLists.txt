# srxr_panelshare: IF-12, the shared memory and the shared texture between the launcher
# and the layer (varjo-xr4-integration-dev, agreed with frontend-dev; SR-19, UT-38).
# No OpenXR and nothing else of src/varjo, so src/frontend can add this folder on its own:
#   if(NOT TARGET srxr_panelshare)
#       add_subdirectory("${SRXR_SRC_DIR}/varjo/HeadsetPanel" "${CMAKE_CURRENT_BINARY_DIR}/headsetpanel")
#   endif()
# HeadsetPanel itself, the layer's side, is srxr_headsetpanel in src/varjo/CMakeLists.txt.
cmake_minimum_required(VERSION 3.20)
project(SimRacingXRPanelShare VERSION 0.1.0 LANGUAGES CXX)

# The steering angle (WheelShare, M7) goes the same way between the same two programs.
add_library(srxr_panelshare STATIC
    PanelShare.cpp
    PanelShareWin.cpp
    ../WheelShare/WheelShare.cpp
    ../WheelShare/WheelShareWin.cpp)
target_include_directories(srxr_panelshare PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/../WheelShare")
target_compile_features(srxr_panelshare PUBLIC cxx_std_17)
set_target_properties(srxr_panelshare PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(WIN32)
    # PanelTexture works through the caller's device: nothing is linked from d3d11 or dxgi.
    target_sources(srxr_panelshare PRIVATE PanelTexture.cpp)
    target_link_libraries(srxr_panelshare PUBLIC advapi32)
endif()
if(MSVC)
    target_compile_options(srxr_panelshare PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(srxr_panelshare PRIVATE -Wall -Wextra -Wpedantic)
endif()
