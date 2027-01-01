# GameLight in src/detection (model-algorithm-dev; SR-23): UT-49. srxr_detection: added by
# MaskGeometry.cmake.
add_executable(ut_detection_light "${CMAKE_CURRENT_LIST_DIR}/GameLightTest.cpp")
target_link_libraries(ut_detection_light PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_light)
gtest_discover_tests(ut_detection_light DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
