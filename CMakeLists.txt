# =============================================================================
# paramreg — modern, header-only C++17/20 typed runtime parameter registry.
#
# This root CMakeLists.txt exposes a header-only INTERFACE target and wires up
# the optional tests / benchmarks / examples / adapters trees that live on disk.
#
# Quick start (consumer):
#   find_package(paramreg CONFIG REQUIRED)
#   target_link_libraries(app PRIVATE paramreg::paramreg)
#
# Quick start (developer):
#   cmake -S . -B build -DPARAMREG_BUILD_TESTS=ON
#   cmake --build build -j
#   (cd build && ctest --output-on-failure)
# =============================================================================
cmake_minimum_required(VERSION 3.16)

# -----------------------------------------------------------------------------
# Single-source the version: read it from the top-level VERSION file so it lives
# in exactly one place (also consumed by packaging + the release workflow).
# file(STRINGS ... LIMIT_COUNT 1) keeps this CMake 3.16-compatible.
# -----------------------------------------------------------------------------
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PARAMREG_VERSION_RAW LIMIT_COUNT 1)
string(STRIP "${PARAMREG_VERSION_RAW}" PARAMREG_VERSION)
if(NOT PARAMREG_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR
        "VERSION file must contain a semantic version X.Y.Z (got '${PARAMREG_VERSION}').")
endif()

project(paramreg
    VERSION ${PARAMREG_VERSION}
    DESCRIPTION "Header-only C++17/20 typed, runtime-updatable parameter registry"
    HOMEPAGE_URL "https://github.com/KLOPERDANEZ/param-registry"
    LANGUAGES CXX)

# -----------------------------------------------------------------------------
# Detect whether we are the top-level project. Used ONLY to default the install
# rules ON when paramreg is built directly (not as a subproject via
# add_subdirectory / FetchContent). The dev-target options (tests / examples /
# adapters / benchmarks) are NOT coupled to this and stay OFF unless explicitly
# enabled, so a downstream add_subdirectory consumer never builds them.
# -----------------------------------------------------------------------------
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
    set(PARAMREG_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})
else()
    if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        set(PARAMREG_IS_TOP_LEVEL ON)
    else()
        set(PARAMREG_IS_TOP_LEVEL OFF)
    endif()
endif()

