# HeadsetPanel: the launcher's menu shown in the headset (M5, src/varjo/HeadsetPanel).
# UT-38 (SR-19, SR-11, SR-07, IF-12).
#
# FrameHook.cmake adds src/varjo, which has the two libraries under test:
# srxr_panelshare (both sides of IF-12) and srxr_headsetpanel (the layer's side).
# ut_varjo_headsetpanel runs on fakes only. ut_varjo_headsetpanel_win (Windows only) runs
# the real shared memory under names of its own, and the real texture and copy on two WARP
# devices, the launcher's and the game's, with an OpenXR runtime of the test's own.
#
# The timeout is part of the test: a layer that waited for a busy launcher would hang.
find_package(Threads REQUIRED)
add_executable(ut_varjo_headsetpanel
    "${CMAKE_CURRENT_LIST_DIR}/PanelShareTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/HeadsetPanelTest.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/HeadsetPanelFakes.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/HeadsetPanelTestSupport.cpp")
target_link_libraries(ut_varjo_headsetpanel PRIVATE srxr_headsetpanel Threads::Threads GTest::gtest_main)
srxr_unit_test_warnings(ut_varjo_headsetpanel)
gtest_discover_tests(ut_varjo_headsetpanel DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)

if(WIN32)
    add_executable(ut_varjo_headsetpanel_win
        "${CMAKE_CURRENT_LIST_DIR}/PanelShareWinTest.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/PanelPictureWarpTest.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/HeadsetPanelFakes.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/HeadsetPanelTestSupport.cpp")
    target_link_libraries(ut_varjo_headsetpanel_win PRIVATE srxr_headsetpanel d3d11 dxgi advapi32 GTest::gtest_main)
    srxr_unit_test_warnings(ut_varjo_headsetpanel_win)
    gtest_discover_tests(ut_varjo_headsetpanel_win DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)
endif()
