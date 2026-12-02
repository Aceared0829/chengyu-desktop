cmake_minimum_required(VERSION 3.20)

# CLion loads one CMake root. The components stay independent projects and are
# only gathered here so one IDE session can index, build, and navigate all of them.
# scripts/build.sh continues to configure each component on its own.
project(chengyu-desktop LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

find_program(CHENGYU_CCACHE ccache)
if(CHENGYU_CCACHE)
    set(CMAKE_C_COMPILER_LAUNCHER "${CHENGYU_CCACHE}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CHENGYU_CCACHE}")
endif()

set(BUILD_TESTING OFF CACHE BOOL "The IDE tree skips tests; pass -DBUILD_TESTING=ON to enable them")
set(BUILD_DOC OFF CACHE BOOL "Skip handbook generation in the IDE tree")

add_subdirectory(src/compositor)
add_subdirectory(src/workspace)
add_subdirectory(src/desktop)
add_subdirectory(src/common/appearance)
add_subdirectory(src/settings)