# -----------------------------------------------------------------------------
# C++ standard. Default 17; CI drives 17 and 20 via -DCMAKE_CXX_STANDARD=<n>.
# We only set the project-wide default when the user has not requested one, so
# `-DCMAKE_CXX_STANDARD=20` on the command line always wins.
# -----------------------------------------------------------------------------
if(NOT DEFINED CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# -----------------------------------------------------------------------------
# Options. The dev-target options are OFF by default and must be enabled
# explicitly (e.g. -DPARAMREG_BUILD_TESTS=ON), even at the top level. Only
# PARAMREG_INSTALL defaults to ON when paramreg is the top-level project.
# -----------------------------------------------------------------------------
option(PARAMREG_BUILD_TESTS      "Build paramreg tests"      OFF)
option(PARAMREG_BUILD_BENCHMARKS "Build paramreg benchmarks" OFF)
option(PARAMREG_BUILD_EXAMPLES   "Build paramreg examples"   OFF)
option(PARAMREG_BUILD_ADAPTERS   "Build paramreg adapters"   OFF)
option(PARAMREG_INSTALL          "Generate paramreg install + package config" ${PARAMREG_IS_TOP_LEVEL})
option(PARAMREG_WERROR           "Treat warnings as errors for paramreg dev targets" OFF)
option(PARAMREG_BUILD_FUZZERS    "Build paramreg fuzz targets" OFF)
option(PARAMREG_COVERAGE         "Instrument paramreg DEV targets for coverage (gcov/llvm-cov)" OFF)

# PARAMREG_SANITIZER selects a runtime sanitizer for the DEV tree only:
#   ""(none, default) | address | undefined | thread  (thread drives test_stress).
set(PARAMREG_SANITIZER "" CACHE STRING
    "Sanitizer for paramreg DEV targets: ''(none)|address|undefined|thread")
set_property(CACHE PARAMREG_SANITIZER PROPERTY STRINGS "" address undefined thread)
if(PARAMREG_SANITIZER AND NOT PARAMREG_SANITIZER MATCHES "^(address|undefined|thread)$")
    message(FATAL_ERROR
        "PARAMREG_SANITIZER must be one of '', 'address', 'undefined', 'thread' "
        "(got '${PARAMREG_SANITIZER}').")
endif()

# -----------------------------------------------------------------------------
# The header-only INTERFACE library target.
# -----------------------------------------------------------------------------
add_library(paramreg INTERFACE)
add_library(paramreg::paramreg ALIAS paramreg)

target_include_directories(paramreg INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>")

# The library needs at minimum C++17.
target_compile_features(paramreg INTERFACE cxx_std_17)

# The registry uses std::thread / atomics; consumers must link a threads impl.
find_package(Threads REQUIRED)
target_link_libraries(paramreg INTERFACE Threads::Threads)

# -----------------------------------------------------------------------------
# The bundled in-memory provider ships alongside the core under providers/.
# It is header-only too; expose it as an OPTIONAL companion INTERFACE target so
# tests/examples/adapters can pull in <inmemory/InMemoryProvider.hpp> cleanly.
# It is installed alongside the core headers as well.
# -----------------------------------------------------------------------------
add_library(paramreg_providers INTERFACE)
add_library(paramreg::providers ALIAS paramreg_providers)
target_link_libraries(paramreg_providers INTERFACE paramreg)
target_include_directories(paramreg_providers INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/providers>"
    "$<INSTALL_INTERFACE:include/paramreg_providers>")

# -----------------------------------------------------------------------------
# Internal-only warning surface for the DEV targets (tests / examples /
# adapters / benchmarks). This is a separate INTERFACE target that is
# deliberately NOT part of the public paramreg interface, so downstream
# consumers of paramreg::paramreg never inherit -Wall/-Werror/etc.
#
# -Werror (GNU/Clang) or /WX (MSVC) is only added when PARAMREG_WERROR=ON,
# which CI turns on. Local dev builds get the warnings but stay non-fatal.
# -----------------------------------------------------------------------------
add_library(paramreg_dev_warnings INTERFACE)
add_library(paramreg::dev_warnings ALIAS paramreg_dev_warnings)

if(MSVC)
    target_compile_options(paramreg_dev_warnings INTERFACE
        /W4
        /permissive-
        # Treat source AND execution charset as UTF-8 so wide/narrow string
        # literals (e.g. L"wé中" in the tests) encode correctly; without this
        # MSVC reads the UTF-8 sources in the system code page.
        /utf-8
        $<$<BOOL:${PARAMREG_WERROR}>:/WX>)
    # Dev/test code uses std::getenv etc.; silence MSVC's non-standard "unsafe"
    # deprecation (C4996) for the dev targets only, never the public interface.
    target_compile_definitions(paramreg_dev_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(paramreg_dev_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        # Clang's -Wconversion implies -Wsign-conversion but GCC's does not; turn
        # it off so the warning set is equivalent across compilers (matches the
        # documented "-Wconversion" GCC semantics) and -Werror stays portable.
        -Wno-sign-conversion
        -Wshadow
        $<$<BOOL:${PARAMREG_WERROR}>:-Werror>)
endif()

# -----------------------------------------------------------------------------
# Sanitizer / coverage instrumentation for the DEV targets only. These flags
# reach both compile and link (INTERFACE link options propagate to every dev
# target that links paramreg::dev_warnings) and NEVER touch the public paramreg
# interface. GNU/Clang only; requesting them under MSVC is a no-op warning.
# -----------------------------------------------------------------------------
if(NOT MSVC)
    if(PARAMREG_SANITIZER)
        target_compile_options(paramreg_dev_warnings INTERFACE
            -fsanitize=${PARAMREG_SANITIZER} -fno-omit-frame-pointer -g)
        target_link_options(paramreg_dev_warnings INTERFACE
            -fsanitize=${PARAMREG_SANITIZER})
    endif()
    if(PARAMREG_COVERAGE)
        target_compile_options(paramreg_dev_warnings INTERFACE --coverage -O0 -g)
        target_link_options(paramreg_dev_warnings INTERFACE --coverage)
    endif()
elseif(PARAMREG_SANITIZER OR PARAMREG_COVERAGE)
    message(WARNING "PARAMREG_SANITIZER / PARAMREG_COVERAGE are ignored under MSVC.")
endif()

# =============================================================================
# Developer targets. Each builds only when its PARAMREG_BUILD_* option is ON;
# none is coupled to top-level detection, so downstream consumers never build
# them accidentally.
# =============================================================================

# --- Tests -------------------------------------------------------------------
if(PARAMREG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# --- Examples ----------------------------------------------------------------
if(PARAMREG_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# --- Adapters ----------------------------------------------------------------
if(PARAMREG_BUILD_ADAPTERS)
    add_subdirectory(adapters)
endif()

# --- Benchmarks --------------------------------------------------------------
if(PARAMREG_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# --- Fuzzers -----------------------------------------------------------------
# Under Clang with -fsanitize=fuzzer these are real libFuzzer binaries;
# otherwise they build as standalone corpus-replay binaries (smoke-testable
# under any compiler). fuzz/CMakeLists.txt wires its own include dirs.
if(PARAMREG_BUILD_FUZZERS)
    add_subdirectory(fuzz)
endif()

# --- Optional: local API docs target (Doxygen) -------------------------------
# OFF by default; only wires a `docs` target when enabled AND Doxygen is found.
# Never required to build/consume the library. CI publishes the same docs via
# .github/workflows/docs.yml (using the repo-root Doxyfile directly).
option(PARAMREG_BUILD_DOCS "Add a Doxygen `docs` target (requires Doxygen)" OFF)
if(PARAMREG_BUILD_DOCS)
    find_package(Doxygen)
    if(DOXYGEN_FOUND)
        add_custom_target(docs
            COMMAND ${DOXYGEN_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            COMMENT "Generating API documentation with Doxygen"
            VERBATIM)
    else()
        message(WARNING "PARAMREG_BUILD_DOCS=ON but Doxygen was not found; `docs` target skipped.")
    endif()
endif()

# =============================================================================
# Install + packaging. Only when PARAMREG_INSTALL is ON (default: top-level).
# =============================================================================
if(PARAMREG_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    # --- Install the header trees --------------------------------------------
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/paramreg"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            FILES_MATCHING PATTERN "*.hpp")

    # Bundled provider headers land under include/paramreg_providers/ to match
    # the INSTALL_INTERFACE include dir declared on paramreg::providers.
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/providers/"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/paramreg_providers"
            FILES_MATCHING PATTERN "*.hpp")

    # --- Export the targets ---------------------------------------------------
    install(TARGETS paramreg paramreg_providers
            EXPORT paramregTargets)

    install(EXPORT paramregTargets
            FILE paramregTargets.cmake
            NAMESPACE paramreg::
            DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/paramreg")

    # --- Generate the package config files ------------------------------------
    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/paramregConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/paramregConfig.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/paramreg")

    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/paramregConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
        ARCH_INDEPENDENT)

    install(FILES
            "${CMAKE_CURRENT_BINARY_DIR}/paramregConfig.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/paramregConfigVersion.cmake"
            DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/paramreg")

    # --- pkg-config (non-CMake consumers) ------------------------------------
    # Header-only but needs a threads impl; the generated .pc carries the include
    # dir + -pthread so `pkg-config --cflags --libs paramreg` yields a working
    # command line.
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/paramreg.pc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/paramreg.pc"
        @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/paramreg.pc"
            DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
endif()
