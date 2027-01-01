# PartDetector in src/detection (model-algorithm-dev; SR-20): UT-48. The model is a fake that
# gives the output the test wants; the real one and ONNX Runtime are tested on the PC (IT-23).
# Same srxr_detection library as MaskGeometry.cmake.
add_executable(ut_detection_partdetector "${CMAKE_CURRENT_LIST_DIR}/PartDetectorTest.cpp")
target_link_libraries(ut_detection_partdetector PRIVATE srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_detection_partdetector)
gtest_discover_tests(ut_detection_partdetector DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
