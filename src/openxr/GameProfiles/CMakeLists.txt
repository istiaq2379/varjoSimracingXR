# srxr_gameprofiles: games.json, in which programs the layer works (M13; SR-09, IF-10, UT-17).
# The layer and the launcher link it. The project that adds it adds srxr_config first.
add_library(srxr_gameprofiles STATIC GameProfiles.cpp)
target_include_directories(srxr_gameprofiles PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(srxr_gameprofiles PUBLIC srxr_config)
target_compile_features(srxr_gameprofiles PUBLIC cxx_std_17)
set_target_properties(srxr_gameprofiles PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(srxr_gameprofiles PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(srxr_gameprofiles PRIVATE -Wall -Wextra -Wpedantic)
endif()
