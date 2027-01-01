# srxr_profiler: the layer's timing zones (Profiler.h; SR-15, IF-09). Included by src/varjo.
# Only headers, and nothing in them, unless SRXR_PROFILING is on. That build is for the
# developer: never in the rig bundle or the installer, since Tracy listens on a port.
option(SRXR_PROFILING "Build the layer with Tracy's zones" OFF)

if(NOT SRXR_PROFILING)
    add_library(srxr_profiler INTERFACE)
    target_include_directories(srxr_profiler INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
    return()
endif()

include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
set(TRACY_STATIC ON CACHE BOOL "" FORCE)
set(TRACY_ENABLE ON CACHE BOOL "" FORCE)
set(TRACY_ON_DEMAND ON CACHE BOOL "" FORCE)          # record only while the program is connected
set(TRACY_ONLY_LOCALHOST ON CACHE BOOL "" FORCE)     # this PC only
set(TRACY_NO_BROADCAST ON CACHE BOOL "" FORCE)
set(TRACY_DELAYED_INIT ON CACHE BOOL "" FORCE)
set(TRACY_MANUAL_LIFETIME ON CACHE BOOL "" FORCE)    # nothing starts when the DLL loads
set(TRACY_NO_CRASH_HANDLER ON CACHE BOOL "" FORCE)   # CrashReporter has that job
# Nothing that looks at the game itself, which an anti-cheat could take for an attack.
foreach(_off SAMPLING CONTEXT_SWITCH CALLSTACK FRAME_IMAGE CODE_TRANSFER VSYNC_CAPTURE SYSTEM_TRACING)
    set(TRACY_NO_${_off} ON CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(tracy
    GIT_REPOSITORY https://github.com/wolfpld/tracy.git
    GIT_TAG 460c346d4ffae20469ce628e102ba13aace947e7)  # v0.15.1, 3-clause BSD
FetchContent_MakeAvailable(tracy)
target_compile_definitions(TracyClient PUBLIC TRACY_DELAYED_INIT TRACY_MANUAL_LIFETIME)

add_library(srxr_profiler STATIC Profiler.cpp)
target_include_directories(srxr_profiler PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(srxr_profiler PUBLIC SRXR_TRACY)
target_compile_features(srxr_profiler PUBLIC cxx_std_17)
target_link_libraries(srxr_profiler PUBLIC Tracy::TracyClient)
set_target_properties(srxr_profiler TracyClient PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Inside the DLL, with its C++ runtime (src/varjo/CMakeLists.txt).
set_target_properties(srxr_profiler TracyClient PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
