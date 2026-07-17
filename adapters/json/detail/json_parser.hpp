#ifndef PARAMREG_ADAPTERS_JSON_DETAIL_PARSER_HPP
#define PARAMREG_ADAPTERS_JSON_DETAIL_PARSER_HPP

// -----------------------------------------------------------------------------
// A small, from-scratch, header-only JSON parser vendored ENTIRELY inside the
// JSON adapter (adapters/json/detail/). It has NO external dependency and does
// NOT live in the paramreg core include tree. It exists only so the JSON adapter
// can flatten a document without pulling in a third-party library; the core
// remains format-agnostic.
//
// Supported: RFC-8259 JSON — objects, arrays, strings (with \" \\ \/ \b \f \n
// \r \t and \uXXXX escapes incl. surrogate pairs), numbers, true/false/null.
// Produces a lightweight tagged Value tree. This is intentionally compact rather
// than the fastest possible parser: adapters run at config-load time, not on the
// hot path.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace paramreg {
namespace adapters {
namespace json {
namespace detail {

struct ParseError : std::runtime_error {
    explicit ParseError(const std::string& what) : std::runtime_error(what) {}
};

enum class Type { Null, Bool, Number, String, Array, Object };

struct Value {
    // A single object entry. Declared here (incomplete) and defined out-of-line
    // below once Value is complete. Using a dedicated aggregate instead of
    // std::pair<std::string, Value> avoids the pair's C++20 completeness
    // requirement (operator<=>) that trips clang on this recursive type, while
    // std::vector<Member> stores entries on the heap so the incomplete Member is
    // fine (same as std::vector<Value> below).
    struct Member;

    Type type = Type::Null;
    bool boolean = false;
    // Numbers are kept as their original textual form so integers stringify
    // without spurious ".0" and doubles keep their author-provided precision.
    std::string number;
    std::string str;
    std::vector<Value> array;
    // Ordered key/value pairs (preserves document order for stable output).
    std::vector<Member> object;
};

struct Value::Member {
    std::string key;
    Value value;
};

// Default maximum nesting depth for objects/arrays. Deeply nested input is a
// denial-of-service vector: the parser is mutually recursive
// (parse_value -> parse_object/parse_array -> parse_value) and unbounded
// recursion overflows the stack. Any document nested deeper than this many
// aggregate levels is rejected with a ParseError rather than crashing. The
// default is generous for real config documents while staying well under the
// native stack budget.
constexpr std::size_t kDefaultMaxDepth = 200;

class Parser {
public:
    explicit Parser(const std::string& text) : s_(text) {}

    // `max_depth` bounds the nesting of objects/arrays (see kDefaultMaxDepth).
    Parser(const std::string& text, std::size_t max_depth) : s_(text), max_depth_(max_depth) {}

    Value parse() {
        skip_ws();
        Value v = parse_value();
        skip_ws();
        if (i_ != s_.size()) {
            throw ParseError("json: trailing characters at offset " + std::to_string(i_));
        }
        return v;
    }

private:
    const std::string& s_;
    std::size_t i_ = 0;
    std::size_t max_depth_ = kDefaultMaxDepth;
    std::size_t depth_ = 0;

    // RAII guard: increments the current nesting depth on entry to a container
    // and restores it on exit. Throws before the recursive descent proceeds if
    // the configured limit is exceeded, so the stack never actually grows past
    // the bound.
    class DepthGuard {
    public:
        explicit DepthGuard(Parser& p) : p_(p) {
            if (p_.depth_ >= p_.max_depth_) {
                p_.fail("maximum nesting depth exceeded (" + std::to_string(p_.max_depth_) + ")");
            }
            ++p_.depth_;
        }
        ~DepthGuard() { --p_.depth_; }

        DepthGuard(const DepthGuard&) = delete;
        DepthGuard& operator=(const DepthGuard&) = delete;

    private:
        Parser& p_;
    };

    [[noreturn]] void fail(const std::string& msg) const {
        throw ParseError("json: " + msg + " at offset " + std::to_string(i_));
    }

    char peek() const { return i_ < s_.size() ? s_[i_] : '\0'; }

    char get() {
        if (i_ >= s_.size()) fail("unexpected end of input");
        return s_[i_++];
    }

    void skip_ws() {
        while (i_ < s_.size()) {
            const char c = s_[i_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++i_;
            } else {
                break;
            }
        }
    }

    void expect(char c) {
        if (peek() != c) fail(std::string("expected '") + c + "'");
        ++i_;
    }

