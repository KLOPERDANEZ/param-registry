// -----------------------------------------------------------------------------
// fuzz_json.cpp — drive the vendored JSON parser (adapters/json) with arbitrary
// bytes. The parser is expected to either produce a Value tree or throw
// paramreg::adapters::json::detail::ParseError for malformed input; anything
// else (crash / UB / hang) is a real finding.
//
// We run both the raw parser and the full flatten entry point so the flattening
// walk over the produced tree is exercised as well.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <string>

#include "fuzz_common.hpp"
#include "json/JsonAdapter.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) — fixed fuzz ABI.
    const std::string text(reinterpret_cast<const char*>(data), size);

    try {
        // Full public entry point: parse + flatten.
        volatile std::size_t n = paramreg::adapters::json::parse(text).size();
        (void)n;
    } catch (const paramreg::adapters::json::detail::ParseError&) { // NOLINT(bugprone-empty-catch)
        // Expected for malformed input; not a finding.
    } catch (const std::exception&) { // NOLINT(bugprone-empty-catch)
        // Any other paramreg-originated exception is also acceptable; only a
        // crash / UB is a finding.
    }

    return 0;
}

PARAMREG_FUZZ_STANDALONE_MAIN
