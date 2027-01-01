# BodyOutline in src/detection (model-algorithm-dev; SR-22, SR-24): UT-50. srxr_detection: added
# by MaskGeometry.cmake.
add_executable(ut_detection_body "${CMAKE_CURRENT_LIST_DIR}/BodyOutlineTest.cpp")
target_link_libraries(ut_detection_body PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_body)
gtest_discover_tests(ut_detection_body DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
