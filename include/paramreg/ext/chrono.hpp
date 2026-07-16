#ifndef PARAMREG_EXT_CHRONO_HPP
#define PARAMREG_EXT_CHRONO_HPP

// =====================================================================
// paramreg/ext/chrono.hpp — OPT-IN Converter support for std::chrono
// durations.
//
// This header is NOT pulled in by <paramreg/paramreg.hpp>; include it
// explicitly when you want to declare duration-typed parameters:
//
//     #include <paramreg/paramreg.hpp>
//     #include <paramreg/ext/chrono.hpp>
//     using namespace std::chrono_literals;
//
//     auto timeout = reg.declare<std::chrono::milliseconds>("net.timeout", 500ms);
//     reg.applyRaw({{{"net.timeout", "2s"}}, false});   // -> 2000ms
//
// It adds a Converter<std::chrono::duration<Rep, Period>> specialization, so
// EVERY duration type (milliseconds, seconds, custom duration<...>) is
// supported at once — the core is never touched.
//
// Accepted input forms (case-insensitive units, optional surrounding space):
//   "300ms" "2s" "1.5s" "500us" "10ns" "5min" "2h" "1d" "-250ms"
//   a bare number ("300") is interpreted in the TARGET duration's own units.
// Units: ns | us/µs | ms | s/sec | m/min | h/hr | d/day  (+ long spellings).
//
// Note: converting to an integral-rep duration whose unit is coarser than the
// input rounds to the nearest tick (e.g. "1500us" -> milliseconds == 2ms).
// =====================================================================

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ratio>
#include <string>

#include "../error.hpp"
#include "../traits/converter.hpp"

namespace paramreg {
namespace detail {

// Factor that converts one unit of the named suffix into seconds. Throws
// ConversionError for an unknown unit. `micro` variants accept the ASCII "us"
// as well as the UTF-8 micro sign (U+00B5, "µ") and Greek mu (U+03BC, "μ").
inline long double chrono_unit_to_seconds(const std::string& raw_suffix) {
    // Recognise the multi-byte micro spellings before lowercasing.
    if (raw_suffix == "\xC2\xB5s" || raw_suffix == "\xCE\xBCs") return 1e-6L;

    const std::string u = to_lower(raw_suffix);
    if (u == "ns" || u == "nsec" || u == "nanosecond" || u == "nanoseconds") return 1e-9L;
    if (u == "us" || u == "usec" || u == "microsecond" || u == "microseconds") return 1e-6L;
    if (u == "ms" || u == "msec" || u == "millisecond" || u == "milliseconds") return 1e-3L;
    if (u == "s" || u == "sec" || u == "secs" || u == "second" || u == "seconds") return 1.0L;
    if (u == "m" || u == "min" || u == "mins" || u == "minute" || u == "minutes") return 60.0L;
    if (u == "h" || u == "hr" || u == "hrs" || u == "hour" || u == "hours") return 3600.0L;
    if (u == "d" || u == "day" || u == "days") return 86400.0L;
    throw ConversionError("chrono: unknown time unit: '" + raw_suffix + "'");
}

} // namespace detail

// -------------------- std::chrono::duration<Rep, Period> --------------------
template <class Rep, class Period>
struct Converter<std::chrono::duration<Rep, Period>> {
    using Duration = std::chrono::duration<Rep, Period>;

    static Duration from_string(const std::string& utf8) {
        const std::string t = detail::trim(utf8);
        if (t.empty()) throw ConversionError("chrono: empty string");

        errno = 0;
        char* end = nullptr;
        const long double value = std::strtold(t.c_str(), &end);
        if (end == t.c_str()) {
            throw ConversionError("chrono: not a number: '" + utf8 + "'");
        }
        if (errno == ERANGE) {
            throw ConversionError("chrono: value out of range: '" + utf8 + "'");
        }

        const std::string suffix = detail::trim(std::string(end));

        long double ticks;
        if (suffix.empty()) {
            // Bare number: already in the target duration's own units.
            ticks = value;
        } else {
            // Convert value*unit into seconds, then into target ticks.
            const long double seconds = value * detail::chrono_unit_to_seconds(suffix);
            ticks = seconds * static_cast<long double>(Period::den) /
                    static_cast<long double>(Period::num);
        }

        if constexpr (std::is_integral_v<Rep>) {
            return Duration(static_cast<Rep>(std::llroundl(ticks)));
        } else {
            return Duration(static_cast<Rep>(ticks));
        }
    }

    static std::string to_string(const Duration& v) {
        // Emit "<count><unit>" when the period is a well-known time ratio so the
        // output is human-readable; otherwise emit the bare count (which
        // from_string reads back in the target's own units, so it round-trips).
        const std::string count = count_to_string(v.count());
        if constexpr (std::ratio_equal_v<Period, std::nano>)
            return count + "ns";
        else if constexpr (std::ratio_equal_v<Period, std::micro>)
            return count + "us";
        else if constexpr (std::ratio_equal_v<Period, std::milli>)
            return count + "ms";
        else if constexpr (std::ratio_equal_v<Period, std::ratio<1>>)
            return count + "s";
        else if constexpr (std::ratio_equal_v<Period, std::ratio<60>>)
            return count + "min";
        else if constexpr (std::ratio_equal_v<Period, std::ratio<3600>>)
            return count + "h";
        else if constexpr (std::ratio_equal_v<Period, std::ratio<86400>>)
            return count + "d";
        else
            return count;
    }

    static bool equals(const Duration& a, const Duration& b) { return a == b; }

private:
    template <class R>
    static std::string count_to_string(const R& c) {
        if constexpr (std::is_integral_v<R>) {
            return std::to_string(c);
        } else {
            return std::to_string(static_cast<long double>(c));
        }
    }
};

} // namespace paramreg

#endif // PARAMREG_EXT_CHRONO_HPP
