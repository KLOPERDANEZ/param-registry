// Coverage: declare with ParamOptions{description,unit} and rangeOptions(lo,hi);
// list() reports description/unit; range validator rejects out-of-range applyRaw
// and accepts in-range; bounds captured into ParamOptions.

#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>
#include <vector>

using namespace paramreg;

static RawUpdate one(const std::string& k, const std::string& v) {
    RawUpdate u;
    u.values.emplace_back(k, v);
    return u;
}

static const Registry::ParamView* find(const std::vector<Registry::ParamView>& v,
                                       const std::string& name) {
    for (const auto& pv : v) {
        if (pv.name == name) return &pv;
    }
    return nullptr;
}

TEST(param_options_description_and_unit_reported_by_list) {
    Registry reg;
    ParamOptions<int> opts;
    opts.description = "request timeout";
    opts.unit = "ms";
    auto p = reg.declare<int>("timeout", 100, opts);
    (void)p;

    auto items = reg.list();
    const auto* view = find(items, "timeout");
    REQUIRE(view != nullptr);
    CHECK_EQ(view->description, std::string("request timeout"));
    CHECK_EQ(view->unit, std::string("ms"));
    CHECK_EQ(view->value, std::string("100"));
}

TEST(empty_param_options_declares_like_three_arg) {
    Registry reg;
    auto p = reg.declare<int>("x", 7, ParamOptions<int>{});
    CHECK_EQ(p.get(), 7);
    auto items = reg.list();
    const auto* view = find(items, "x");
    REQUIRE(view != nullptr);
    CHECK_EQ(view->description, std::string());
    CHECK_EQ(view->unit, std::string());
}

TEST(range_options_validator_rejects_out_of_range_and_accepts_in_range) {
    Registry reg;
    auto opts = rangeOptions<int>(1, 10);
    opts.description = "level";
    auto p = reg.declare<int>("level", 5, opts);

    // in-range applies
    auto r_ok = reg.applyRaw(one("level", "8"));
    CHECK(r_ok.published);
    CHECK_EQ(p.get(), 8);

    // out-of-range (too high) rejected: keeps previous value, records error
    auto r_hi = reg.applyRaw(one("level", "11"));
    CHECK(!r_hi.published);
    CHECK_EQ(p.get(), 8);
    REQUIRE(r_hi.errors.size() == 1);
    CHECK_EQ(r_hi.errors[0].first, std::string("level"));

    // out-of-range (too low) rejected
    auto r_lo = reg.applyRaw(one("level", "0"));
    CHECK(!r_lo.published);
    CHECK_EQ(p.get(), 8);

    // boundary values accepted (inclusive)
    auto r_min = reg.applyRaw(one("level", "1"));
    CHECK(r_min.published);
    CHECK_EQ(p.get(), 1);
    auto r_max = reg.applyRaw(one("level", "10"));
    CHECK(r_max.published);
    CHECK_EQ(p.get(), 10);
}

TEST(range_options_capture_bound_strings) {
    auto opts = rangeOptions<int>(2, 20);
    CHECK(opts.has_min);
    CHECK(opts.has_max);
    CHECK_EQ(opts.min_str, std::string("2"));
    CHECK_EQ(opts.max_str, std::string("20"));
    // The validator is functional independent of the registry.
    REQUIRE(static_cast<bool>(opts.validator));
    CHECK(opts.validator(2));
    CHECK(opts.validator(20));
    CHECK(!opts.validator(1));
    CHECK(!opts.validator(21));
}

TEST(bare_range_validator_usable_as_declare_validator) {
    Registry reg;
    auto p = reg.declare<double>("ratio", 0.5, range<double>(0.0, 1.0));
    auto ok = reg.applyRaw(one("ratio", "0.75"));
    CHECK(ok.published);
    auto bad = reg.applyRaw(one("ratio", "1.5"));
    CHECK(!bad.published);
    CHECK(p.get() > 0.74 && p.get() < 0.76);
}

TEST(param_options_via_group_declare) {
    Registry reg;
    Group net = reg.group("net");
    ParamOptions<int> opts;
    opts.description = "port number";
    opts.unit = "";
    auto port = net.declare<int>("port", 8080, opts);
    (void)port;
    auto items = reg.list();
    const auto* view = find(items, "net.port");
    REQUIRE(view != nullptr);
    CHECK_EQ(view->description, std::string("port number"));
    CHECK_EQ(view->value, std::string("8080"));
}

PARAMREG_TEST_MAIN()
