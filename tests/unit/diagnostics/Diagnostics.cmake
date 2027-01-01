# Diagnostics in src/diagnostics (IF-09): RunHealth (the layer log parser, the run
# health summary and the run log; UT-16, the part RunHealth provides) and the portable
# SystemStatus logic (proposed UT-30).
#
# The code under test is src/diagnostics' own srxr_diagnostics static library, portable
# C++17. Not built here: the srxr_runlog tool, and srxr_diagnostics_win (the real
# Windows SystemProbe: process list, registry, VarjoLib); the tests use a fake probe.
# EXCLUDE_FROM_ALL: only what the tests link is built.
set(SRXR_DIAGNOSTICS_BUILD_TOOLS OFF)
add_subdirectory("${SRXR_REPO_ROOT}/src/diagnostics" "${CMAKE_CURRENT_BINARY_DIR}/src-diagnostics" EXCLUDE_FROM_ALL)

add_executable(ut_diagnostics
    "${CMAKE_CURRENT_LIST_DIR}/CountersTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/RecorderTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/RunHealthTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/SystemStatusTest.cpp")
target_link_libraries(ut_diagnostics PRIVATE srxr_diagnostics GTest::gtest_main)
srxr_unit_test_warnings(ut_diagnostics)

gtest_discover_tests(ut_diagnostics DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)

# UT-33: CrashReporter (M19, SR-16). The Windows part makes real faults, with /EHa as the layer.
if(NOT TARGET srxr_crash)
    add_subdirectory("${SRXR_REPO_ROOT}/src/diagnostics/CrashReporter" "${CMAKE_CURRENT_BINARY_DIR}/src-crash" EXCLUDE_FROM_ALL)
endif()
add_executable(ut_diagnostics_crash
    "${CMAKE_CURRENT_LIST_DIR}/CrashReporterTest.cpp")
target_link_libraries(ut_diagnostics_crash PRIVATE srxr_crash GTest::gtest_main)
srxr_unit_test_warnings(ut_diagnostics_crash)
gtest_discover_tests(ut_diagnostics_crash DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
if(WIN32)
    add_executable(ut_diagnostics_crash_win
        "${CMAKE_CURRENT_LIST_DIR}/CrashReporterWinTest.cpp")
    target_link_libraries(ut_diagnostics_crash_win PRIVATE srxr_crash GTest::gtest_main)
    srxr_unit_test_warnings(ut_diagnostics_crash_win)
    target_compile_options(ut_diagnostics_crash_win PRIVATE /EHa)
    gtest_discover_tests(ut_diagnostics_crash_win DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)
endif()
