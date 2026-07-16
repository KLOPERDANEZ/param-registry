// Coverage: declare + typed get() for every built-in converter type
// (bool, signed/unsigned ints, double, float, std::string, std::wstring, enum)
// plus a CUSTOM type via a user Converter<T> specialization. Also default
// values and runtime updates for each type.

#include <cstdint>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>

using namespace paramreg;

// ---- a user-defined enum, with registered name<->value mapping ----
enum class Mode : int { Off = 0, Low = 1, High = 2 };

// ---- a fully CUSTOM type extended purely from user code (core untouched) ----
struct Duration {
    long ms = 0;
};
inline bool operator==(const Duration& a, const Duration& b) {
    return a.ms == b.ms;
}

// User Converter specialization for the custom type (outside core).
template <>
struct paramreg::Converter<Duration> {
    static Duration from_string(const std::string& s) {
        return Duration{Converter<long>::from_string(s)};
    }
    static std::string to_string(const Duration& d) { return Converter<long>::to_string(d.ms); }
    static bool equals(const Duration& a, const Duration& b) { return a.ms == b.ms; }
};

static RawUpdate one(const std::string& k, const std::string& v, bool full = false) {
    RawUpdate u;
    u.full = full;
    u.values.emplace_back(k, v);
    return u;
}

TEST(declare_and_get_bool) {
    Registry reg;
    auto p = reg.declare<bool>("flag", false);
    CHECK_EQ(p.get(), false);
    CHECK_EQ(p.value(), false);
    auto r = reg.applyRaw(one("flag", "yes"));
    CHECK(r.published);
    CHECK_EQ(r.changed, static_cast<std::size_t>(1));
    CHECK_EQ(p.get(), true);
    // case-insensitive alternate spellings
    reg.applyRaw(one("flag", "OFF"));
    CHECK_EQ(p.get(), false);
}

TEST(declare_and_get_signed_ints) {
    Registry reg;
    auto p_short = reg.declare<short>("s", static_cast<short>(1));
    auto p_int = reg.declare<int>("i", 10);
    auto p_long = reg.declare<long>("l", 100L);
    auto p_ll = reg.declare<long long>("ll", 1000LL);
    CHECK_EQ(p_short.get(), static_cast<short>(1));
    CHECK_EQ(p_int.get(), 10);
    CHECK_EQ(p_long.get(), 100L);
    CHECK_EQ(p_ll.get(), 1000LL);

    reg.applyRaw(one("s", "-7"));
    reg.applyRaw(one("i", "-42"));
    reg.applyRaw(one("l", "123456"));
    reg.applyRaw(one("ll", "9000000000"));
    CHECK_EQ(p_short.get(), static_cast<short>(-7));
    CHECK_EQ(p_int.get(), -42);
    CHECK_EQ(p_long.get(), 123456L);
    CHECK_EQ(p_ll.get(), 9000000000LL);
}

TEST(declare_and_get_unsigned_ints) {
    Registry reg;
    auto p_us = reg.declare<unsigned short>("us", static_cast<unsigned short>(2));
    auto p_ui = reg.declare<unsigned int>("ui", 3u);
    auto p_ul = reg.declare<unsigned long>("ul", 4ul);
    auto p_ull = reg.declare<unsigned long long>("ull", 5ull);
    CHECK_EQ(p_us.get(), static_cast<unsigned short>(2));
    CHECK_EQ(p_ui.get(), 3u);
    CHECK_EQ(p_ul.get(), 4ul);
    CHECK_EQ(p_ull.get(), 5ull);

    reg.applyRaw(one("ui", "4000000000"));
    CHECK_EQ(p_ui.get(), 4000000000u);
    // negatives rejected -> previous value preserved
    reg.applyRaw(one("ui", "-1"));
    CHECK_EQ(p_ui.get(), 4000000000u);
}

TEST(declare_and_get_floating) {
    Registry reg;
    auto p_d = reg.declare<double>("d", 1.5);
    auto p_f = reg.declare<float>("f", 2.5f);
    CHECK_EQ(p_d.get(), 1.5);
    CHECK_EQ(p_f.get(), 2.5f);
    reg.applyRaw(one("d", "3.25"));
    reg.applyRaw(one("f", "0.5"));
    CHECK_EQ(p_d.get(), 3.25);
    CHECK_EQ(p_f.get(), 0.5f);
}

TEST(declare_and_get_string) {
    Registry reg;
    auto p = reg.declare<std::string>("name", std::string("default"));
    CHECK_EQ(p.get(), std::string("default"));
    reg.applyRaw(one("name", "hello world"));
    CHECK_EQ(p.get(), std::string("hello world"));
    // empty string is a valid value
    reg.applyRaw(one("name", ""));
    CHECK_EQ(p.get(), std::string(""));
}

TEST(declare_and_get_wstring) {
    Registry reg;
    auto p = reg.declare<std::wstring>("w", std::wstring(L"start"));
    CHECK(p.get() == std::wstring(L"start"));
    // UTF-8 input with non-ASCII round-trips through the from-scratch converter.
    reg.applyRaw(one("w", "w\xC3\xA9\xE4\xB8\xAD")); // "wé中" in UTF-8
    CHECK(p.get() == std::wstring(L"wé中"));
}

