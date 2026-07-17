// Coverage: LayeredProvider — precedence (high overrides low), non-overlapping
// keys union, high-priority partial override after start, low-layer full drop
// reflected in merge, stop() fan-out disables children, deterministic ordering.

#include <inmemory/InMemoryProvider.hpp>
#include <layered/LayeredProvider.hpp>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>
#include <vector>

using namespace paramreg;

TEST(layered_precedence_high_overrides_low) {
    auto low = std::make_shared<InMemoryProvider>();
    auto high = std::make_shared<InMemoryProvider>();

    Registry reg;
    auto host = reg.declare<std::string>("host", std::string("default"));

    // Pre-populate BEFORE attach so the initial merged snapshot carries them.
    // InMemoryProvider stores values even before start(), so start() alone won't
    // re-emit them; instead we set after attach to drive updates.
    auto layered =
        std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low, high});
    reg.attach(layered);

    low->set("host", "low-host");
    CHECK_EQ(host.get(), std::string("low-host"));
    high->set("host", "high-host");
    CHECK_EQ(host.get(), std::string("high-host")); // high wins
}

TEST(layered_non_overlapping_keys_union) {
    auto low = std::make_shared<InMemoryProvider>();
    auto high = std::make_shared<InMemoryProvider>();

    Registry reg;
    auto a = reg.declare<std::string>("a", std::string("da"));
    auto b = reg.declare<std::string>("b", std::string("db"));

    auto layered =
        std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low, high});
    reg.attach(layered);

    low->set("a", "from-low");
    high->set("b", "from-high");
    CHECK_EQ(a.get(), std::string("from-low"));
    CHECK_EQ(b.get(), std::string("from-high"));
}

TEST(layered_high_partial_override_after_start) {
    auto low = std::make_shared<InMemoryProvider>();
    auto high = std::make_shared<InMemoryProvider>();

    Registry reg;
    auto k = reg.declare<std::string>("k", std::string("d"));

    auto layered =
        std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low, high});
    reg.attach(layered);

    low->set("k", "low");
    CHECK_EQ(k.get(), std::string("low"));
    // A partial update from the high layer must still override.
    high->set("k", "high");
    CHECK_EQ(k.get(), std::string("high"));
}

TEST(layered_low_full_drop_reflected) {
    auto low = std::make_shared<InMemoryProvider>();
    auto high = std::make_shared<InMemoryProvider>();

    Registry reg;
    auto x = reg.declare<std::string>("x", std::string("dx"));
    auto y = reg.declare<std::string>("y", std::string("dy"));

    auto layered =
        std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low, high});
    reg.attach(layered);

    low->set("x", "lx");
    low->set("y", "ly");
    high->set("x", "hx"); // high overrides x
    CHECK_EQ(x.get(), std::string("hx"));
    CHECK_EQ(y.get(), std::string("ly"));

    // Low layer drops y via a full snapshot (erase pushes a full snapshot of the
    // remaining store, which no longer contains y). x still set by high layer.
    low->erase("y");
    CHECK_EQ(x.get(), std::string("hx")); // high still wins
    CHECK_EQ(y.get(), std::string("dy")); // y removed from low -> back to default
}

TEST(layered_stop_disables_children) {
    auto low = std::make_shared<InMemoryProvider>();
    auto high = std::make_shared<InMemoryProvider>();

    Registry reg;
    auto v = reg.declare<std::string>("v", std::string("d"));

    auto layered =
        std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low, high});
    reg.attach(layered);

    low->set("v", "one");
    CHECK_EQ(v.get(), std::string("one"));

    layered->stop();
    // After stop, a child set() must not reach the registry.
    low->set("v", "two");
    CHECK_EQ(v.get(), std::string("one")); // unchanged
    CHECK_NOTHROW(layered->stop());        // idempotent
}

TEST(layered_deterministic_ordering) {
    // Regardless of which layer fired last, equal layer states yield equal
    // merged snapshots. We verify the final value is fully determined by state.
    auto low = std::make_shared<InMemoryProvider>();
    auto high = std::make_shared<InMemoryProvider>();

    Registry reg;
    auto p = reg.declare<std::string>("p", std::string("d"));
    auto q = reg.declare<std::string>("q", std::string("d"));

    auto layered =
        std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low, high});
    reg.attach(layered);

    // Fire high first, then low.
    high->set("p", "hp");
    low->set("q", "lq");
    low->set("p", "lp"); // low cannot override high for p
    CHECK_EQ(p.get(), std::string("hp"));
    CHECK_EQ(q.get(), std::string("lq"));
}

TEST(layered_add_layer_after_start_throws) {
    auto low = std::make_shared<InMemoryProvider>();
    auto layered = std::make_shared<LayeredProvider>(std::vector<std::shared_ptr<IProvider>>{low});
    Registry reg;
    reg.attach(layered);
    CHECK_THROWS(layered->add_layer(std::make_shared<InMemoryProvider>()));
    layered->stop();
}

PARAMREG_TEST_MAIN()
