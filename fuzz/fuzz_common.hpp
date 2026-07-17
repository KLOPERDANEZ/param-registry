#ifndef PARAMREG_FUZZ_COMMON_HPP
#define PARAMREG_FUZZ_COMMON_HPP

// -----------------------------------------------------------------------------
// Shared standalone replay driver for the paramreg fuzz targets.
//
// Every fuzz_*.cpp defines
//     int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);
// and, when NOT built against libFuzzer (PARAMREG_FUZZ_LIBFUZZER undefined),
// pulls in PARAMREG_FUZZ_STANDALONE_MAIN from this header to get a portable
// main() that replays either the files named in argv or, if none are given,
// stdin. This lets the very same source file build and run under plain g++ for
// a CI smoke test even though no libFuzzer runtime is present.
//
// The driver never inspects the return value beyond forwarding it; the fuzz
// bodies always return 0 and swallow the parsers' own exceptions, so only a
// genuine crash / hang / sanitizer report constitutes a finding.
// -----------------------------------------------------------------------------

#if !defined(PARAMREG_FUZZ_LIBFUZZER)

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

// The fuzz target under test. Declared here so this header may be included
// before the target's own definition (include order is normalized by
// clang-format and must not matter).
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

namespace paramreg_fuzz {

inline int replay_bytes(const std::string& bytes) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) — the libFuzzer
    // entry point is fixed as (const uint8_t*, size_t); bytes are raw octets.
    return LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                  bytes.size());
}

inline int replay_stream(std::istream& in) {
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return replay_bytes(bytes);
}

inline int run(int argc, char** argv) {
    if (argc <= 1) {
        return replay_stream(std::cin);
    }
    int rc = 0;
    for (int i = 1; i < argc; ++i) {
        std::ifstream f(argv[i], std::ios::binary);
        if (!f) {
            std::fprintf(stderr, "fuzz replay: cannot open '%s'\n", argv[i]);
            rc = 1;
            continue;
        }
        (void)replay_stream(f);
    }
    return rc;
}

} // namespace paramreg_fuzz

#define PARAMREG_FUZZ_STANDALONE_MAIN          \
    int main(int argc, char** argv) {          \
        return paramreg_fuzz::run(argc, argv); \
    }

#else // PARAMREG_FUZZ_LIBFUZZER

// Under libFuzzer the runtime provides main(); expand to nothing.
#define PARAMREG_FUZZ_STANDALONE_MAIN

#endif // PARAMREG_FUZZ_LIBFUZZER

#endif // PARAMREG_FUZZ_COMMON_HPP
