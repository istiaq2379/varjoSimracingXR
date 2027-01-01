# WheelReader: the steering wheel in the launcher (M7), src/frontend's srxr_wheel_logic.
# UT-42 (SR-03, SR-14, IF-03, IF-14). The device is a fake; DirectInput itself is tested on
# the rig (IT-07). LauncherLogic.cmake adds src/frontend, so it comes first.
add_executable(ut_frontend_wheelreader "${CMAKE_CURRENT_LIST_DIR}/WheelReaderTest.cpp")
target_link_libraries(ut_frontend_wheelreader PRIVATE srxr_wheel_logic GTest::gtest_main)
srxr_unit_test_warnings(ut_frontend_wheelreader)
gtest_discover_tests(ut_frontend_wheelreader DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)
