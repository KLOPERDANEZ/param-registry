# =============================================================================
# Standalone consumer of paramreg via CMake FetchContent.
#
# This is an INDEPENDENT project: it is NOT part of the paramreg build. It shows
# how a downstream user pulls paramreg in by source and links the exported
# target `paramreg::paramreg` (plus the bundled `paramreg::providers`).
#
# By default it pulls paramreg from this repository's source tree (two levels
# up) so the example works out of the box in this repo and in CI. To consume a
# tagged release from GitHub instead, set PARAMREG_FROM_GIT=ON.
#
# Build:
#   cmake -S . -B build
#   cmake --build build
#   ./build/fetchcontent_consumer      # prints "... PASS"
#
# Point it at a different local checkout:
#   cmake -S . -B build -DPARAMREG_SOURCE_DIR=/path/to/param-registry
# =============================================================================
cmake_minimum_required(VERSION 3.16)
project(paramreg_fetchcontent_consumer CXX)

set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

option(PARAMREG_FROM_GIT "Fetch paramreg from its git repository instead of a local source dir" OFF)

# Default local source: <repo-root> = this file's dir + ../..
get_filename_component(_default_src "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(PARAMREG_SOURCE_DIR "${_default_src}" CACHE PATH "Local paramreg source tree to consume")

if(PARAMREG_FROM_GIT)
    FetchContent_Declare(
        paramreg
        GIT_REPOSITORY https://github.com/KLOPERDANEZ/param-registry.git
        GIT_TAG        v1.0.0)
else()
    # Consume the checkout in this repository directly.
    FetchContent_Declare(
        paramreg
        SOURCE_DIR "${PARAMREG_SOURCE_DIR}")
endif()

FetchContent_MakeAvailable(paramreg)

add_executable(fetchcontent_consumer main.cpp)
target_link_libraries(fetchcontent_consumer PRIVATE paramreg::paramreg paramreg::providers)

enable_testing()
add_test(NAME fetchcontent_consumer COMMAND fetchcontent_consumer)
