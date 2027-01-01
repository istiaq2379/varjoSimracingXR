# RigProfiles and SetupCheck (M8b), src/frontend's srxr_setup_logic. UT-41 (SR-21) and UT-43
# (UR-08, SR-14). LauncherLogic.cmake adds src/frontend, so it comes first.
add_executable(ut_frontend_setup
    "${CMAKE_CURRENT_LIST_DIR}/RigProfilesTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/SetupCheckTest.cpp")
target_link_libraries(ut_frontend_setup PRIVATE srxr_setup_logic GTest::gtest_main)
srxr_unit_test_warnings(ut_frontend_setup)
gtest_discover_tests(ut_frontend_setup DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
