# SettingsForm, SettingsStore and SettingsPicker (M18), src/frontend's srxr_editor_logic. UT-22
# (SR-14, IF-08). LauncherLogic.cmake adds src/frontend, so it comes first.
add_executable(ut_frontend_editor
    "${CMAKE_CURRENT_LIST_DIR}/SettingsEditorTest.cpp")
target_link_libraries(ut_frontend_editor PRIVATE srxr_editor_logic GTest::gtest_main)
srxr_unit_test_warnings(ut_frontend_editor)
gtest_discover_tests(ut_frontend_editor DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