TEST(declare_and_get_enum) {
    // register names once (per-enum global, before concurrent use)
    EnumNames<Mode>::register_name("off", Mode::Off);
    EnumNames<Mode>::register_name("low", Mode::Low);
    EnumNames<Mode>::register_name("high", Mode::High);

    Registry reg;
    auto p = reg.declare<Mode>("mode", Mode::Off);
    CHECK(p.get() == Mode::Off);
    // accept by name
    reg.applyRaw(one("mode", "high"));
    CHECK(p.get() == Mode::High);
    // accept by underlying integer
    reg.applyRaw(one("mode", "1"));
    CHECK(p.get() == Mode::Low);
}

TEST(declare_and_get_custom_type_via_converter) {
    Registry reg;
    auto p = reg.declare<Duration>("timeout", Duration{5000});
    CHECK_EQ(p.get().ms, 5000L);
    auto r = reg.applyRaw(one("timeout", "250"));
    CHECK(r.published);
    CHECK_EQ(p.get().ms, 250L);
    // applying the equal value fires no change
    auto r2 = reg.applyRaw(one("timeout", "250"));
    CHECK(!r2.published);
    CHECK_EQ(r2.changed, static_cast<std::size_t>(0));
}

TEST(subscribe_delivers_correct_value_for_each_type) {
    // The type-erased dispatch (function<void(const void*)> reinterpreted to
    // const T&) is per-instantiation. Verify a callback receives the correct
    // NEW value for non-int types: bool, double, string, wstring, enum, custom.
    EnumNames<Mode>::register_name("off", Mode::Off);
    EnumNames<Mode>::register_name("low", Mode::Low);
    EnumNames<Mode>::register_name("high", Mode::High);

    Registry reg;
    auto pb = reg.declare<bool>("b", false);
    auto pd = reg.declare<double>("d", 1.0);
    auto ps = reg.declare<std::string>("s", std::string("x"));
    auto pw = reg.declare<std::wstring>("w", std::wstring(L"x"));
    auto pm = reg.declare<Mode>("m", Mode::Off);
    auto pt = reg.declare<Duration>("t", Duration{0});

    bool got_b = false;
    double got_d = 0.0;
    std::string got_s;
    std::wstring got_w;
    Mode got_m = Mode::Off;
    Duration got_t{-1};

    auto sb = pb.subscribe([&](const bool& v) { got_b = v; });
    auto sd = pd.subscribe([&](const double& v) { got_d = v; });
    auto ss = ps.subscribe([&](const std::string& v) { got_s = v; });
    auto sw = pw.subscribe([&](const std::wstring& v) { got_w = v; });
    auto sm = pm.subscribe([&](const Mode& v) { got_m = v; });
    auto st = pt.subscribe([&](const Duration& v) { got_t = v; });

    reg.applyRaw(one("b", "true"));
    reg.applyRaw(one("d", "3.5"));
    reg.applyRaw(one("s", "hello"));
    reg.applyRaw(one("w", "w\xC3\xA9\xE4\xB8\xAD")); // "wé中"
    reg.applyRaw(one("m", "high"));
    reg.applyRaw(one("t", "250"));

    CHECK_EQ(got_b, true);
    CHECK_EQ(got_d, 3.5);
    CHECK_EQ(got_s, std::string("hello"));
    CHECK(got_w == std::wstring(L"wé中"));
    CHECK(got_m == Mode::High);
    CHECK_EQ(got_t.ms, 250L);
}

TEST(enum_invalid_input_preserves_previous_value) {
    // An unregistered enum name that is not a valid integer must fail conversion
    // and preserve the previous value, recording an error.
    EnumNames<Mode>::register_name("off", Mode::Off);
    EnumNames<Mode>::register_name("low", Mode::Low);
    EnumNames<Mode>::register_name("high", Mode::High);

    Registry reg;
    auto p = reg.declare<Mode>("mode", Mode::Off);
    reg.applyRaw(one("mode", "high"));
    CHECK(p.get() == Mode::High);
    // bogus name (not registered, not an integer) -> conversion throws
    auto bad = reg.applyRaw(one("mode", "bogus"));
    CHECK(!bad.published);
    CHECK_EQ(bad.errors.size(), static_cast<std::size_t>(1));
    CHECK(p.get() == Mode::High); // previous value preserved
}

TEST(full_snapshot_resets_wstring_and_enum_to_default) {
    // Full-snapshot reset (DESIGN §6 step 3) must produce the correct declared
    // default for from-scratch wstring and enum converters, not just int/string.
    EnumNames<Mode>::register_name("off", Mode::Off);
    EnumNames<Mode>::register_name("low", Mode::Low);
    EnumNames<Mode>::register_name("high", Mode::High);

    Registry reg;
    auto w = reg.declare<std::wstring>("w", std::wstring(L"def"));
    auto m = reg.declare<Mode>("m", Mode::Low);
    // move both away from their defaults
    RawUpdate init;
    init.values = {{"w", "changed"}, {"m", "high"}};
    reg.applyRaw(init);
    CHECK(w.get() == std::wstring(L"changed"));
    CHECK(m.get() == Mode::High);
    // full snapshot with no keys resets everything to declared defaults
    RawUpdate empty_full;
    empty_full.full = true;
    auto r = reg.applyRaw(empty_full);
    CHECK(r.published);
    CHECK(w.get() == std::wstring(L"def"));
    CHECK(m.get() == Mode::Low);
}

TEST(default_values_are_returned_before_any_update) {
    Registry reg;
    auto a = reg.declare<int>("a", 77);
    auto b = reg.declare<std::string>("b", std::string("xyz"));
    auto c = reg.declare<bool>("c", true);
    CHECK_EQ(a.get(), 77);
    CHECK_EQ(b.get(), std::string("xyz"));
    CHECK_EQ(c.get(), true);
}

PARAMREG_TEST_MAIN()