    Value parse_value() {
        skip_ws();
        switch (peek()) {
            case '{':
                return parse_object();
            case '[':
                return parse_array();
            case '"': {
                Value v;
                v.type = Type::String;
                v.str = parse_string();
                return v;
            }
            case 't':
            case 'f':
                return parse_bool();
            case 'n':
                return parse_null();
            default:
                return parse_number();
        }
    }

    Value parse_object() {
        DepthGuard guard(*this);
        Value v;
        v.type = Type::Object;
        expect('{');
        skip_ws();
        if (peek() == '}') {
            ++i_;
            return v;
        }
        for (;;) {
            skip_ws();
            if (peek() != '"') fail("expected string key in object");
            std::string key = parse_string();
            skip_ws();
            expect(':');
            Value child = parse_value();
            v.object.push_back(Value::Member{std::move(key), std::move(child)});
            skip_ws();
            const char c = get();
            if (c == ',') continue;
            if (c == '}') break;
            fail("expected ',' or '}' in object");
        }
        return v;
    }

    Value parse_array() {
        DepthGuard guard(*this);
        Value v;
        v.type = Type::Array;
        expect('[');
        skip_ws();
        if (peek() == ']') {
            ++i_;
            return v;
        }
        for (;;) {
            v.array.push_back(parse_value());
            skip_ws();
            const char c = get();
            if (c == ',') continue;
            if (c == ']') break;
            fail("expected ',' or ']' in array");
        }
        return v;
    }

    Value parse_bool() {
        Value v;
        v.type = Type::Bool;
        if (s_.compare(i_, 4, "true") == 0) {
            v.boolean = true;
            i_ += 4;
        } else if (s_.compare(i_, 5, "false") == 0) {
            v.boolean = false;
            i_ += 5;
        } else {
            fail("invalid literal");
        }
        return v;
    }

    Value parse_null() {
        if (s_.compare(i_, 4, "null") != 0) fail("invalid literal");
        i_ += 4;
        Value v;
        v.type = Type::Null;
        return v;
    }

    Value parse_number() {
        const std::size_t start = i_;
        if (peek() == '-') ++i_;
        if (peek() == '0') {
            ++i_;
        } else if (peek() >= '1' && peek() <= '9') {
            while (peek() >= '0' && peek() <= '9') ++i_;
        } else {
            fail("invalid number");
        }
        if (peek() == '.') {
            ++i_;
            if (!(peek() >= '0' && peek() <= '9')) fail("invalid number: expected digit after '.'");
            while (peek() >= '0' && peek() <= '9') ++i_;
        }
        if (peek() == 'e' || peek() == 'E') {
            ++i_;
            if (peek() == '+' || peek() == '-') ++i_;
            if (!(peek() >= '0' && peek() <= '9'))
                fail("invalid number: expected digit in exponent");
            while (peek() >= '0' && peek() <= '9') ++i_;
        }
        Value v;
        v.type = Type::Number;
        v.number = s_.substr(start, i_ - start);
        return v;
    }

    // Encode a Unicode code point as UTF-8 into out.
    static void append_utf8(std::string& out, std::uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::uint32_t parse_hex4() {
        std::uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = get();
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= static_cast<std::uint32_t>(c - 'A' + 10);
            else
                fail("invalid \\u escape");
        }
        return v;
    }

    std::string parse_string() {
        expect('"');
        std::string out;
        for (;;) {
            char c = get();
            if (c == '"') break;
            if (c == '\\') {
                char e = get();
                switch (e) {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case '/':
                        out.push_back('/');
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u': {
                        std::uint32_t cp = parse_hex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            // High surrogate: must be followed by a low surrogate.
                            if (get() != '\\' || get() != 'u') fail("invalid surrogate pair");
                            std::uint32_t lo = parse_hex4();
                            if (lo < 0xDC00 || lo > 0xDFFF) fail("invalid low surrogate");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            fail("unexpected low surrogate");
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        fail("invalid escape");
                }
            } else if (static_cast<unsigned char>(c) < 0x20) {
                fail("control character in string");
            } else {
                out.push_back(c);
            }
        }
        return out;
    }
};

inline Value parse(const std::string& text) {
    return Parser(text).parse();
}

// Parse with an explicit maximum object/array nesting depth (DoS guard).
inline Value parse(const std::string& text, std::size_t max_depth) {
    return Parser(text, max_depth).parse();
}

} // namespace detail
} // namespace json
} // namespace adapters
} // namespace paramreg

#endif // PARAMREG_ADAPTERS_JSON_DETAIL_PARSER_HPP
