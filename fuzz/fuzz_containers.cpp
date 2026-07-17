// -----------------------------------------------------------------------------
// fuzz_containers.cpp — drive the ext/containers parse_sequence / parse_map
// helpers (and the container Converter specializations that back them) with
// arbitrary bytes. Element/key/value conversion recurses into the scalar
// Converters, so malformed pieces surface as paramreg::ConversionError; nothing
// should crash.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "fuzz_common.hpp"
#include "paramreg/ext/containers.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) — fixed fuzz ABI.
    const std::string s(reinterpret_cast<const char*>(data), size);

    // Sequence of ints (recurses into the int Converter).
    try {
        auto v = paramreg::parse_sequence<std::vector<int>>(s, ',');
        volatile std::size_t n = v.size();
        (void)n;
    } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
    }

    // Sequence of strings (no scalar parsing, exercises the split/trim path).
    try {
        auto v = paramreg::parse_sequence<std::vector<std::string>>(s, ',');
        volatile std::size_t n = v.size();
        (void)n;
    } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
    }

    // Map<string,int> via the explicit-delimiter helper.
    try {
        auto m = paramreg::parse_map<std::map<std::string, int>>(s, ',', '=');
        volatile std::size_t n = m.size();
        (void)n;
    } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
    }

    // And through the Converter specialization (uses ContainerFormat delimiters).
    try {
        auto m = paramreg::Converter<std::map<std::string, int>>::from_string(s);
        volatile std::size_t n = m.size();
        (void)n;
    } catch (const paramreg::ConversionError&) { // NOLINT(bugprone-empty-catch)
    }

    return 0;
}

PARAMREG_FUZZ_STANDALONE_MAIN
