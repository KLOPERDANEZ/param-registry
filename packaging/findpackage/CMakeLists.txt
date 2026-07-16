# =============================================================================
# Standalone consumer of an INSTALLED paramreg via find_package(CONFIG).
#
# This is an INDEPENDENT project: it is NOT part of the paramreg build. Unlike
# the FetchContent consumer (which rebuilds paramreg from source), this project
# consumes a previously *installed* package via
# `find_package(paramreg CONFIG REQUIRED)`, so it actually exercises the
# generated paramregConfig.cmake / paramregTargets.cmake and the
# INSTALL_INTERFACE include dirs.
#
# Build against a staged install prefix:
#   cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/staged
#   cmake --build build
#   ctest --test-dir build --output-on-failure
# =============================================================================
cmake_minimum_required(VERSION 3.16)
project(paramreg_findpackage_consumer CXX)

set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# CONFIG mode: resolve the installed paramregConfig.cmake from CMAKE_PREFIX_PATH.
find_package(paramreg CONFIG REQUIRED)

add_executable(findpackage_consumer main.cpp)
target_link_libraries(findpackage_consumer PRIVATE
    paramreg::paramreg paramreg::providers)

enable_testing()
add_test(NAME findpackage_consumer COMMAND findpackage_consumer)
