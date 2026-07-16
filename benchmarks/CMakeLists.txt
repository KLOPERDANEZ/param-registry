# -----------------------------------------------------------------------------
# benchmarks/CMakeLists.txt
#
# Builds the paramreg micro-benchmarks. NO required external dependency: timing
# uses std::chrono and allocations are counted via replaced global
# operator new/delete.
#
# Options:
#   PARAMREG_BENCH_STD           C++ standard to build (17 or 20). Default 17.
#   PARAMREG_BENCH_USE_GBENCH    Optionally link google benchmark if found.
#                                Default OFF (the built-in std::chrono timer is
#                                always used regardless; this only pulls the lib
#                                in when a user wants it available).
#
# Usable standalone:
#   cmake -S benchmarks -B build/bench -DPARAMREG_BENCH_STD=20
#   cmake --build build/bench
#   ./build/bench/bench_paramreg
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.16)
project(paramreg_benchmarks CXX)

# Default C++ standard for the benchmark. When this directory is built as part
# of the parent paramreg project (add_subdirectory), inherit CMAKE_CXX_STANDARD
# so a top-level `-DCMAKE_CXX_STANDARD=20` actually compiles the benchmark as
# C++20. Standalone (no inherited standard), fall back to 17. An explicit
# -DPARAMREG_BENCH_STD=<n> always wins.
if(DEFINED CMAKE_CXX_STANDARD AND CMAKE_CXX_STANDARD)
    set(_paramreg_bench_default_std "${CMAKE_CXX_STANDARD}")
else()
    set(_paramreg_bench_default_std "17")
endif()
set(PARAMREG_BENCH_STD "${_paramreg_bench_default_std}"
    CACHE STRING "C++ standard for benchmarks (17 or 20)")
option(PARAMREG_BENCH_USE_GBENCH "Link google benchmark if available (optional)" OFF)

# Locate the repo root (this file lives in <root>/benchmarks).
get_filename_component(PARAMREG_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

add_executable(bench_paramreg bench_paramreg.cpp)

target_include_directories(bench_paramreg PRIVATE
    "${PARAMREG_ROOT}/include"
    "${PARAMREG_ROOT}/providers"
    "${CMAKE_CURRENT_SOURCE_DIR}")

set_target_properties(bench_paramreg PROPERTIES
    CXX_STANDARD ${PARAMREG_BENCH_STD}
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release")
endif()

target_compile_options(bench_paramreg PRIVATE -O2)

# Warning policy is centralized in the parent project's paramreg::dev_warnings
# INTERFACE target. It only exists when this tree is built via the top-level
# add_subdirectory(benchmarks); a standalone `cmake -S benchmarks` build skips it.
if(TARGET paramreg::dev_warnings)
    target_link_libraries(bench_paramreg PRIVATE paramreg::dev_warnings)
endif()

find_package(Threads REQUIRED)
target_link_libraries(bench_paramreg PRIVATE Threads::Threads)

# Optional google benchmark support. The default built-in timer is always
# available; this block only activates when the user opts in AND the package is
# installed. The benchmark source itself does not require it.
if(PARAMREG_BENCH_USE_GBENCH)
    find_package(benchmark QUIET)
    if(benchmark_FOUND)
        target_compile_definitions(bench_paramreg PRIVATE PARAMREG_HAVE_GBENCH=1)
        target_link_libraries(bench_paramreg PRIVATE benchmark::benchmark)
        message(STATUS "paramreg benchmarks: google benchmark ENABLED")
    else()
        message(WARNING "PARAMREG_BENCH_USE_GBENCH=ON but google benchmark not found; "
                        "falling back to the built-in std::chrono timer.")
    endif()
endif()
