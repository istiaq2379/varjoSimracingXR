# HandMask and PoseFilter in src/detection (model-algorithm-dev; SR-05, IF-02): UT-13 and
# UT-21. srxr_detection: added by MaskGeometry.cmake.
add_executable(ut_detection_hands "${CMAKE_CURRENT_LIST_DIR}/HandMaskTest.cpp")
target_link_libraries(ut_detection_hands PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_hands)
gtest_discover_tests(ut_detection_hands DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
