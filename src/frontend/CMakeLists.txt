# Front end (frontend-dev). Today: SimRacingXR_Launcher, the desktop window that
# shows whether the Varjo XR-4 and SimRacingXR run, registers the layer, starts the
# bench with or without it and writes the run log (milestone M1; IF-09, IF-10,
# IT-01), and srxr, the command-line launcher that starts a game with the layer
# (milestone M2, first version of M8d; SR-09, SR-12 in part, IT-02). The launcher
# also draws the headset menu (M5, SR-19). The ConfigEditor joins them later on the same
# Dear ImGui setup.
#
# Standalone (Windows, x64 MSVC):
#   cmake -S src/frontend -B build/frontend -A x64 -DSRXR_BUILD_COMMIT=<sha> -DSRXR_BUILD_BRANCH=<branch>
#   cmake --build build/frontend --config Release --target SimRacingXR_Launcher srxr

# Dear ImGui is fetched at configure time; offline, pass
#   -DFETCHCONTENT_SOURCE_DIR_IMGUI=<path to a Dear ImGui v1.91.8 checkout>.
cmake_minimum_required(VERSION 3.20)  # sets CMP0091 NEW, so CMAKE_MSVC_RUNTIME_LIBRARY applies
project(SimRacingXRFrontend VERSION 0.1.0 LANGUAGES CXX)

