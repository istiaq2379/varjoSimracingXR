# MaskCalibration: lining up the masks on the bench (M8), src/frontend's srxr_calibration_logic.
# UT-09 and UT-10 (SR-14, IF-06). LauncherLogic.cmake adds src/frontend, so it comes first.
add_executable(ut_frontend_maskcalibration "${CMAKE_CURRENT_LIST_DIR}/MaskCalibrationTest.cpp")
target_link_libraries(ut_frontend_maskcalibration PRIVATE srxr_calibration_logic GTest::gtest_main)
srxr_unit_test_warnings(ut_frontend_maskcalibration)
gtest_discover_tests(ut_frontend_maskcalibration DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
