cmake_minimum_required(VERSION 3.24)
project(LarpStoryProbe LANGUAGES C CXX)

set(shvi_revision "scripthook-vi-78032d49a1e67941f370962707bb324670f82ca1")
set(shvi_default "${CMAKE_CURRENT_SOURCE_DIR}/../external/${shvi_revision}")
set(SHVI_SOURCE_DIR "${shvi_default}" CACHE PATH "ScriptHook VI source directory")
if(NOT EXISTS "${SHVI_SOURCE_DIR}/sdk/include/shvi/shvi.h" OR
   NOT EXISTS "${SHVI_SOURCE_DIR}/samples/trainer/trainer.hpp")
    message(FATAL_ERROR "Set SHVI_SOURCE_DIR to the ScriptHook VI checkout containing the SDK and trainer sample.")
endif()

add_library(story_probe MODULE story_probe.cpp coop_input_bridge.cpp)
target_compile_features(story_probe PRIVATE cxx_std_17)
target_include_directories(story_probe PRIVATE
    "${SHVI_SOURCE_DIR}/sdk/include"
    "${SHVI_SOURCE_DIR}/samples/trainer")
target_link_libraries(story_probe PRIVATE user32)
set_target_properties(story_probe PROPERTIES SUFFIX ".asi")

option(LARP_BUILD_SHVI_CAMERA_CORE "Build ScriptHook VI with scoped co-op camera creation" OFF)
if(LARP_BUILD_SHVI_CAMERA_CORE)
    include(coop_camera_core.cmake)
endif()
