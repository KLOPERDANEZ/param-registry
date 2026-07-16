// Coverage: change-ONLY callbacks (equal value fires nothing, no version bump),
// per-parameter subscribe, group subscribe, RAII unsubscribe stops callbacks,
// unsubscribe from within a callback (no deadlock), reentrant apply from within
// a callback (no deadlock).

#include <memory>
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

TEST(per_parameter_subscribe_fires_on_change) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);
    std::vector<int> seen;
    auto sub = p.subscribe([&](const int& v) { seen.push_back(v); });
    reg.applyRaw(one("x", "5"));
    reg.applyRaw(one("x", "9"));
    REQUIRE(seen.size() == 2);
    CHECK_EQ(seen[0], 5);
    CHECK_EQ(seen[1], 9);
}

TEST(applying_equal_value_fires_nothing) {
    Registry reg;
    auto p = reg.declare<int>("x", 42);
    int calls = 0;
    auto sub = p.subscribe([&](const int&) { ++calls; });
    // apply the SAME value as the current one
    auto r = reg.applyRaw(one("x", "42"));
    CHECK(!r.published);
    CHECK_EQ(r.changed, static_cast<std::size_t>(0));
    CHECK_EQ(calls, 0);
    // a real change fires once
    auto r2 = reg.applyRaw(one("x", "43"));
    CHECK(r2.published);
    CHECK_EQ(calls, 1);
    // re-applying the new value again fires nothing
    auto r3 = reg.applyRaw(one("x", "43"));
    CHECK(!r3.published);
    CHECK_EQ(calls, 1);
}

TEST(equal_value_no_version_bump_observed_via_result) {
    // With no change, published=false and changed=0 across repeated equal applies.
    Registry reg;
    auto p = reg.declare<std::string>("s", std::string("v"));
    for (int i = 0; i < 3; ++i) {
        auto r = reg.applyRaw(one("s", "v"));
        CHECK(!r.published);
        CHECK_EQ(r.changed, static_cast<std::size_t>(0));
    }
    CHECK_EQ(p.get(), std::string("v"));
}

TEST(group_subscribe_fires_once_per_apply_with_changed_keys) {
    Registry reg;
    Group db = reg.group("db");
    auto host = db.declare<std::string>("host", std::string("localhost"));
    auto port = db.declare<int>("port", 5432);
    (void)host;
    (void)port;
    int group_calls = 0;
    std::vector<std::string> last_keys;
    auto sub = reg.subscribeGroup("db", [&](const ChangeSet& cs) {
        ++group_calls;
        last_keys = cs.keys();
    });
    // change both under db in one apply -> single group callback
    RawUpdate u;
    u.values = {{"db.host", "remote"}, {"db.port", "6000"}};
    reg.applyRaw(u);
    CHECK_EQ(group_calls, 1);
    CHECK_EQ(last_keys.size(), static_cast<std::size_t>(2));
}

TEST(group_subscribe_ignores_changes_outside_prefix) {
    Registry reg;
    auto db_host = reg.declare<std::string>("db.host", std::string("a"));
    auto other = reg.declare<int>("cache.size", 1);
    (void)db_host;
    (void)other;
    int calls = 0;
    auto sub = reg.subscribeGroup("db", [&](const ChangeSet&) { ++calls; });
    reg.applyRaw(one("cache.size", "2")); // not under db
    CHECK_EQ(calls, 0);
    reg.applyRaw(one("db.host", "b")); // under db
    CHECK_EQ(calls, 1);
}

TEST(group_subscribe_does_not_fire_on_no_op_apply) {
    // A group callback must NOT fire when an apply under its prefix produces no
    // actual value change (equal value).
    Registry reg;
    auto host = reg.declare<std::string>("db.host", std::string("localhost"));
    (void)host;
    int group_calls = 0;
    auto sub = reg.subscribeGroup("db", [&](const ChangeSet&) { ++group_calls; });
    // apply the SAME value under the prefix -> no change -> no group callback
    reg.applyRaw(one("db.host", "localhost"));
    CHECK_EQ(group_calls, 0);
    // a real change fires once
    reg.applyRaw(one("db.host", "remote"));
    CHECK_EQ(group_calls, 1);
}

