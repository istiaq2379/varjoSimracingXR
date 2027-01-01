# WheelCalibration in src/detection (model-algorithm-dev; SR-02, IF-02): UT-20.
#
# Same srxr_detection library as MaskGeometry.cmake, which normally adds it first.
if(NOT TARGET srxr_detection)
    add_subdirectory("${SRXR_REPO_ROOT}/src/detection" "${CMAKE_CURRENT_BINARY_DIR}/src-detection" EXCLUDE_FROM_ALL)
endif()

add_executable(ut_detection_wheelcalibration
    "${CMAKE_CURRENT_LIST_DIR}/WheelCalibrationTest.cpp")
target_link_libraries(ut_detection_wheelcalibration PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_wheelcalibration)

gtest_discover_tests(ut_detection_wheelcalibration DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
