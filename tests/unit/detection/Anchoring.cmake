# Anchoring in src/detection (model-algorithm-dev; SR-04, IF-04): UT-11, UT-12.
#
# Same srxr_detection library as MaskGeometry.cmake, which normally adds it first.
if(NOT TARGET srxr_detection)
    add_subdirectory("${SRXR_REPO_ROOT}/src/detection" "${CMAKE_CURRENT_BINARY_DIR}/src-detection" EXCLUDE_FROM_ALL)
endif()

add_executable(ut_detection_anchoring
    "${CMAKE_CURRENT_LIST_DIR}/RigAnchorTest.cpp")
target_link_libraries(ut_detection_anchoring PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_anchoring)

gtest_discover_tests(ut_detection_anchoring DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
