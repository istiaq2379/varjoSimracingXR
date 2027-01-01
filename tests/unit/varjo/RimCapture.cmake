# RimCapture: measuring the wheel rim on the bench (M6; SR-02, SR-10). Part of UT-20.
# srxr_config and srxr_detection: added by tests/unit/config and tests/unit/detection.
add_executable(ut_varjo_rimcapture
    "${CMAKE_CURRENT_LIST_DIR}/RimCaptureTest.cpp"
    "${SRXR_VARJO_DIR}/simracingxr/RimCapture.cpp")
target_include_directories(ut_varjo_rimcapture PRIVATE "${SRXR_VARJO_DIR}/simracingxr")
target_link_libraries(ut_varjo_rimcapture PRIVATE srxr_config srxr_detection GTest::gtest_main)
srxr_unit_test_warnings(ut_varjo_rimcapture)
gtest_discover_tests(ut_varjo_rimcapture DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
