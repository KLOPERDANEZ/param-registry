// Tests for the opt-in extension converters: std::chrono durations and
// standard containers parsed from a delimited string.
#include <chrono>
#include <list>
#include <map>
#include <paramreg/ext/chrono.hpp>
#include <paramreg/ext/containers.hpp>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using namespace std::chrono_literals;
namespace ch = std::chrono;

// A custom delimiter for one specific container type (does not affect others).
template <>
struct paramreg::ContainerFormat<std::list<int>> {
    static constexpr char item = ';';
    static constexpr char pair = '=';
};

// ----------------------------- chrono -----------------------------
TEST(chrono_units_convert_to_target) {
    using C = paramreg::Converter<ch::milliseconds>;
    CHECK(C::from_string("300ms") == 300ms);
    CHECK(C::from_string("2s") == 2000ms);
    CHECK(C::from_string("1.5s") == 1500ms);
    CHECK(C::from_string("5min") == 300000ms);
    CHECK(C::from_string(" 250ms ") == 250ms); // surrounding space
    CHECK(C::from_string("-250ms") == -250ms); // negative
}

TEST(chrono_bare_number_is_target_units) {
    CHECK(paramreg::Converter<ch::milliseconds>::from_string("500") == 500ms);
    CHECK(paramreg::Converter<ch::seconds>::from_string("42") == 42s);
}

TEST(chrono_case_insensitive_and_micro_sign) {
    CHECK(paramreg::Converter<ch::microseconds>::from_string("1500US") == 1500us);
    CHECK(paramreg::Converter<ch::microseconds>::from_string("2ms") == 2000us);
    // UTF-8 micro sign U+00B5 and Greek mu U+03BC both mean microseconds.
    CHECK(paramreg::Converter<ch::microseconds>::from_string("7\xC2\xB5s") == 7us);
    CHECK(paramreg::Converter<ch::microseconds>::from_string("9\xCE\xBCs") == 9us);
}

TEST(chrono_rounds_to_coarser_integral_unit) {
    // 1500us == 1.5ms -> rounds to nearest tick (2ms) for an integral rep.
    CHECK(paramreg::Converter<ch::milliseconds>::from_string("1500us") == 2ms);
    // Into a finer unit it is exact.
    CHECK(paramreg::Converter<ch::microseconds>::from_string("1500us") == 1500us);
}

TEST(chrono_floating_rep) {
    ch::duration<double, std::milli> d =
        paramreg::Converter<ch::duration<double, std::milli>>::from_string("1500us");
    CHECK(d.count() > 1.49 && d.count() < 1.51); // 1.5ms, no rounding loss
}

TEST(chrono_to_string_round_trips) {
    using C = paramreg::Converter<ch::milliseconds>;
    CHECK_EQ(C::to_string(300ms), std::string("300ms"));
    CHECK(C::from_string(C::to_string(1234ms)) == 1234ms);
    CHECK_EQ(paramreg::Converter<ch::seconds>::to_string(5s), std::string("5s"));
}

TEST(chrono_bad_input_throws) {
    CHECK_THROWS(paramreg::Converter<ch::milliseconds>::from_string(""));
    CHECK_THROWS(paramreg::Converter<ch::milliseconds>::from_string("abc"));
    CHECK_THROWS(paramreg::Converter<ch::milliseconds>::from_string("10 lightyears"));
}

// --------------------------- containers ---------------------------
TEST(vector_from_delimited) {
    auto v = paramreg::Converter<std::vector<int>>::from_string("1, 2 ,3,  4");
    REQUIRE(v.size() == 4);
    CHECK(v == std::vector<int>({1, 2, 3, 4}));
}

TEST(vector_empty_is_empty) {
    CHECK(paramreg::Converter<std::vector<int>>::from_string("").empty());
    CHECK(paramreg::Converter<std::vector<int>>::from_string("   ").empty());
}

TEST(vector_of_strings_preserves_elements) {
    auto v = paramreg::Converter<std::vector<std::string>>::from_string("alpha, beta, gamma");
    CHECK(v == std::vector<std::string>({"alpha", "beta", "gamma"}));
}

TEST(set_dedupes_and_sorts) {
    auto s = paramreg::Converter<std::set<int>>::from_string("3,1,2,1,3");
    CHECK(s == std::set<int>({1, 2, 3}));
}

TEST(map_from_delimited) {
    auto m = paramreg::Converter<std::map<std::string, int>>::from_string("cpu=4, mem=16, io=2");
    REQUIRE(m.size() == 3);
    CHECK_EQ(m.at("cpu"), 4);
    CHECK_EQ(m.at("mem"), 16);
    CHECK_EQ(m.at("io"), 2);
}

TEST(unordered_map_from_delimited) {
    auto m =
        paramreg::Converter<std::unordered_map<std::string, double>>::from_string("a=0.5, b=1.25");
    REQUIRE(m.size() == 2);
    CHECK(m.at("a") == 0.5);
    CHECK(m.at("b") == 1.25);
}

TEST(map_missing_separator_throws) {
    CHECK_THROWS(
        (paramreg::Converter<std::map<std::string, int>>::from_string("cpu=4, bad_entry")));
}

TEST(container_round_trips_via_to_string) {
    using C = paramreg::Converter<std::vector<int>>;
    CHECK_EQ(C::to_string(std::vector<int>({1, 2, 3})), std::string("1,2,3"));
    CHECK(C::from_string(C::to_string(std::vector<int>({7, 8, 9}))) == std::vector<int>({7, 8, 9}));
}

TEST(custom_delimiter_via_container_format) {
    // std::list<int> was specialized to use ';' above.
    auto l = paramreg::Converter<std::list<int>>::from_string("10; 20; 30");
    CHECK(l == std::list<int>({10, 20, 30}));
    // Free helper with an explicit delimiter, no specialization needed.
    auto v = paramreg::parse_sequence<std::vector<std::string>>("a|b|c", '|');
    CHECK(v == std::vector<std::string>({"a", "b", "c"}));
}

TEST(container_of_chrono_composes) {
    // Element converter is Converter<milliseconds> from ext/chrono.hpp.
    auto v = paramreg::Converter<std::vector<ch::milliseconds>>::from_string("100ms, 2s, 500");
    REQUIRE(v.size() == 3);
    CHECK(v[0] == 100ms);
    CHECK(v[1] == 2000ms);
    CHECK(v[2] == 500ms);
}

// --------------------- integration with Registry ---------------------
TEST(registry_uses_ext_converters_end_to_end) {
    paramreg::Registry reg;
    auto ports = reg.declare<std::vector<int>>("net.ports", std::vector<int>{80, 443});
    auto tmo = reg.declare<ch::milliseconds>("net.timeout", 500ms);

    CHECK(ports.get() == std::vector<int>({80, 443}));
    CHECK(tmo.get() == 500ms);

    int fires = 0;
    std::vector<int> seen;
    auto sub = ports.subscribe([&](const std::vector<int>& v) {
        ++fires;
        seen = v;
    });

    reg.applyRaw(
        paramreg::RawUpdate{{{"net.ports", "80, 443, 8080"}, {"net.timeout", "2s"}}, false});
    CHECK(ports.get() == std::vector<int>({80, 443, 8080}));
    CHECK(tmo.get() == 2000ms);
    CHECK_EQ(fires, 1);
    CHECK(seen == std::vector<int>({80, 443, 8080}));

    // Change-only: applying the same value again must NOT fire the callback.
    reg.applyRaw(paramreg::RawUpdate{{{"net.ports", "80,443,8080"}}, false});
    CHECK_EQ(fires, 1);
}

PARAMREG_TEST_MAIN()
