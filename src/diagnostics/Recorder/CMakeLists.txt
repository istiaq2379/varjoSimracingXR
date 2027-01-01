# srxr_recorder: one sample a second of the run inside the game, the diagnostics CSV and the
# run health summary (M11; SR-07, SR-08, IF-09, UT-16). The layer links it, so it is apart
# from srxr_diagnostics, which also holds the log parser. Included by src/diagnostics and by
# src/varjo, whichever comes first.
add_library(srxr_recorder STATIC
    Recorder.cpp
    ../RunHealth/RunHealth.cpp
    ../memory/MemoryProbe.cpp)
target_include_directories(srxr_recorder PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../RunHealth"
    "${CMAKE_CURRENT_SOURCE_DIR}/../memory")
if(NOT TARGET srxr_counters)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../Counters" "${CMAKE_CURRENT_BINARY_DIR}/counters" EXCLUDE_FROM_ALL)
endif()
target_link_libraries(srxr_recorder PUBLIC srxr_counters)
target_compile_features(srxr_recorder PUBLIC cxx_std_17)
set_target_properties(srxr_recorder PROPERTIES POSITION_INDEPENDENT_CODE ON)
find_package(Threads REQUIRED)
target_link_libraries(srxr_recorder PUBLIC Threads::Threads)
# The commit a CI build was made from, for the CSV and the summary.
if(DEFINED ENV{GITHUB_SHA})
    string(SUBSTRING "$ENV{GITHUB_SHA}" 0 7 _srxr_commit)
    target_compile_definitions(srxr_recorder PRIVATE SRXR_COMMIT="${_srxr_commit}")
endif()
if(MSVC)
    target_compile_options(srxr_recorder PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(srxr_recorder PRIVATE -Wall -Wextra -Wpedantic)
endif()
