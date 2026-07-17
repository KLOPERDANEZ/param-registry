// =====================================================================
// test_json_robust.cpp — robustness / DoS-hardening tests for the vendored
// JSON parser (adapters/json/detail/json_parser.hpp).
//
// Focus: the recursion-depth guard that prevents deeply nested input from
// overflowing the stack (the parser is mutually recursive with no natural
// bound). We verify that:
//   * pathologically deep input is REJECTED with a ParseError (no crash),
//   * valid documents nested at moderate depth still parse correctly,
//   * the depth limit is configurable and enforced at the exact boundary,
//   * accepted valid-JSON behavior is unchanged (flat & shallow docs).
// =====================================================================

#include <cstddef>
#include <paramreg_test.hpp>
#include <string>

#include "json/detail/json_parser.hpp"

namespace detail = paramreg::adapters::json::detail;

namespace {

// Build a document of `n` nested arrays: "[[[ ... ]]]" (n each side).
std::string nested_arrays(std::size_t n) {
    std::string s;
    s.reserve(n * 2);
    s.append(n, '[');
    s.append(n, ']');
    return s;
}

// Build a document of `n` nested objects wrapping a scalar:
// {"a":{"a": ... 0 ... }}
std::string nested_objects(std::size_t n) {
    std::string s;
    s.reserve(n * 7 + 1);
    for (std::size_t k = 0; k < n; ++k) s += "{\"a\":";
    s += "0";
    s.append(n, '}');
    return s;
}

} // namespace

// --- deep nesting is rejected, not crashed ---------------------------------

TEST(json_deep_arrays_rejected) {
    // 100k open brackets: far beyond any sane default. Must throw, not crash.
    const std::string doc = nested_arrays(100000);
    CHECK_THROWS(detail::parse(doc));
}

TEST(json_deep_objects_rejected) {
    const std::string doc = nested_objects(100000);
    CHECK_THROWS(detail::parse(doc));
}

TEST(json_deep_only_open_brackets_rejected) {
    // Unbalanced but still deep: the guard must fire before EOF handling.
    std::string doc(100000, '[');
    CHECK_THROWS(detail::parse(doc));
}

TEST(json_deep_throws_parse_error_type) {
    bool threw_parse_error = false;
    try {
        detail::parse(nested_arrays(100000));
    } catch (const detail::ParseError&) {
        threw_parse_error = true;
    } catch (...) {
        // any other exception type is a failure of the specific contract
    }
    CHECK(threw_parse_error);
}

// --- valid moderate-depth documents still parse ----------------------------

TEST(json_moderate_arrays_ok) {
    // Well under the default limit of 200.
    const std::string doc = nested_arrays(50);
    detail::Value v = detail::parse(doc);
    // Walk down 50 levels; innermost array is empty.
    const detail::Value* cur = &v;
    for (int k = 0; k < 50; ++k) {
        REQUIRE(cur->type == detail::Type::Array);
        if (cur->array.empty()) break;
        cur = &cur->array[0];
    }
}

TEST(json_moderate_objects_ok) {
    const std::string doc = nested_objects(50);
    detail::Value v = detail::parse(doc);
    const detail::Value* cur = &v;
    int levels = 0;
    while (cur->type == detail::Type::Object && !cur->object.empty()) {
        cur = &cur->object[0].second;
        ++levels;
    }
    CHECK_EQ(levels, 50);
    CHECK(cur->type == detail::Type::Number);
    CHECK_EQ(cur->number, std::string("0"));
}

TEST(json_shallow_mixed_doc_ok) {
    const std::string doc =
        "{\"net\":{\"timeout_ms\":3000,\"hosts\":[\"a\",\"b\"]},\"on\":true,\"x\":null}";
    detail::Value v = detail::parse(doc);
    REQUIRE(v.type == detail::Type::Object);
    CHECK_EQ(v.object.size(), static_cast<std::size_t>(3));
}

TEST(json_flat_scalars_unchanged) {
    CHECK(detail::parse("true").type == detail::Type::Bool);
    CHECK(detail::parse("false").type == detail::Type::Bool);
    CHECK(detail::parse("null").type == detail::Type::Null);
    CHECK(detail::parse("-12.5e3").type == detail::Type::Number);
    CHECK_EQ(detail::parse("\"hi\"").str, std::string("hi"));
}

// --- configurable limit, enforced at the boundary --------------------------

TEST(json_custom_limit_boundary) {
    // With max_depth == 3, exactly 3 nested arrays are allowed, 4 rejected.
    CHECK_NOTHROW(detail::parse(nested_arrays(3), 3));
    CHECK_THROWS(detail::parse(nested_arrays(4), 3));
}

TEST(json_custom_limit_one) {
    // A single container at depth 1 is fine; nesting one inside is not.
    CHECK_NOTHROW(detail::parse("[]", 1));
    CHECK_NOTHROW(detail::parse("{}", 1));
    CHECK_THROWS(detail::parse("[[]]", 1));
    CHECK_THROWS(detail::parse("[{}]", 1));
}

TEST(json_default_limit_boundary) {
    // The default guard is kDefaultMaxDepth: that depth parses, one more throws.
    const std::size_t d = detail::kDefaultMaxDepth;
    CHECK_NOTHROW(detail::parse(nested_arrays(d)));
    CHECK_THROWS(detail::parse(nested_arrays(d + 1)));
}

PARAMREG_TEST_MAIN()