# Static C++ runtime (/MT, /MTd in Debug) for every target of a standalone build:
# srxr_openxr, srxr_diagnostics, srxr_diagnostics_win, srxr_runlog, srxr_config, srxr_detection, srxr_panelshare,
# srxr_launcher_logic, srxr_cli_logic, srxr_recenter_logic, srxr_menu_logic, srxr_test_mask_logic, srxr_wheel_logic, srxr_imgui, SimRacingXR_Launcher and srxr. A launcher built with VS 17.10 or later against
# the DLL runtime crashes in std::mutex when the rig has an older msvcp140.dll. Set
# before any add_subdirectory or FetchContent, since each target takes the value it
# sees when it is created. Left alone when a parent project (tests/unit, whose
# GoogleTest uses /MD) adds this folder, so its targets keep matching runtimes.
if(MSVC AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

option(SRXR_FRONTEND_BUILD_APP "Build SimRacingXR_Launcher and srxr and fetch Dear ImGui (Windows); OFF builds only the portable logic libraries" ON)
set(SRXR_BUILD_COMMIT "local" CACHE STRING "Commit shown by the launcher and srxr and written into their logs")
set(SRXR_BUILD_BRANCH "local" CACHE STRING "Branch shown by the launcher and srxr and written into their logs")


# The code the launcher uses, each in its own binary folder. Skipped when a parent
# project (e.g. tests/unit) already added it.
get_filename_component(SRXR_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
if(NOT TARGET srxr_openxr)
    add_subdirectory("${SRXR_SRC_DIR}/openxr" "${CMAKE_CURRENT_BINARY_DIR}/openxr")
endif()
if(NOT TARGET srxr_diagnostics)
    add_subdirectory("${SRXR_SRC_DIR}/diagnostics" "${CMAKE_CURRENT_BINARY_DIR}/diagnostics")
endif()
# srxr_detection (src/detection) first: srxr_config links it for MaskGeometry's types.
# Added here, before src/config, because src/config can only defer its own add to the
# end of the parent's configure, where CMake no longer allows add_subdirectory.
if(NOT TARGET srxr_detection)
    add_subdirectory("${SRXR_SRC_DIR}/detection" "${CMAKE_CURRENT_BINARY_DIR}/detection" EXCLUDE_FROM_ALL)
endif()
# srxr_config (src/config): the JSON reader srxr uses for launcher.json, and
# ConfigLoader, ConfigStore and RigConfig.
if(NOT TARGET srxr_config)
    add_subdirectory("${SRXR_SRC_DIR}/config" "${CMAKE_CURRENT_BINARY_DIR}/config")
endif()
# srxr_gameprofiles (src/openxr/GameProfiles): games.json, the games the layer works in (M13).
if(NOT TARGET srxr_gameprofiles)
    add_subdirectory("${SRXR_SRC_DIR}/openxr/GameProfiles" "${CMAKE_CURRENT_BINARY_DIR}/gameprofiles" EXCLUDE_FROM_ALL)
endif()

function(srxr_frontend_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# Portable: the launcher's decisions (paths, the bench's environment block, headlines,
# run log checks), its file helpers behind seams (FileAccess) and the mask switches
# (MaskSwitchFile, MaskSwitchStore). Builds anywhere, so unit tests link it on any platform.
add_library(srxr_launcher_logic STATIC
    Launcher/LauncherLogic.cpp
    Launcher/FileAccess.cpp
    Launcher/MaskSwitchFile.cpp
    Launcher/MaskSwitchStore.cpp)
target_include_directories(srxr_launcher_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
target_link_libraries(srxr_launcher_logic PUBLIC srxr_openxr srxr_diagnostics)
target_compile_features(srxr_launcher_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_launcher_logic)

# Portable: srxr's decisions (arguments, the game list from launcher.json, the launch
# plan and the whole program behind a platform interface). The JSON reader comes from
# srxr_config. Builds anywhere, so unit tests (proposed UT-34) link it on any platform.
add_library(srxr_cli_logic STATIC Cli/SrxrCli.cpp Cli/LaunchProfile.cpp)
target_include_directories(srxr_cli_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Cli")
target_link_libraries(srxr_cli_logic PUBLIC srxr_launcher_logic srxr_openxr srxr_config)
target_compile_features(srxr_cli_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_cli_logic)

# Portable: the launcher's Test mask (M3) panel without its UI: reading, merging and
# atomically writing the layer's test-mask.cfg, the write throttle, the hole size
# model, and the panel's ranges and defaults from launcher.json's testMaskPanel
# section (JsonValue from srxr_config, the launcher.json lookup from srxr_cli_logic), and
# since M4 the Masks (rig.json) panel without its UI: RigMaskEditor (read, edit, clamp to
# rig.schema.json, check as the layer does, write rig.json) and RigMaskPanelConfig (the
# schema's limits and launcher.json's rigMaskPanel section), and RigMaskStore, which the
# panel and the headset menu share (M5). Builds anywhere, so unit
# tests link it on any platform.
add_library(srxr_test_mask_logic STATIC Launcher/TestMaskFile.cpp Launcher/TestMaskPanelConfig.cpp
    Launcher/RigMaskEditor.cpp Launcher/RigMaskPanelConfig.cpp Launcher/RigMaskStore.cpp)
target_include_directories(srxr_test_mask_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
target_link_libraries(srxr_test_mask_logic PUBLIC srxr_cli_logic srxr_launcher_logic)
target_compile_features(srxr_test_mask_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_test_mask_logic)

# Portable: the launcher's recenter hotkey without Windows (SR-04, SR-14, UT-36): its text,
# launcher.json's recenter section (JsonValue and the lookup come from srxr_cli_logic)
# and the request file's path and text; and the mask hotkeys of its maskHotkeys section
# (SR-01, SR-14). Builds anywhere, so unit tests link it on any platform.
add_library(srxr_recenter_logic STATIC
    Launcher/RecenterHotkey.cpp
    Launcher/LauncherSection.cpp
    Launcher/MaskHotkeys.cpp)
target_include_directories(srxr_recenter_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
target_link_libraries(srxr_recenter_logic PUBLIC srxr_cli_logic srxr_launcher_logic)
target_compile_features(srxr_recenter_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_recenter_logic)

# Portable: the headset menu without Windows or Dear ImGui (M5; SR-14, SR-19, UT-39):
# launcher.json's headsetMenu section, which keys to register when, what each key does
# (MenuModel, MenuSession) and when the picture is drawn and published (MenuPublisher).
# srxr_panelshare is the launcher's side of IF-12, from src/varjo/HeadsetPanel.
if(NOT TARGET srxr_panelshare)
    add_subdirectory("${SRXR_SRC_DIR}/varjo/HeadsetPanel" "${CMAKE_CURRENT_BINARY_DIR}/headsetpanel")
endif()
add_library(srxr_menu_logic STATIC
    HeadsetMenu/DesktopPanel.cpp
    HeadsetMenu/LayerState.cpp
    HeadsetMenu/MenuHotkey.cpp
    HeadsetMenu/MenuModel.cpp
    HeadsetMenu/MenuPublisher.cpp
    HeadsetMenu/MenuSession.cpp)
target_include_directories(srxr_menu_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/HeadsetMenu")
target_link_libraries(srxr_menu_logic PUBLIC srxr_panelshare srxr_recenter_logic srxr_cli_logic srxr_launcher_logic)
target_compile_features(srxr_menu_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_menu_logic)

# Lining up the masks on the bench (M8; UT-09, UT-10). The bench (varjo-openxr) links it.
add_library(srxr_calibration_logic STATIC Calibration/MaskCalibration.cpp)
target_include_directories(srxr_calibration_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Calibration")
target_link_libraries(srxr_calibration_logic PUBLIC srxr_test_mask_logic srxr_config srxr_detection)
target_compile_features(srxr_calibration_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_calibration_logic)

# The rigs, wheels, button boxes and masks as profiles, and what the one-time setup still
# needs (M8b; UR-08, UR-17, SR-21, UT-41, UT-43). Builds anywhere.
add_library(srxr_setup_logic STATIC Profiles/RigProfiles.cpp Setup/SetupCheck.cpp)
target_include_directories(srxr_setup_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Profiles" "${CMAKE_CURRENT_SOURCE_DIR}/Setup")
target_link_libraries(srxr_setup_logic PUBLIC srxr_test_mask_logic srxr_config srxr_detection)
target_compile_features(srxr_setup_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_setup_logic)

# Portable: the forms made from the config files' schemas, for the window and the headset menu
# (M18; SR-14, IF-08, UT-22).
add_library(srxr_editor_logic STATIC Editor/SettingsForm.cpp Editor/SettingsStore.cpp Editor/SettingsPicker.cpp)
target_include_directories(srxr_editor_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Editor")
target_link_libraries(srxr_editor_logic PUBLIC srxr_picture_logic srxr_menu_logic srxr_test_mask_logic srxr_recenter_logic srxr_cli_logic srxr_launcher_logic srxr_gameprofiles srxr_config)
target_compile_features(srxr_editor_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_editor_logic)

# Portable: reading the steering wheel without DirectInput (M7; SR-03, UT-42), and its
# settings in input.json and calibration.json. srxr_panelshare has WheelShare, the
# launcher's side of IF-14.
find_package(Threads REQUIRED)
add_library(srxr_wheel_logic STATIC Launcher/WheelReader.cpp Launcher/IracingAngle.cpp)
target_include_directories(srxr_wheel_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
target_link_libraries(srxr_wheel_logic PUBLIC srxr_panelshare srxr_launcher_logic srxr_config srxr_detection Threads::Threads)
target_compile_features(srxr_wheel_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_wheel_logic)

# Keys, wheel buttons and button box buttons that do something in a game (M8c; SR-18, IF-11,
# UT-37). Builds anywhere; ButtonInputsWin is the launcher's.
add_library(srxr_button_logic STATIC Buttons/ButtonMapping.cpp)
target_include_directories(srxr_button_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Buttons")
target_link_libraries(srxr_button_logic PUBLIC srxr_panelshare srxr_recenter_logic srxr_config Threads::Threads)
target_compile_features(srxr_button_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_button_logic)
# "Find in a picture" (M7b): its settings. The search itself is srxr_detection's PartDetector.
add_library(srxr_picture_logic STATIC Launcher/PictureFinderConfig.cpp)
target_include_directories(srxr_picture_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Launcher")
target_link_libraries(srxr_picture_logic PUBLIC srxr_recenter_logic srxr_config srxr_detection)
target_compile_features(srxr_picture_logic PUBLIC cxx_std_17)
srxr_frontend_warnings(srxr_picture_logic)

if(NOT SRXR_FRONTEND_BUILD_APP)
    message(STATUS "SimRacingXR front end: SRXR_FRONTEND_BUILD_APP is OFF; only srxr_launcher_logic, srxr_cli_logic, srxr_recenter_logic, srxr_test_mask_logic, srxr_menu_logic, srxr_calibration_logic, srxr_setup_logic, srxr_button_logic and srxr_wheel_logic are built.")
    return()
endif()
if(NOT WIN32)
    message(STATUS "SimRacingXR front end: SimRacingXR_Launcher and srxr are Windows only; only the logic libraries are built here.")
    return()
endif()

# srxr: the command-line launcher, a console exe. It needs no Dear ImGui. The default
# game list, config/launcher.json, is copied beside it (build folder\config), the
# layout it looks in after %LOCALAPPDATA%\SimRacingXR\config, and its schema to
# build folder\schemas, where the list's "$schema" (../schemas/launcher.schema.json)
# finds it, as in the rig bundle. The default rig profile, config/rig.json, and its
# schema go beside them the same way, so the bundle carries the file to copy into
# %LOCALAPPDATA%\SimRacingXR\config and edit (M4; the layer has both built in too).
get_filename_component(SRXR_REPO_DIR "${SRXR_SRC_DIR}/.." ABSOLUTE)
add_executable(srxr Cli/main.cpp Cli/CliWin.cpp Launcher/WinUtil.cpp)
target_link_libraries(srxr PRIVATE srxr_cli_logic srxr_launcher_logic srxr_openxr shell32 user32 advapi32)
target_compile_definitions(srxr PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    SRXR_CLI_VERSION="${SimRacingXRFrontend_VERSION}"
    SRXR_BUILD_COMMIT="${SRXR_BUILD_COMMIT}"
    SRXR_BUILD_BRANCH="${SRXR_BUILD_BRANCH}")
srxr_frontend_warnings(srxr)
add_custom_command(TARGET srxr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:srxr>/config"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/launcher.json" "$<TARGET_FILE_DIR:srxr>/config/launcher.json"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:srxr>/schemas"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/launcher.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/launcher.schema.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/rig.json" "$<TARGET_FILE_DIR:srxr>/config/rig.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/rig.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/rig.schema.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/calibration.json" "$<TARGET_FILE_DIR:srxr>/config/calibration.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/calibration.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/calibration.schema.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/input.json" "$<TARGET_FILE_DIR:srxr>/config/input.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/input.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/input.schema.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/pipeline.json" "$<TARGET_FILE_DIR:srxr>/config/pipeline.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/diagnostics.json" "$<TARGET_FILE_DIR:srxr>/config/diagnostics.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/config/games.json" "$<TARGET_FILE_DIR:srxr>/config/games.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/games.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/games.schema.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/pipeline.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/pipeline.schema.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_REPO_DIR}/schemas/diagnostics.schema.json" "$<TARGET_FILE_DIR:srxr>/schemas/diagnostics.schema.json"
    VERBATIM)


# Dear ImGui v1.91.8 (MIT), Win32 and DirectX 11 backends. It has no CMake project,
# so FetchContent only downloads it and the library is defined here.
include(FetchContent)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.8
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(imgui)

add_library(srxr_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_demo.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp")
target_include_directories(srxr_imgui PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
target_compile_definitions(srxr_imgui PUBLIC UNICODE _UNICODE)
target_link_libraries(srxr_imgui PUBLIC d3d11 dxgi d3dcompiler dwmapi imm32)
# Third-party code: its own warnings are not ours to fix.
if(MSVC)
    target_compile_options(srxr_imgui PRIVATE /W0 /utf-8)
endif()

# The trained model's runner (M7b): fetches ONNX Runtime and sets SRXR_ONNXRUNTIME_DIR.
add_subdirectory("${SRXR_SRC_DIR}/detection/PartDetector" "${CMAKE_CURRENT_BINARY_DIR}/partmodel")

add_executable(SimRacingXR_Launcher WIN32
    Launcher/main.cpp
    Launcher/LauncherApp.cpp
    Launcher/BenchProcess.cpp
    Launcher/PictureFileWin.cpp
    Launcher/PicturePanel.cpp
    Launcher/StatusWorker.cpp
    Launcher/WheelDeviceWin.cpp
    Launcher/WinUtil.cpp
    HeadsetMenu/DesktopPictureWin.cpp
    HeadsetMenu/HeadsetMenuWin.cpp
    Buttons/ButtonInputsWin.cpp
    HeadsetMenu/MenuPictureWin.cpp)
target_link_libraries(SimRacingXR_Launcher PRIVATE
    srxr_editor_logic srxr_gameprofiles srxr_button_logic srxr_setup_logic srxr_menu_logic srxr_wheel_logic srxr_test_mask_logic srxr_recenter_logic srxr_cli_logic srxr_launcher_logic srxr_openxr srxr_diagnostics srxr_diagnostics_win srxr_imgui
    srxr_picture_logic srxr_partmodel ole32 windowscodecs
    shell32 comdlg32 user32 advapi32 dinput8 dxguid)
target_compile_definitions(SimRacingXR_Launcher PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    SRXR_LAUNCHER_VERSION="${SimRacingXRFrontend_VERSION}"
    SRXR_BUILD_COMMIT="${SRXR_BUILD_COMMIT}"
    SRXR_BUILD_BRANCH="${SRXR_BUILD_BRANCH}")
srxr_frontend_warnings(SimRacingXR_Launcher)
# The launcher reads its hotkeys and the Test mask panel's settings from launcher.json, the copy srxr's post-build
# step puts in the same folder (build folder\config). Building the launcher builds srxr
# first, so that copy is there, and the two exes never copy the same file at the same
# time in a parallel build.
# The launcher loads it from its own folder when a model is opened; its licences go with it.
add_custom_command(TARGET SimRacingXR_Launcher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_ONNXRUNTIME_DIR}/lib/onnxruntime.dll" "$<TARGET_FILE_DIR:SimRacingXR_Launcher>/onnxruntime.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_ONNXRUNTIME_DIR}/LICENSE" "$<TARGET_FILE_DIR:SimRacingXR_Launcher>/onnxruntime-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRXR_ONNXRUNTIME_DIR}/ThirdPartyNotices.txt" "$<TARGET_FILE_DIR:SimRacingXR_Launcher>/onnxruntime-ThirdPartyNotices.txt"
    VERBATIM)
add_dependencies(SimRacingXR_Launcher srxr)
