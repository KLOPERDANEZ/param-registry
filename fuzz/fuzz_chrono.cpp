// -----------------------------------------------------------------------------
// fuzz_chrono.cpp — drive Converter<std::chrono::duration>::from_string with
// arbitrary bytes. The chrono converter parses "<number><unit>" strings via
// std::strtold + a unit table; malformed input must throw
// paramreg::ConversionError, never crash.
//
// We target a couple of representative duration types (milliseconds, a
// floating-point seconds duration) so both the integral-rounding and the
// floating-rep code paths are exercised.
// -----------------------------------------------------------------------------

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

#include "fuzz_common.hpp"
#include "paramreg/ext/chrono.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) — fixed fuzz ABI.
    const std::string s(reinterpret_cast<const char*>(data), size);

    using ms = std::chrono::milliseconds;
    using fsec = std::chrono::duration<double>;

    try {
        volatile long long v = paramreg::Converter<ms>::from_string(s).count();
        (void)v;
    } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
        // Expected for malformed input.
    }

    try {
        volatile double v = paramreg::Converter<fsec>::from_string(s).count();
        (void)v;
    } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
        // Expected for malformed input.
    }

    return 0;
}

PARAMREG_FUZZ_STANDALONE_MAIN
