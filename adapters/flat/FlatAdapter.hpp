#ifndef PARAMREG_ADAPTERS_FLAT_HPP
#define PARAMREG_ADAPTERS_FLAT_HPP

// -----------------------------------------------------------------------------
// FlatAdapter — a minimal, zero-dependency "key = value" parser.
//
// This adapter lives OUTSIDE the paramreg core (it is under adapters/, not under
// include/paramreg/). The core only ever speaks raw string key/value pairs; a
// format adapter's sole job is to turn a formatted document into the
// std::vector<std::pair<std::string,std::string>> that populates a
// paramreg::RawUpdate::values, which is then fed to Registry::applyRaw (directly
// or via a provider).
//
// Grammar (INI-with-dotted-sections):
//   - Blank lines are ignored.
//   - `#` or `;` starts a comment to end of line. A comment may follow a value.
//   - `[section.sub]` opens a section; subsequent bare keys are prefixed with
//     "section.sub." producing dotted hierarchical keys.
//   - `key = value` (or `key: value`) assigns. Keys may themselves be dotted.
//   - Leading/trailing whitespace around key and value is trimmed.
//   - Optional matching single or double quotes around a value are stripped,
//     letting a value preserve leading/trailing spaces or a literal `#`/`;`.
//
// The result is a flat, dotted key -> string map. No type interpretation is done
// here: every value is a string, exactly as the core expects. Type conversion is
// the core Converter<T>'s job at applyRaw time.
// -----------------------------------------------------------------------------

#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace paramreg {
namespace adapters {
namespace flat {

using KeyValues = std::vector<std::pair<std::string, std::string>>;

namespace detail {

inline std::string trim(const std::string& s) {
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// Strip a comment (`#` or `;`) that is NOT inside a quoted region. Returns the
// portion of the line before any active comment marker.
inline std::string strip_comment(const std::string& line) {
    bool in_single = false;
    bool in_double = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\'' && !in_double) {
            in_single = !in_single;
        } else if (c == '"' && !in_single) {
            in_double = !in_double;
        } else if ((c == '#' || c == ';') && !in_single && !in_double) {
            return line.substr(0, i);
        }
    }
    return line;
}

// Remove one layer of matching surrounding quotes, if present.
inline std::string unquote(const std::string& s) {
    if (s.size() >= 2) {
        const char f = s.front();
        const char l = s.back();
        if ((f == '"' && l == '"') || (f == '\'' && l == '\'')) {
            return s.substr(1, s.size() - 2);
        }
    }
    return s;
}

} // namespace detail

// Parse a flat/INI document into a flat dotted key->string list.
//
// Throws std::runtime_error on a malformed line (a non-blank, non-comment,
// non-section line with no `=` or `:` separator, or an empty key).
inline KeyValues parse(const std::string& text) {
    KeyValues out;
    std::string section; // current dotted section prefix, "" = top level

    std::size_t pos = 0;
    std::size_t line_no = 0;
    while (pos <= text.size()) {
        std::size_t nl = text.find('\n', pos);
        const bool last = (nl == std::string::npos);
        std::string raw = text.substr(pos, last ? std::string::npos : nl - pos);
        pos = last ? text.size() + 1 : nl + 1;
        ++line_no;

        // Drop a trailing '\r' (CRLF line endings).
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();

        std::string line = detail::trim(detail::strip_comment(raw));
        if (line.empty()) continue;

        // Section header?
        if (line.front() == '[' && line.back() == ']') {
            section = detail::trim(line.substr(1, line.size() - 2));
            continue;
        }

        // key = value  (also accept key: value)
        std::size_t sep = line.find('=');
        if (sep == std::string::npos) sep = line.find(':');
        if (sep == std::string::npos) {
            throw std::runtime_error("FlatAdapter: missing '=' on line " + std::to_string(line_no) +
                                     ": " + line);
        }

        std::string key = detail::trim(line.substr(0, sep));
        std::string val = detail::unquote(detail::trim(line.substr(sep + 1)));
        if (key.empty()) {
            throw std::runtime_error("FlatAdapter: empty key on line " + std::to_string(line_no));
        }

        std::string full = section.empty() ? key : (section + "." + key);
        out.emplace_back(std::move(full), std::move(val));
    }

    return out;
}

} // namespace flat
} // namespace adapters
} // namespace paramreg

#endif // PARAMREG_ADAPTERS_FLAT_HPP
