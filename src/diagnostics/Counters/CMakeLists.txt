# srxr_counters: counters and time stamps in fixed memory (SR-15, IF-09, UT-32). Included by
# ../Recorder and ../CrashReporter, whichever comes first.
add_library(srxr_counters STATIC Counters.cpp)
target_include_directories(srxr_counters PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(srxr_counters PUBLIC cxx_std_17)
set_target_properties(srxr_counters PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(srxr_counters PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(srxr_counters PRIVATE -Wall -Wextra -Wpedantic)
endif()
