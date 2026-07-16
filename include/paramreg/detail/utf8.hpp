#ifndef PARAMREG_DETAIL_UTF8_HPP
#define PARAMREG_DETAIL_UTF8_HPP

#include <cstdint>
#include <string>

#include "../error.hpp"

// From-scratch UTF-8 <-> UTF-16/UTF-32 conversion.
// No <codecvt> (deprecated), no external dependencies.
//
// std::wstring is UTF-32 where wchar_t is 4 bytes (Linux) and UTF-16 where
// wchar_t is 2 bytes (Windows). We detect the width at compile time via
// sizeof(wchar_t) and encode/decode accordingly, so a single implementation
// is portable across platforms.

namespace paramreg {
namespace detail {

// Decode the next Unicode code point from a UTF-8 byte sequence starting at
// index i. On success, advances i past the consumed bytes and returns the code
// point. Throws ConversionError on malformed input.
inline std::uint32_t utf8_decode(const std::string& s, std::size_t& i) {
    const std::size_t n = s.size();
    if (i >= n) {
        throw ConversionError("utf8_decode: read past end of input");
    }
    const auto b0 = static_cast<unsigned char>(s[i]);

    auto cont = [&](std::size_t idx) -> std::uint32_t {
        if (idx >= n) {
            throw ConversionError("utf8_decode: truncated multibyte sequence");
        }
        const auto b = static_cast<unsigned char>(s[idx]);
        if ((b & 0xC0u) != 0x80u) {
            throw ConversionError("utf8_decode: invalid continuation byte");
        }
        return static_cast<std::uint32_t>(b & 0x3Fu);
    };

    std::uint32_t cp;
    if (b0 < 0x80u) {
        cp = b0;
        i += 1;
    } else if ((b0 & 0xE0u) == 0xC0u) {
        cp = (static_cast<std::uint32_t>(b0 & 0x1Fu) << 6) | cont(i + 1);
        if (cp < 0x80u) {
            throw ConversionError("utf8_decode: overlong 2-byte encoding");
        }
        i += 2;
    } else if ((b0 & 0xF0u) == 0xE0u) {
        cp = (static_cast<std::uint32_t>(b0 & 0x0Fu) << 12) | (cont(i + 1) << 6) | cont(i + 2);
        if (cp < 0x800u) {
            throw ConversionError("utf8_decode: overlong 3-byte encoding");
        }
        i += 3;
    } else if ((b0 & 0xF8u) == 0xF0u) {
        cp = (static_cast<std::uint32_t>(b0 & 0x07u) << 18) | (cont(i + 1) << 12) |
             (cont(i + 2) << 6) | cont(i + 3);
        if (cp < 0x10000u) {
            throw ConversionError("utf8_decode: overlong 4-byte encoding");
        }
        i += 4;
    } else {
        throw ConversionError("utf8_decode: invalid leading byte");
    }

    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        throw ConversionError("utf8_decode: code point out of range or surrogate");
    }
    return cp;
}

// Append a Unicode code point to a UTF-8 string. Throws on invalid code points.
inline void utf8_encode(std::uint32_t cp, std::string& out) {
    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        throw ConversionError("utf8_encode: invalid code point");
    }
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

// Append one code point to a wstring, encoding as UTF-16 or UTF-32 depending on
// the platform's wchar_t width.
inline void wide_encode(std::uint32_t cp, std::wstring& out) {
    if (sizeof(wchar_t) >= 4) {
        out.push_back(static_cast<wchar_t>(cp));
    } else {
        // UTF-16
        if (cp < 0x10000u) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00u + (cp & 0x3FFu)));
        }
    }
}

// Decode the next code point from a wstring at index i (UTF-16 or UTF-32).
inline std::uint32_t wide_decode(const std::wstring& s, std::size_t& i) {
    const std::size_t n = s.size();
    if (i >= n) {
        throw ConversionError("wide_decode: read past end of input");
    }
    if (sizeof(wchar_t) >= 4) {
        const auto cp = static_cast<std::uint32_t>(s[i]);
        i += 1;
        if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
            throw ConversionError("wide_decode: invalid UTF-32 code unit");
        }
        return cp;
    } else {
        const auto u0 = static_cast<std::uint32_t>(static_cast<std::uint16_t>(s[i]));
        if (u0 < 0xD800u || u0 > 0xDFFFu) {
            i += 1;
            return u0;
        }
        if (u0 >= 0xDC00u) {
            throw ConversionError("wide_decode: unexpected low surrogate");
        }
        if (i + 1 >= n) {
            throw ConversionError("wide_decode: truncated surrogate pair");
        }
        const auto u1 = static_cast<std::uint32_t>(static_cast<std::uint16_t>(s[i + 1]));
        if (u1 < 0xDC00u || u1 > 0xDFFFu) {
            throw ConversionError("wide_decode: invalid low surrogate");
        }
        i += 2;
        return 0x10000u + ((u0 - 0xD800u) << 10) + (u1 - 0xDC00u);
    }
}

inline std::wstring utf8_to_wstring(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        wide_encode(utf8_decode(s, i), out);
    }
    return out;
}

inline std::string wstring_to_utf8(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        utf8_encode(wide_decode(s, i), out);
    }
    return out;
}

} // namespace detail
} // namespace paramreg

#endif // PARAMREG_DETAIL_UTF8_HPP
