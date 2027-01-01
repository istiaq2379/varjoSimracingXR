# ButtonMapping (M8c), src/frontend's srxr_button_logic. UT-37 (SR-18, IF-11).
# LauncherLogic.cmake adds src/frontend, so it comes first.
add_executable(ut_frontend_buttons "${CMAKE_CURRENT_LIST_DIR}/ButtonMappingTest.cpp")
target_link_libraries(ut_frontend_buttons PRIVATE srxr_button_logic GTest::gtest_main)
srxr_unit_test_warnings(ut_frontend_buttons)
gtest_discover_tests(ut_frontend_buttons DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)
