#ifndef PARAMREG_EXT_CONTAINERS_HPP
#define PARAMREG_EXT_CONTAINERS_HPP

// =====================================================================
// paramreg/ext/containers.hpp — OPT-IN Converter support for standard
// containers, populated from a delimited string.
//
// Not pulled in by <paramreg/paramreg.hpp>; include explicitly:
//
//     #include <paramreg/paramreg.hpp>
//     #include <paramreg/ext/containers.hpp>
//
//     auto ports = reg.declare<std::vector<int>>("net.ports", {80, 443});
//     reg.applyRaw({{{"net.ports", "80, 443, 8080"}}, false});   // -> {80,443,8080}
//
//     auto limits = reg.declare<std::map<std::string,int>>("limits", {});
//     reg.applyRaw({{{"limits", "cpu=4, mem=16, io=2"}}, false});
//
// Supported out of the box:
//   sequence : std::vector, std::list, std::set, std::unordered_set
//   map      : std::map, std::unordered_map
// Element / key / value types are converted with their own Converter<T>, so any
// type paramreg already supports (int, double, string, enum, chrono via
// ext/chrono.hpp, or a user specialization) composes automatically.
//
// Delimiters:
//   default element/entry separator = ','   ;   default key/value separator = '='
// Override per container type by specializing paramreg::ContainerFormat<C>, e.g.
//   template<> struct paramreg::ContainerFormat<std::vector<std::string>> {
//       static constexpr char item = ';'; static constexpr char pair = '='; };
//
// Notes:
//   * Elements are trimmed of surrounding whitespace before conversion.
//   * An empty (or all-whitespace) string yields an empty container.
//   * There is no escaping: values must not contain the active delimiter. For
//     such data pick a different delimiter via ContainerFormat, or write a small
//     custom Converter using the parse_sequence/parse_map helpers below.
// =====================================================================

#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../error.hpp"
#include "../traits/converter.hpp"

namespace paramreg {

// Customization point for container delimiters. Specialize for a concrete
// container type to change the separators used by its Converter.
template <class Container>
struct ContainerFormat {
    static constexpr char item = ','; // between elements / map entries
    static constexpr char pair = '='; // between a map key and its value
};

namespace detail {

// Split `s` on `delim` into trimmed pieces. A wholly-empty (after trim) input
// produces no pieces. Empty pieces from adjacent delimiters ARE kept (so the
// caller/converter surfaces the error) rather than silently dropped.
inline std::vector<std::string> split_trimmed(const std::string& s, char delim) {
    std::vector<std::string> out;
    if (trim(s).empty()) return out;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = s.find(delim, start);
        if (pos == std::string::npos) {
            out.push_back(trim(s.substr(start)));
            break;
        }
        out.push_back(trim(s.substr(start, pos - start)));
        start = pos + 1;
    }
    return out;
}

// Detect a push_back(value_type) member so we can target both sequence
// containers (vector/list -> push_back) and node-based sets (-> insert).
template <class C, class = void>
struct has_push_back : std::false_type {};
template <class C>
struct has_push_back<
    C, std::void_t<decltype(std::declval<C&>().push_back(std::declval<typename C::value_type>()))>>
    : std::true_type {};

template <class C>
void container_insert(C& c, typename C::value_type v) {
    if constexpr (has_push_back<C>::value) {
        c.push_back(std::move(v));
    } else {
        c.insert(std::move(v));
    }
}

// Shared implementation for single-value (sequence / set) containers.
template <class Container>
struct SequenceConverter {
    using Value = typename Container::value_type;

    static Container from_string(const std::string& utf8) {
        Container c;
        for (const auto& piece : split_trimmed(utf8, ContainerFormat<Container>::item)) {
            container_insert(c, Converter<Value>::from_string(piece));
        }
        return c;
    }

