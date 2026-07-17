#ifndef PARAMREG_TRAITS_CONVERTER_HPP
#define PARAMREG_TRAITS_CONVERTER_HPP

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>
#include <type_traits>
#include <unordered_map>

#include "../detail/utf8.hpp"
#include "../error.hpp"
#include "../update.hpp"

namespace paramreg {

// Converter<T> primary template.
//
// Intentionally left undefined: instantiating Converter<T> for a type
// without a specialization yields a clear "incomplete type" compile error,
// pointing the user at the missing extension point.
//
// A Converter<T> specialization must provide:
//     static T           from_string(const std::string& utf8);  // throws ConversionError
//     static std::string to_string(const T&);
//     static bool        equals(const T& a, const T& b);
//
// Users extend supported types by specializing paramreg::Converter<MyType>
// in their own translation units.
template <class T, class Enable = void>
struct Converter;

namespace detail {

inline std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string trim(const std::string& s) {
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// Parse a signed integer with range checking into the target type.
template <class T>
T parse_signed(const std::string& s) {
    const std::string t = trim(s);
    if (t.empty()) throw ConversionError("integer: empty string");
    errno = 0;
    char* end = nullptr;
    const long long v = std::strtoll(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0') {
        throw ConversionError("integer: not a valid number: '" + s + "'");
    }
    if (errno == ERANGE) throw ConversionError("integer: out of range: '" + s + "'");
    if (v < static_cast<long long>(std::numeric_limits<T>::min()) ||
        v > static_cast<long long>(std::numeric_limits<T>::max())) {
        throw ConversionError("integer: out of range for target type: '" + s + "'");
    }
    return static_cast<T>(v);
}

// Parse an unsigned integer with range checking into the target type.
template <class T>
T parse_unsigned(const std::string& s) {
    const std::string t = trim(s);
    if (t.empty()) throw ConversionError("unsigned: empty string");
    // Reject explicit negatives (strtoull would wrap them).
    if (t[0] == '-') throw ConversionError("unsigned: negative value: '" + s + "'");
    errno = 0;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0') {
        throw ConversionError("unsigned: not a valid number: '" + s + "'");
    }
    if (errno == ERANGE) throw ConversionError("unsigned: out of range: '" + s + "'");
    if (v > static_cast<unsigned long long>(std::numeric_limits<T>::max())) {
        throw ConversionError("unsigned: out of range for target type: '" + s + "'");
    }
    return static_cast<T>(v);
}

} // namespace detail

// -------------------- bool --------------------
template <>
struct Converter<bool> {
    static bool from_string(const std::string& utf8) {
        const std::string v = detail::to_lower(detail::trim(utf8));
        if (v == "true" || v == "1" || v == "yes" || v == "on") return true;
        if (v == "false" || v == "0" || v == "no" || v == "off") return false;
        throw ConversionError("bool: cannot parse '" + utf8 + "'");
    }
    static std::string to_string(const bool& v) { return v ? "true" : "false"; }
    static bool equals(const bool& a, const bool& b) { return a == b; }
};

// -------------------- signed integers --------------------
#define PARAMREG_DEFINE_SIGNED_CONVERTER(TYPE)             \
    template <>                                            \
    struct Converter<TYPE> {                               \
        static TYPE from_string(const std::string& utf8) { \
            return detail::parse_signed<TYPE>(utf8);       \
        }                                                  \
        static std::string to_string(const TYPE& v) {      \
            return std::to_string(v);                      \
        }                                                  \
        static bool equals(const TYPE& a, const TYPE& b) { \
            return a == b;                                 \
        }                                                  \
    }

PARAMREG_DEFINE_SIGNED_CONVERTER(short);
PARAMREG_DEFINE_SIGNED_CONVERTER(int);
PARAMREG_DEFINE_SIGNED_CONVERTER(long);
PARAMREG_DEFINE_SIGNED_CONVERTER(long long);
#undef PARAMREG_DEFINE_SIGNED_CONVERTER

// -------------------- unsigned integers --------------------
#define PARAMREG_DEFINE_UNSIGNED_CONVERTER(TYPE)           \
    template <>                                            \
    struct Converter<TYPE> {                               \
        static TYPE from_string(const std::string& utf8) { \
            return detail::parse_unsigned<TYPE>(utf8);     \
        }                                                  \
        static std::string to_string(const TYPE& v) {      \
            return std::to_string(v);                      \
        }                                                  \
        static bool equals(const TYPE& a, const TYPE& b) { \
            return a == b;                                 \
        }                                                  \
    }

PARAMREG_DEFINE_UNSIGNED_CONVERTER(unsigned short);
PARAMREG_DEFINE_UNSIGNED_CONVERTER(unsigned int);
PARAMREG_DEFINE_UNSIGNED_CONVERTER(unsigned long);
PARAMREG_DEFINE_UNSIGNED_CONVERTER(unsigned long long);
#undef PARAMREG_DEFINE_UNSIGNED_CONVERTER

// -------------------- double / float --------------------
template <>
struct Converter<double> {
    static double from_string(const std::string& utf8) {
        const std::string t = detail::trim(utf8);
        if (t.empty()) throw ConversionError("double: empty string");
        errno = 0;
        char* end = nullptr;
        const double v = std::strtod(t.c_str(), &end);
        if (end == t.c_str() || *end != '\0') {
            throw ConversionError("double: not a valid number: '" + utf8 + "'");
        }
        if (errno == ERANGE) throw ConversionError("double: out of range: '" + utf8 + "'");
        return v;
    }
    static std::string to_string(const double& v) { return std::to_string(v); }
    static bool equals(const double& a, const double& b) { return a == b; }
};

template <>
struct Converter<float> {
    static float from_string(const std::string& utf8) {
        const double d = Converter<double>::from_string(utf8);
        return static_cast<float>(d);
    }
    static std::string to_string(const float& v) { return std::to_string(v); }
    static bool equals(const float& a, const float& b) { return a == b; }
};

// -------------------- std::string --------------------
template <>
struct Converter<std::string> {
    static std::string from_string(const std::string& utf8) { return utf8; }
    static std::string to_string(const std::string& v) { return v; }
    static bool equals(const std::string& a, const std::string& b) { return a == b; }
};

// -------------------- std::wstring (UTF-8 <-> wide) --------------------
template <>
struct Converter<std::wstring> {
    static std::wstring from_string(const std::string& utf8) {
        return detail::utf8_to_wstring(utf8);
    }
    static std::string to_string(const std::wstring& v) { return detail::wstring_to_utf8(v); }
    static bool equals(const std::wstring& a, const std::wstring& b) { return a == b; }
};

// -------------------- enum (generic, via underlying integer) --------------------
// Converts through the underlying integer by default. For name<->value mapping,
// register via EnumNames<E> (below), which the enum converter consults first.
template <class E>
struct EnumNames {
    // Populate per-enum to enable name-based conversion; empty by default, so
    // conversion falls back to the underlying integer.
    static std::map<std::string, E>& value_by_name() {
        static std::map<std::string, E> m;
        return m;
    }
    static std::map<E, std::string>& name_by_value() {
        static std::map<E, std::string> m;
        return m;
    }
    // Register a bidirectional name<->value pair. Not thread-safe; call during
    // program init before the enum is used with the registry.
    static void register_name(const std::string& name, E value) {
        value_by_name()[name] = value;
        name_by_value()[value] = name;
    }
};

template <class T>
struct Converter<T, std::enable_if_t<std::is_enum_v<T>>> {
    using U = std::underlying_type_t<T>;

