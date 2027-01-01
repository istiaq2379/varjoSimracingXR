# OutlineFinder in src/detection (model-algorithm-dev; SR-20, IF-13): UT-40. Every picture is
# made by the test itself. Same srxr_detection library as MaskGeometry.cmake.
add_executable(ut_detection_outlinefinder "${CMAKE_CURRENT_LIST_DIR}/OutlineFinderTest.cpp")
target_link_libraries(ut_detection_outlinefinder PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_outlinefinder)
gtest_discover_tests(ut_detection_outlinefinder DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 300)
