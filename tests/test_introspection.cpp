// Coverage: list()/snapshotValues()/contains()/valueOf() report current
// to_string values; nullopt/false for unknown names; values reflect applyRaw.

#include <algorithm>
#include <optional>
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

TEST(list_reports_all_params_with_current_values) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<std::string>("b", std::string("hello"));
    auto c = reg.declare<bool>("c", false);
    (void)a;
    (void)b;
    (void)c;

    reg.applyRaw(one("a", "42"));

    auto items = reg.list();
    CHECK_EQ(items.size(), static_cast<std::size_t>(3));

    auto value_of = [&](const std::string& name) -> std::string {
        for (const auto& v : items) {
            if (v.name == name) return v.value;
        }
        return "<none>";
    };
    CHECK_EQ(value_of("a"), std::string("42"));
    CHECK_EQ(value_of("b"), std::string("hello"));
    CHECK_EQ(value_of("c"), std::string("false"));
}

TEST(snapshot_values_maps_name_to_current_value) {
    Registry reg;
    auto x = reg.declare<int>("x", 0);
    auto y = reg.declare<int>("y", 0);
    (void)x;
    (void)y;
    reg.applyRaw(one("x", "5"));
    reg.applyRaw(one("y", "9"));

    auto m = reg.snapshotValues();
    REQUIRE(m.size() == 2);
    CHECK_EQ(m.at("x"), std::string("5"));
    CHECK_EQ(m.at("y"), std::string("9"));
}

TEST(contains_reflects_declared_names) {
    Registry reg;
    auto p = reg.declare<int>("known", 0);
    (void)p;
    CHECK(reg.contains("known"));
    CHECK(!reg.contains("unknown"));
}

TEST(value_of_returns_current_value_or_nullopt) {
    Registry reg;
    auto p = reg.declare<std::string>("name", std::string("init"));
    (void)p;

    auto v0 = reg.valueOf("name");
    REQUIRE(v0.has_value());
    CHECK_EQ(*v0, std::string("init"));

    reg.applyRaw(one("name", "changed"));
    auto v1 = reg.valueOf("name");
    REQUIRE(v1.has_value());
    CHECK_EQ(*v1, std::string("changed"));

    auto missing = reg.valueOf("does_not_exist");
    CHECK(!missing.has_value());
}

TEST(introspection_empty_registry) {
    Registry reg;
    CHECK(reg.list().empty());
    CHECK(reg.snapshotValues().empty());
    CHECK(!reg.contains("anything"));
    CHECK(!reg.valueOf("anything").has_value());
}

PARAMREG_TEST_MAIN()