TEST(group_subscribe_composes_group_prefix) {
    // Group::subscribeGroup must compose the Group's accumulated prefix with the
    // passed prefix: reg.group("db").subscribeGroup("tls", ...) matches keys
    // under "db.tls" only.
    Registry reg;
    auto tls_verify = reg.declare<bool>("db.tls.verify", true);
    auto db_host = reg.declare<std::string>("db.host", std::string("h"));
    (void)tls_verify;
    (void)db_host;
    int calls = 0;
    std::vector<std::string> keys;
    Group db = reg.group("db");
    auto sub = db.subscribeGroup("tls", [&](const ChangeSet& cs) {
        ++calls;
        keys = cs.keys();
    });
    // change a key under db but NOT under db.tls -> must not fire
    reg.applyRaw(one("db.host", "other"));
    CHECK_EQ(calls, 0);
    // change a key under db.tls -> fires once
    reg.applyRaw(one("db.tls.verify", "false"));
    CHECK_EQ(calls, 1);
    REQUIRE(keys.size() == 1);
    CHECK_EQ(keys[0], std::string("db.tls.verify"));
}

TEST(raii_unsubscribe_stops_callbacks) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);
    int calls = 0;
    {
        auto sub = p.subscribe([&](const int&) { ++calls; });
        reg.applyRaw(one("x", "1"));
        CHECK_EQ(calls, 1);
    } // sub destroyed here -> unsubscribed
    reg.applyRaw(one("x", "2"));
    CHECK_EQ(calls, 1); // no further callbacks
}

TEST(explicit_unsubscribe_is_idempotent) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);
    int calls = 0;
    auto sub = p.subscribe([&](const int&) { ++calls; });
    reg.applyRaw(one("x", "1"));
    CHECK_EQ(calls, 1);
    sub.unsubscribe();
    CHECK(!sub.active());
    sub.unsubscribe(); // idempotent, no crash
    reg.applyRaw(one("x", "2"));
    CHECK_EQ(calls, 1);
}

TEST(unsubscribe_from_within_callback_no_deadlock) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);
    int calls = 0;
    // Subscription token lives in a shared_ptr so the callback can reset it
    // from inside itself (destroy-from-own-callback path).
    auto holder = std::make_shared<Subscription>();
    *holder = p.subscribe([&, holder](const int&) {
        ++calls;
        holder->reset(); // self-unsubscribe from inside the callback
    });
    reg.applyRaw(one("x", "1")); // fires once, then unsubscribes
    CHECK_EQ(calls, 1);
    reg.applyRaw(one("x", "2")); // must not fire again
    CHECK_EQ(calls, 1);
}

TEST(reentrant_apply_from_within_callback_no_deadlock) {
    Registry reg;
    auto x = reg.declare<int>("x", 0);
    auto y = reg.declare<int>("y", 0);
    int x_calls = 0;
    // When x changes to a trigger value, re-enter applyRaw to set y.
    auto sub = x.subscribe([&](const int& v) {
        ++x_calls;
        if (v == 1) {
            reg.applyRaw(one("y", "100")); // reentrant apply: must not deadlock
        }
    });
    reg.applyRaw(one("x", "1"));
    CHECK_EQ(x_calls, 1);
    CHECK_EQ(y.get(), 100);
}

TEST(reentrant_apply_changing_own_parameter_no_deadlock) {
    // Callback re-enters applyRaw to change the very parameter it subscribes to.
    Registry reg;
    auto x = reg.declare<int>("x", 0);
    int calls = 0;
    auto sub = x.subscribe([&](const int& v) {
        ++calls;
        if (v == 1) {
            reg.applyRaw(one("x", "2")); // nested change of same param
        }
    });
    reg.applyRaw(one("x", "1"));
    // fires for 1, then nested fires for 2
    CHECK(calls >= 2);
    CHECK_EQ(x.get(), 2);
}

PARAMREG_TEST_MAIN()
