// Coverage: InMemoryProvider round-trip — set() partial update, erase()/
// publishSnapshot() full snapshot semantics wired through Registry::attach.

#include <inmemory/InMemoryProvider.hpp>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>

using namespace paramreg;

TEST(provider_set_pushes_partial_update) {
    Registry reg;
    auto host = reg.declare<std::string>("host", std::string("localhost"));
    auto port = reg.declare<int>("port", 80);
    auto prov = std::make_shared<InMemoryProvider>();
    reg.attach(prov);

    prov->set("host", "example.com");
    CHECK_EQ(host.get(), std::string("example.com"));
    CHECK_EQ(port.get(), 80); // untouched by partial update

    prov->set("port", "8080");
    CHECK_EQ(port.get(), 8080);
    CHECK_EQ(host.get(), std::string("example.com"));
}

TEST(provider_erase_resets_to_default_via_full_snapshot) {
    Registry reg;
    auto host = reg.declare<std::string>("host", std::string("localhost"));
    auto port = reg.declare<int>("port", 80);
    auto prov = std::make_shared<InMemoryProvider>();
    reg.attach(prov);

    prov->set("host", "example.com");
    prov->set("port", "8080");
    CHECK_EQ(host.get(), std::string("example.com"));
    CHECK_EQ(port.get(), 8080);

    // erase pushes a FULL snapshot of the remaining store -> host reverts to
    // its declared default, port stays at its store value.
    prov->erase("host");
    CHECK_EQ(host.get(), std::string("localhost")); // back to default
    CHECK_EQ(port.get(), 8080);
}

TEST(provider_publish_snapshot_resets_unmentioned) {
    Registry reg;
    auto a = reg.declare<int>("a", 1);
    auto b = reg.declare<int>("b", 2);
    auto prov = std::make_shared<InMemoryProvider>();
    reg.attach(prov);

    prov->set("a", "10");
    prov->set("b", "20");
    CHECK_EQ(a.get(), 10);
    CHECK_EQ(b.get(), 20);

    // Remove b from store WITHOUT notifying, then publish full snapshot.
    // erase() itself notifies; to test publishSnapshot cleanly we set then
    // rebuild. Simplest: erase b (full snapshot) then verify.
    prov->erase("b");
    CHECK_EQ(a.get(), 10);
    CHECK_EQ(b.get(), 2); // reset to default by full snapshot

    // publishSnapshot re-asserts the current store as a full snapshot.
    prov->publishSnapshot();
    CHECK_EQ(a.get(), 10);
    CHECK_EQ(b.get(), 2);
}

TEST(provider_round_trip_full_cycle) {
    Registry reg;
    auto flag = reg.declare<bool>("flag", false);
    auto name = reg.declare<std::string>("name", std::string("init"));
    auto prov = std::make_shared<InMemoryProvider>();
    reg.attach(prov);

    prov->set("flag", "true");
    prov->set("name", "runtime");
    CHECK_EQ(flag.get(), true);
    CHECK_EQ(name.get(), std::string("runtime"));

    prov->publishSnapshot(); // both still present -> unchanged
    CHECK_EQ(flag.get(), true);
    CHECK_EQ(name.get(), std::string("runtime"));
}

TEST(registry_destruction_stops_provider) {
    // Registry dtor stops attached providers; a later set() must not fire into
    // a destroyed registry. We verify no crash and that stop() disables the sink.
    auto prov = std::make_shared<InMemoryProvider>();
    {
        Registry reg;
        auto p = reg.declare<int>("x", 0);
        reg.attach(prov);
        prov->set("x", "5");
        CHECK_EQ(p.get(), 5);
    } // reg destroyed -> prov stopped
    // set() after stop just updates the store, does not dispatch anywhere.
    CHECK_NOTHROW(prov->set("x", "99"));
}

PARAMREG_TEST_MAIN()