    static std::string to_string(const Container& c) {
        std::string out;
        bool first = true;
        for (const auto& e : c) {
            if (!first) out += ContainerFormat<Container>::item;
            out += Converter<Value>::to_string(e);
            first = false;
        }
        return out;
    }

    static bool equals(const Container& a, const Container& b) { return a == b; }
};

// Shared implementation for key/value (map) containers.
template <class Map>
struct MapConverter {
    using Key = typename Map::key_type;
    using Mapped = typename Map::mapped_type;

    static Map from_string(const std::string& utf8) {
        Map m;
        const char pair = ContainerFormat<Map>::pair;
        for (const auto& entry : split_trimmed(utf8, ContainerFormat<Map>::item)) {
            const std::size_t pos = entry.find(pair);
            if (pos == std::string::npos) {
                throw ConversionError(std::string("map: entry missing '") + pair +
                                      "' separator: '" + entry + "'");
            }
            Key key = Converter<Key>::from_string(trim(entry.substr(0, pos)));
            Mapped val = Converter<Mapped>::from_string(trim(entry.substr(pos + 1)));
            m[std::move(key)] = std::move(val);
        }
        return m;
    }

    static std::string to_string(const Map& m) {
        std::string out;
        bool first = true;
        for (const auto& kv : m) {
            if (!first) out += ContainerFormat<Map>::item;
            out += Converter<Key>::to_string(kv.first);
            out += ContainerFormat<Map>::pair;
            out += Converter<Mapped>::to_string(kv.second);
            first = false;
        }
        return out;
    }

    static bool equals(const Map& a, const Map& b) { return a == b; }
};

} // namespace detail

// -------------------- sequence containers --------------------
template <class T, class A>
struct Converter<std::vector<T, A>> : detail::SequenceConverter<std::vector<T, A>> {};

template <class T, class A>
struct Converter<std::list<T, A>> : detail::SequenceConverter<std::list<T, A>> {};

template <class T, class C, class A>
struct Converter<std::set<T, C, A>> : detail::SequenceConverter<std::set<T, C, A>> {};

template <class T, class H, class E, class A>
struct Converter<std::unordered_set<T, H, E, A>>
    : detail::SequenceConverter<std::unordered_set<T, H, E, A>> {};

// -------------------- associative (map) containers --------------------
template <class K, class V, class C, class A>
struct Converter<std::map<K, V, C, A>> : detail::MapConverter<std::map<K, V, C, A>> {};

template <class K, class V, class H, class E, class A>
struct Converter<std::unordered_map<K, V, H, E, A>>
    : detail::MapConverter<std::unordered_map<K, V, H, E, A>> {};

// -------------------- free helpers for custom delimiters --------------------
// Parse a sequence/set with an explicit element delimiter (bypasses
// ContainerFormat), for one-off use inside a custom Converter.
template <class Container>
Container parse_sequence(const std::string& s, char item_delim) {
    Container c;
    for (const auto& piece : detail::split_trimmed(s, item_delim)) {
        detail::container_insert(c, Converter<typename Container::value_type>::from_string(piece));
    }
    return c;
}

// Parse a map with explicit entry and key/value delimiters.
template <class Map>
Map parse_map(const std::string& s, char item_delim, char kv_delim) {
    Map m;
    for (const auto& entry : detail::split_trimmed(s, item_delim)) {
        const std::size_t pos = entry.find(kv_delim);
        if (pos == std::string::npos) {
            throw ConversionError(std::string("map: entry missing '") + kv_delim +
                                  "' separator: '" + entry + "'");
        }
        typename Map::key_type key =
            Converter<typename Map::key_type>::from_string(detail::trim(entry.substr(0, pos)));
        typename Map::mapped_type val =
            Converter<typename Map::mapped_type>::from_string(detail::trim(entry.substr(pos + 1)));
        m[std::move(key)] = std::move(val);
    }
    return m;
}

} // namespace paramreg

#endif // PARAMREG_EXT_CONTAINERS_HPP
