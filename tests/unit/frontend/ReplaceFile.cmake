# ReplaceFile: WinUtil's replaceFile, the launcher's way of replacing a file the layer
# watches (SR-01, SR-04, IF-08). Part of UT-31, and UT-02's
# reading of a file meanwhile (srxr_config). Windows only: it is about how Windows
# treats open files. LauncherLogic.cmake must be included first.
if(WIN32)
    if(NOT TARGET srxr_recenter_logic OR NOT TARGET srxr_launcher_logic)
        message(FATAL_ERROR "tests/unit/frontend/ReplaceFile.cmake needs src/frontend's libraries: include LauncherLogic.cmake first")
    endif()

    add_executable(ut_frontend_replacefile
        "${CMAKE_CURRENT_LIST_DIR}/ReplaceFileTest.cpp"
        "${SRXR_REPO_ROOT}/src/frontend/Launcher/WinUtil.cpp")
    target_include_directories(ut_frontend_replacefile PRIVATE "${SRXR_REPO_ROOT}/src/frontend/Launcher")
    target_link_libraries(ut_frontend_replacefile PRIVATE srxr_recenter_logic srxr_launcher_logic srxr_config GTest::gtest_main)
    srxr_unit_test_warnings(ut_frontend_replacefile)

    gtest_discover_tests(ut_frontend_replacefile DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
endif()
