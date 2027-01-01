# HeadsetMenu: the headset menu without Windows or Dear ImGui, src/frontend's
# srxr_menu_logic (LayerState.h, MenuHotkey.h, MenuModel.h, MenuPublisher.h, MenuSession.h;
# SR-14, SR-19). UT-39, and the desktop as a panel (DesktopPanel.h; UT-45). LayerStateTest reads what the layer writes, so the layer's
# RigAnchorStore.cpp (plain C++17) is compiled in, as Recenter.cmake does. MenuMaskMovesTest
# joins the menu with the launcher's rig.json store (srxr_test_mask_logic).
#
# srxr_menu_logic is added by src/frontend, which LauncherLogic.cmake adds, so that file
# must be included first. The tests read the shipped config/launcher.json and
# schemas/launcher.schema.json, so they get the repository root as a definition.
if(NOT TARGET srxr_menu_logic)
    message(FATAL_ERROR "tests/unit/frontend/HeadsetMenu.cmake needs srxr_menu_logic: include LauncherLogic.cmake first")
endif()

# The layer's threads arm its crash guard (M19).
if(NOT TARGET srxr_crash)
    add_subdirectory("${SRXR_REPO_ROOT}/src/diagnostics/CrashReporter" "${CMAKE_CURRENT_BINARY_DIR}/src-crash" EXCLUDE_FROM_ALL)
endif()
add_executable(ut_frontend_headsetmenu
    "${CMAKE_CURRENT_LIST_DIR}/DesktopPanelTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/LayerStateTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/MenuHotkeyTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/MenuMaskMovesTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/MenuModelTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/MenuPublisherTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/MenuSessionTest.cpp"
    "${SRXR_REPO_ROOT}/src/varjo/FrameHook/ConfigFile.cpp"
    "${SRXR_REPO_ROOT}/src/varjo/FrameHook/RigAnchorStore.cpp")
target_include_directories(ut_frontend_headsetmenu PRIVATE "${SRXR_REPO_ROOT}/src/varjo/FrameHook")
target_link_libraries(ut_frontend_headsetmenu PRIVATE srxr_menu_logic srxr_test_mask_logic srxr_detection srxr_crash GTest::gtest_main)
target_compile_definitions(ut_frontend_headsetmenu PRIVATE SRXR_UT39_REPO_ROOT="${SRXR_REPO_ROOT}")
srxr_unit_test_warnings(ut_frontend_headsetmenu)

gtest_discover_tests(ut_frontend_headsetmenu DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
