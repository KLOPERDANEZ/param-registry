// Coverage: validators (rejection preserves previous value), runtime update
// without restart, conversion failure preserves previous value, full snapshot
// resets absent params to default, partial update leaves others untouched,
// atomic batch (AllOrNothing rollback vs BestEffort partial apply).

#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>

using namespace paramreg;

static RawUpdate one(const std::string& k, const std::string& v, bool full = false) {
    RawUpdate u;
    u.full = full;
    u.values.emplace_back(k, v);
    return u;
}

TEST(runtime_update_without_restart) {
    Registry reg;
    auto p = reg.declare<int>("x", 1);
    CHECK_EQ(p.get(), 1);
    for (int i = 2; i <= 5; ++i) {
        reg.applyRaw(one("x", std::to_string(i)));
        CHECK_EQ(p.get(), i);
    }
}

TEST(validator_rejection_preserves_previous_value) {
    Registry reg;
    auto p = reg.declare<int>("pos", 10, [](const int& v) { return v > 0; });
    CHECK_EQ(p.get(), 10);
    // valid update accepted
    auto ok = reg.applyRaw(one("pos", "42"));
    CHECK(ok.published);
    CHECK_EQ(p.get(), 42);
    // invalid update rejected -> previous value preserved, error recorded
    auto bad = reg.applyRaw(one("pos", "-3"));
    CHECK(!bad.published);
    CHECK_EQ(bad.changed, static_cast<std::size_t>(0));
    CHECK_EQ(bad.errors.size(), static_cast<std::size_t>(1));
    CHECK_EQ(p.get(), 42);
}

TEST(conversion_failure_preserves_previous_value) {
    Registry reg;
    auto p = reg.declare<int>("n", 7);
    reg.applyRaw(one("n", "100"));
    CHECK_EQ(p.get(), 100);
    // not a number -> conversion throws -> preserved, error recorded
    auto bad = reg.applyRaw(one("n", "not-a-number"));
    CHECK(!bad.published);
    CHECK_EQ(bad.errors.size(), static_cast<std::size_t>(1));
    CHECK_EQ(p.get(), 100);
}

TEST(unknown_key_is_error_but_not_fatal) {
    Registry reg;
    auto p = reg.declare<int>("known", 1);
    auto r = reg.applyRaw(one("does_not_exist", "5"));
    CHECK(!r.published);
    CHECK_EQ(r.errors.size(), static_cast<std::size_t>(1));
    CHECK_EQ(p.get(), 1);
}

TEST(partial_update_leaves_others_untouched) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2);
    auto c = reg.declare<int>("c", 3);
    RawUpdate u; // partial (full=false)
    u.values.emplace_back("b", "20");
    reg.applyRaw(u);
    CHECK_EQ(a.get(), 1);
    CHECK_EQ(b.get(), 20);
    CHECK_EQ(c.get(), 3);
}

TEST(full_snapshot_resets_absent_params_to_default) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2);
    // move both away from defaults
    RawUpdate init;
    init.values = {{"a", "11"}, {"b", "22"}};
    reg.applyRaw(init);
    CHECK_EQ(a.get(), 11);
    CHECK_EQ(b.get(), 22);
    // full snapshot mentioning only "a" -> "b" resets to its default
    RawUpdate snap;
    snap.full = true;
    snap.values.emplace_back("a", "111");
    auto r = reg.applyRaw(snap);
    CHECK(r.published);
    CHECK_EQ(a.get(), 111);
    CHECK_EQ(b.get(), 2); // reset to default
}

TEST(full_snapshot_with_no_keys_resets_everything) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<std::string>("b", std::string("def"));
    reg.applyRaw([] {
        RawUpdate u;
        u.values = {{"a", "9"}, {"b", "changed"}};
        return u;
    }());
    CHECK_EQ(a.get(), 9);
    CHECK_EQ(b.get(), std::string("changed"));
    RawUpdate empty_full;
    empty_full.full = true; // no values at all
    reg.applyRaw(empty_full);
    CHECK_EQ(a.get(), 1);
    CHECK_EQ(b.get(), std::string("def"));
}

TEST(all_or_nothing_rolls_back_on_any_failure) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2, [](const int& v) { return v < 100; });
    RawUpdate u;
    u.values = {{"a", "50"}, {"b", "999"}}; // b fails validation
    auto r = reg.applyRaw(u, ApplyPolicy::AllOrNothing);
    CHECK(!r.published);
    CHECK_EQ(r.changed, static_cast<std::size_t>(0));
    // BOTH preserved (a not applied despite being valid)
    CHECK_EQ(a.get(), 1);
    CHECK_EQ(b.get(), 2);
}

TEST(all_or_nothing_applies_when_all_succeed) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2, [](const int& v) { return v < 100; });
    RawUpdate u;
    u.values = {{"a", "50"}, {"b", "60"}};
    auto r = reg.applyRaw(u, ApplyPolicy::AllOrNothing);
    CHECK(r.published);
    CHECK_EQ(r.changed, static_cast<std::size_t>(2));
    CHECK_EQ(a.get(), 50);
    CHECK_EQ(b.get(), 60);
}

TEST(best_effort_applies_valid_keeps_invalid) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2, [](const int& v) { return v < 100; });
    RawUpdate u;
    u.values = {{"a", "50"}, {"b", "999"}}; // b invalid
    auto r = reg.applyRaw(u, ApplyPolicy::BestEffort);
    CHECK(r.published); // a changed
    CHECK_EQ(r.changed, static_cast<std::size_t>(1));
    CHECK_EQ(r.errors.size(), static_cast<std::size_t>(1));
    CHECK_EQ(a.get(), 50); // applied
    CHECK_EQ(b.get(), 2);  // preserved
}

TEST(all_or_nothing_rolls_back_on_conversion_failure) {
    // AllOrNothing must also abort when a KNOWN key fails CONVERSION (throw),
    // not only on validator rejection: the valid key must not be applied.
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2);
    RawUpdate u;
    u.values = {{"a", "50"}, {"b", "not-a-number"}}; // b fails conversion
    auto r = reg.applyRaw(u, ApplyPolicy::AllOrNothing);
    CHECK(!r.published);
    CHECK_EQ(r.changed, static_cast<std::size_t>(0));
    CHECK_EQ(r.errors.size(), static_cast<std::size_t>(1));
    // BOTH preserved: the valid "a" must roll back too.
    CHECK_EQ(a.get(), 1);
    CHECK_EQ(b.get(), 2);
}

TEST(all_or_nothing_unknown_key_does_not_abort_valid_keys) {
    // DESIGN §6: unknown keys are recorded as errors but never abort a batch.
    // A valid known key alongside an unknown key must still be published.
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    RawUpdate u;
    u.values = {{"a", "50"}, {"nope", "5"}}; // "nope" is unknown
    auto r = reg.applyRaw(u, ApplyPolicy::AllOrNothing);
    CHECK(r.published); // valid key applied
    CHECK_EQ(r.changed, static_cast<std::size_t>(1));
    CHECK_EQ(r.errors.size(), static_cast<std::size_t>(1)); // unknown recorded
    CHECK_EQ(a.get(), 50);                                  // valid key published
}

PARAMREG_TEST_MAIN()
