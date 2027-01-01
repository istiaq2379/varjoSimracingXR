# GameProfiles and GameQuirks: games.json (M13; SR-09, IF-10). UT-17. src/varjo adds
# srxr_gameprofiles before this folder; the test reads the shipped config/launcher.json too.
add_executable(ut_openxr_gameprofiles
    "${CMAKE_CURRENT_LIST_DIR}/GameProfilesTest.cpp")
target_link_libraries(ut_openxr_gameprofiles PRIVATE srxr_gameprofiles GTest::gtest_main)
target_compile_definitions(ut_openxr_gameprofiles PRIVATE SRXR_UT17_REPO_ROOT="${SRXR_REPO_ROOT}")
srxr_unit_test_warnings(ut_openxr_gameprofiles)

gtest_discover_tests(ut_openxr_gameprofiles DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
