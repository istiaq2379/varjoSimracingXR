# HeadsetMenu: the headset menu without Windows or Dear ImGui, src/frontend's
# srxr_menu_logic (MenuHotkey.h, MenuModel.h; SR-14, SR-19). UT-39.
#
# srxr_menu_logic is added by src/frontend, which LauncherLogic.cmake adds, so that file
# must be included first. The tests read the shipped config/launcher.json and
# schemas/launcher.schema.json, so they get the repository root as a definition.
if(NOT TARGET srxr_menu_logic)
    message(FATAL_ERROR "tests/unit/frontend/HeadsetMenu.cmake needs srxr_menu_logic: include LauncherLogic.cmake first")
endif()

add_executable(ut_frontend_headsetmenu
    "${CMAKE_CURRENT_LIST_DIR}/MenuHotkeyTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/MenuModelTest.cpp")
target_link_libraries(ut_frontend_headsetmenu PRIVATE srxr_menu_logic GTest::gtest_main)
target_compile_definitions(ut_frontend_headsetmenu PRIVATE SRXR_UT39_REPO_ROOT="${SRXR_REPO_ROOT}")
srxr_unit_test_warnings(ut_frontend_headsetmenu)

gtest_discover_tests(ut_frontend_headsetmenu DISCOVERY_MODE PRE_TEST)
