# =============================================================================
# fuzz/ — libFuzzer targets for the paramreg parsers, with a portable fallback.
#
# Enabled by the root option PARAMREG_BUILD_FUZZERS (OFF by default). When the
# active compiler is Clang AND -fsanitize=fuzzer links, we build real coverage-
# guided fuzzers (PARAMREG_FUZZ_LIBFUZZER defined, libFuzzer supplies main()).
# Otherwise — e.g. under the repo's g++ 13.3 — we build STANDALONE replay
# binaries from the exact same sources: each gets a main() (from fuzz_common.hpp)
# that replays the files named on the command line (or stdin). CI runs those on
# the seed corpora as a cheap smoke test that the harness compiles and the
# parsers survive the seeds.
#
# Every target links paramreg (core) + paramreg_providers (for the providers/
# include root that exposes <json/JsonAdapter.hpp>) and the internal dev warning
# surface. The adapters/ tree is added as an include dir so <json/JsonAdapter.hpp>
# resolves.
# =============================================================================

# --- Detect a usable libFuzzer ------------------------------------------------
set(PARAMREG_FUZZ_HAVE_LIBFUZZER OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    include(CheckCXXSourceCompiles)
    set(_paramreg_fuzz_save_flags "${CMAKE_REQUIRED_FLAGS}")
    set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -fsanitize=fuzzer")
    check_cxx_source_compiles(
        "#include <cstdint>\n#include <cstddef>\nextern \"C\" int LLVMFuzzerTestOneInput(const uint8_t*, size_t){return 0;}\n"
        PARAMREG_FUZZ_LIBFUZZER_LINKS)
    set(CMAKE_REQUIRED_FLAGS "${_paramreg_fuzz_save_flags}")
    if(PARAMREG_FUZZ_LIBFUZZER_LINKS)
        set(PARAMREG_FUZZ_HAVE_LIBFUZZER ON)
    endif()
endif()

set(PARAMREG_FUZZ_TARGETS json utf8 chrono containers)

# The adapters tree is not on any target's include path by default; the JSON
# fuzzer needs <json/JsonAdapter.hpp> from there.
set(PARAMREG_FUZZ_ADAPTERS_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../adapters")

foreach(_t IN LISTS PARAMREG_FUZZ_TARGETS)
    set(_exe paramreg_fuzz_${_t})
    add_executable(${_exe} fuzz_${_t}.cpp)
    target_link_libraries(${_exe} PRIVATE
        paramreg::paramreg
        paramreg::providers
        paramreg::dev_warnings)
    target_include_directories(${_exe} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PARAMREG_FUZZ_ADAPTERS_INCLUDE}")

    if(PARAMREG_FUZZ_HAVE_LIBFUZZER)
        target_compile_definitions(${_exe} PRIVATE PARAMREG_FUZZ_LIBFUZZER)
        target_compile_options(${_exe} PRIVATE -fsanitize=fuzzer,address -g)
        target_link_options(${_exe} PRIVATE -fsanitize=fuzzer,address)
    endif()
endforeach()

# --- Smoke test: replay the seed corpus under the standalone binaries ---------
# Only meaningful for the standalone build (libFuzzer binaries take a corpus DIR
# and run a campaign; we don't want that inside ctest). Registered so a plain
# `ctest` after -DPARAMREG_BUILD_FUZZERS=ON exercises the harness on the seeds.
if(NOT PARAMREG_FUZZ_HAVE_LIBFUZZER AND PARAMREG_BUILD_TESTS)
    foreach(_t IN LISTS PARAMREG_FUZZ_TARGETS)
        file(GLOB _seeds "${CMAKE_CURRENT_SOURCE_DIR}/corpus/${_t}/*")
        add_test(NAME fuzz_smoke_${_t}
                 COMMAND paramreg_fuzz_${_t} ${_seeds})
    endforeach()
endif()
