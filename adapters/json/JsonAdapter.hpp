#ifndef PARAMREG_ADAPTERS_JSON_HPP
#define PARAMREG_ADAPTERS_JSON_HPP

// -----------------------------------------------------------------------------
// JsonAdapter — flattens a JSON document into a flat, dotted key -> string map
// suitable for paramreg::RawUpdate::values.
//
// Lives OUTSIDE the paramreg core (under adapters/, not include/paramreg/) and
// depends only on its own from-scratch, vendored JSON parser kept entirely in
// adapters/json/detail/. NO external dependency; the core stays format-agnostic.
//
// Flattening rules:
//   - Nested objects join keys with '.'  :  {"net":{"timeout_ms":3000}}
//                                             -> "net.timeout_ms" = "3000"
//   - Arrays use indexed keys            :  {"servers":["a","b"]}
//                                             -> "servers.0" = "a", "servers.1" = "b"
//   - Scalars are stringified:
//       * string  -> its (decoded) contents verbatim
//       * number  -> its original textual token (no lossy reformatting)
//       * bool    -> "true" / "false"   (accepted by the core bool Converter)
//       * null    -> emitted as an empty string ""  (see note below)
//   - Empty object / empty array contribute NO keys (there is nothing to set).
//
// Note on null: the core has no notion of "unset". We stringify null to "" so the
// key still appears; a caller who wants null to mean "revert to default" can
// filter such keys out before applying. Explicit rather than silently dropping.
//
// No type interpretation happens here (that is the core Converter<T>'s job).
// -----------------------------------------------------------------------------

#include <string>
#include <utility>
#include <vector>

#include "json/detail/json_parser.hpp"

namespace paramreg {
namespace adapters {
namespace json {

using KeyValues = std::vector<std::pair<std::string, std::string>>;

namespace detail_flatten {

inline std::string join(const std::string& prefix, const std::string& key) {
    return prefix.empty() ? key : (prefix + "." + key);
}

inline void flatten(const detail::Value& v, const std::string& prefix, KeyValues& out) {
    switch (v.type) {
        case detail::Type::Object:
            for (const auto& kv : v.object) {
                flatten(kv.second, join(prefix, kv.first), out);
            }
            break;
        case detail::Type::Array:
            for (std::size_t i = 0; i < v.array.size(); ++i) {
                flatten(v.array[i], join(prefix, std::to_string(i)), out);
            }
            break;
        case detail::Type::String:
            out.emplace_back(prefix, v.str);
            break;
        case detail::Type::Number:
            out.emplace_back(prefix, v.number);
            break;
        case detail::Type::Bool:
            out.emplace_back(prefix, v.boolean ? "true" : "false");
            break;
        case detail::Type::Null:
            out.emplace_back(prefix, std::string());
            break;
    }
}

} // namespace detail_flatten

// Parse a JSON document and flatten it to a dotted key -> string list.
//
// `root_prefix` is prepended to every key (default empty). The top-level value
// is normally a JSON object; a top-level scalar or array is also accepted and
// flattens under `root_prefix` (with array indices when applicable).
//
// Throws paramreg::adapters::json::detail::ParseError on malformed JSON.
inline KeyValues parse(const std::string& text, const std::string& root_prefix = "") {
    detail::Value root = detail::parse(text);
    KeyValues out;
    detail_flatten::flatten(root, root_prefix, out);
    return out;
}

} // namespace json
} // namespace adapters
} // namespace paramreg

#endif // PARAMREG_ADAPTERS_JSON_HPP
