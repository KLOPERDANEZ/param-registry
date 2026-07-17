// 05_custom_type.cpp
//
// Add a brand-new user-defined type by specializing paramreg::Converter<T>.
// The core library is never edited: declaring a Converter<Duration> in user
// code is enough to make declare<Duration>(...) and applyRaw work.
//
// Also shows a validator applied to the custom type.
//
// Build (CMake target: example_05_custom_type), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude examples/05_custom_type.cpp -o ex05
//   ./ex05

#include <iostream>
#include <paramreg/paramreg.hpp>
#include <string>

// A user-defined type: a duration in milliseconds, parsed from strings like
// "500ms", "2s", or a bare number (interpreted as milliseconds).
struct Duration {
    long ms = 0;
};

// Specialize the converter in the user's own translation unit. This is the
// entire extension point: from_string / to_string / equals.
template <>
struct paramreg::Converter<Duration> {
    static Duration from_string(const std::string& s) {
        const std::string t = s; // (trim omitted for brevity)
        if (t.size() >= 2 && t.compare(t.size() - 2, 2, "ms") == 0) {
            return Duration{Converter<long>::from_string(t.substr(0, t.size() - 2))};
        }
        if (t.size() >= 1 && t.back() == 's') {
            const long secs = Converter<long>::from_string(t.substr(0, t.size() - 1));
            return Duration{secs * 1000};
        }
        // Bare number => milliseconds. Converter<long> throws ConversionError
        // on a malformed value, which applyRaw records as an error.
        return Duration{Converter<long>::from_string(t)};
    }

    static std::string to_string(const Duration& d) {
        return Converter<long>::to_string(d.ms) + "ms";
    }

    static bool equals(const Duration& a, const Duration& b) { return a.ms == b.ms; }
};

namespace {
paramreg::RawUpdate one(const std::string& k, const std::string& v) {
    paramreg::RawUpdate u;
    u.full = false;
    u.values.emplace_back(k, v);
    return u;
}
} // namespace

int main() {
    paramreg::Registry reg;

    // Declare a parameter of the brand-new type, with a validator that caps the
    // timeout at 60 seconds. The default (5s) is used as-is.
    auto timeout = reg.declare<Duration>(
        "timeout", Duration{5000}, [](const Duration& d) { return d.ms > 0 && d.ms <= 60'000; });

    std::cout << "default timeout = " << paramreg::Converter<Duration>::to_string(timeout.get())
              << "\n";
    if (timeout.get().ms != 5000) return 1;

    // Update via a raw string: "2s" -> 2000ms.
    reg.applyRaw(one("timeout", "2s"));
    std::cout << "after '2s'      = " << paramreg::Converter<Duration>::to_string(timeout.get())
              << "\n";
    if (timeout.get().ms != 2000) return 1;

    // "750ms" -> 750ms.
    reg.applyRaw(one("timeout", "750ms"));
    if (timeout.get().ms != 750) return 1;

    // Validation failure: 120000ms exceeds the 60s cap. BestEffort keeps the
    // previous value and records an error.
    auto res = reg.applyRaw(one("timeout", "120s"));
    if (res.published) return 1;           // nothing published
    if (res.errors.empty()) return 1;      // an error was recorded
    if (timeout.get().ms != 750) return 1; // old value preserved
    std::cout << "rejected '120s': timeout still "
              << paramreg::Converter<Duration>::to_string(timeout.get())
              << " (error: " << res.errors.front().second << ")\n";

    // Conversion failure: a malformed string keeps the previous value too.
    auto res2 = reg.applyRaw(one("timeout", "abc"));
    if (res2.errors.empty()) return 1;
    if (timeout.get().ms != 750) return 1;

    std::cout << "05_custom_type: OK\n";
    return 0;
}