    static T from_string(const std::string& utf8) {
        auto& by_name = EnumNames<T>::value_by_name();
        if (!by_name.empty()) {
            const auto it = by_name.find(detail::trim(utf8));
            if (it != by_name.end()) return it->second;
            // Fall through to numeric parse to remain permissive.
        }
        if constexpr (std::is_signed_v<U>) {
            return static_cast<T>(detail::parse_signed<long long>(utf8));
        } else {
            return static_cast<T>(detail::parse_unsigned<unsigned long long>(utf8));
        }
    }

    static std::string to_string(const T& v) {
        auto& by_value = EnumNames<T>::name_by_value();
        if (!by_value.empty()) {
            const auto it = by_value.find(v);
            if (it != by_value.end()) return it->second;
        }
        return std::to_string(static_cast<long long>(static_cast<U>(v)));
    }

    static bool equals(const T& a, const T& b) { return a == b; }
};

// Inclusive [lo,hi] range validator. Records nothing by itself; use
// rangeOptions() to also capture bound strings into ParamOptions.
template <class T>
inline Validator<T> range(T lo, T hi) {
    return [lo, hi](const T& v) { return !(v < lo) && !(v > hi); };
}

// Convenience: build a ParamOptions<T> whose validator is range(lo,hi) and
// whose min_str/max_str/has_min/has_max are filled from Converter<T>::to_string.
template <class T>
inline ParamOptions<T> rangeOptions(T lo, T hi) {
    ParamOptions<T> o;
    o.validator = range<T>(lo, hi);
    o.has_min = true;
    o.has_max = true;
    o.min_str = Converter<T>::to_string(lo);
    o.max_str = Converter<T>::to_string(hi);
    return o;
}

} // namespace paramreg

#endif // PARAMREG_TRAITS_CONVERTER_HPP
