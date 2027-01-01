# PictureFinderConfig: "Find in a picture" in the launcher (M7b), src/frontend's
# srxr_picture_logic. UT-48, the settings half (SR-14, SR-20). LauncherLogic.cmake adds
# src/frontend, so it comes first.
add_executable(ut_frontend_picturefinder "${CMAKE_CURRENT_LIST_DIR}/PictureFinderConfigTest.cpp")
target_link_libraries(ut_frontend_picturefinder PRIVATE srxr_picture_logic srxr_test_mask_logic GTest::gtest_main)
target_compile_definitions(ut_frontend_picturefinder PRIVATE SRXR_REPO_ROOT="${SRXR_REPO_ROOT}")
srxr_unit_test_warnings(ut_frontend_picturefinder)
gtest_discover_tests(ut_frontend_picturefinder DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
