// -----------------------------------------------------------------------------
// fuzz_utf8.cpp — drive paramreg::detail::utf8_decode and the utf8<->wstring
// round-trip with arbitrary bytes.
//
// Two properties are exercised:
//   1. Decoding arbitrary bytes never crashes; malformed input throws
//      paramreg::ConversionError.
//   2. For any input that decodes cleanly, utf8_to_wstring / wstring_to_utf8
//      round-trip back to the SAME byte string (a decode/encode mismatch that
//      still "succeeds" would be a correctness bug worth catching in the replay
//      harness). We assert this only on the clean-decode path.
// -----------------------------------------------------------------------------

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>

#include "fuzz_common.hpp"
#include "paramreg/detail/utf8.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) — fixed fuzz ABI.
    const std::string s(reinterpret_cast<const char*>(data), size);

    // 1. Raw decode loop over the whole buffer.
    bool decoded_clean = true;
    try {
        std::size_t i = 0;
        while (i < s.size()) {
            volatile std::uint32_t cp = paramreg::detail::utf8_decode(s, i);
            (void)cp;
        }
    } catch (const paramreg::ConversionError&) {
        decoded_clean = false;
    }

    // 2. Round-trip only when the input is well-formed UTF-8.
    if (decoded_clean) {
        try {
            const std::wstring w = paramreg::detail::utf8_to_wstring(s);
            const std::string back = paramreg::detail::wstring_to_utf8(w);
            // Well-formed UTF-8 must survive a decode/encode round-trip exactly.
            assert(back == s);
            (void)back;
        } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
            // A clean forward decode that fails to round-trip via wstring would
            // be surprising, but is still not a crash; swallow it.
        }
    }

    return 0;
}

PARAMREG_FUZZ_STANDALONE_MAIN
