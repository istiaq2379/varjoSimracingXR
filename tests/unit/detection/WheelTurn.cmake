# RigKinematics and WheelInput in src/detection (model-algorithm-dev; SR-03, IF-03): UT-04 to
# UT-07. srxr_detection: added by MaskGeometry.cmake.
add_executable(ut_detection_wheelturn
    "${CMAKE_CURRENT_LIST_DIR}/WheelTurnTest.cpp")
target_link_libraries(ut_detection_wheelturn PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_wheelturn)

gtest_discover_tests(ut_detection_wheelturn DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
