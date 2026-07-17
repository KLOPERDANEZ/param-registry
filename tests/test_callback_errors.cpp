// Coverage: a throwing subscriber callback does NOT roll back the published
// snapshot, does NOT stop sibling subscribers, and (when a handler is installed)
// routes (key, exception_ptr) to the handler; default (no handler) swallows.

#include <exception>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <stdexcept>
#include <string>
#include <vector>

using namespace paramreg;

static RawUpdate one(const std::string& k, const std::string& v) {
    RawUpdate u;
    u.values.emplace_back(k, v);
    return u;
}

TEST(throwing_callback_still_publishes_and_fires_siblings) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);

    std::string handler_key;
    std::string handler_msg;
    int handler_calls = 0;
    reg.setCallbackErrorHandler([&](const std::string& key, std::exception_ptr ep) {
        ++handler_calls;
        handler_key = key;
        try {
            if (ep) std::rethrow_exception(ep);
        } catch (const std::exception& e) {
            handler_msg = e.what();
        }
    });

    bool second_fired = false;
    auto s1 = p.subscribe([](const int&) { throw std::runtime_error("boom"); });
    auto s2 = p.subscribe([&](const int&) { second_fired = true; });

    auto r = reg.applyRaw(one("x", "5"));

    // (a) snapshot committed, not rolled back
    CHECK(r.published);
    CHECK_EQ(r.changed, static_cast<std::size_t>(1));
    CHECK_EQ(p.get(), 5);

    // (b) sibling subscriber still fired
    CHECK(second_fired);

    // (c) handler received the correct key and a rethrowable exception
    CHECK_EQ(handler_calls, 1);
    CHECK_EQ(handler_key, std::string("x"));
    CHECK_EQ(handler_msg, std::string("boom"));
}

TEST(no_handler_swallows_callback_exception_without_crash) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);
    bool second_fired = false;
    auto s1 = p.subscribe([](const int&) { throw std::runtime_error("boom"); });
    auto s2 = p.subscribe([&](const int&) { second_fired = true; });

    auto r = reg.applyRaw(one("x", "7"));
    CHECK(r.published);
    CHECK_EQ(p.get(), 7);
    CHECK(second_fired);
}

TEST(throwing_group_callback_routes_prefix_to_handler) {
    Registry reg;
    auto host = reg.declare<std::string>("db.host", std::string("a"));
    (void)host;

    std::string handler_key;
    int handler_calls = 0;
    reg.setCallbackErrorHandler([&](const std::string& key, std::exception_ptr) {
        ++handler_calls;
        handler_key = key;
    });

    auto sub =
        reg.subscribeGroup("db", [](const ChangeSet&) { throw std::runtime_error("group boom"); });

    auto r = reg.applyRaw(one("db.host", "b"));
    CHECK(r.published);
    CHECK_EQ(handler_calls, 1);
    CHECK_EQ(handler_key, std::string("db"));
}

TEST(handler_that_itself_throws_does_not_escape) {
    Registry reg;
    auto p = reg.declare<int>("x", 0);
    reg.setCallbackErrorHandler(
        [](const std::string&, std::exception_ptr) { throw std::runtime_error("handler boom"); });
    auto s = p.subscribe([](const int&) { throw std::runtime_error("cb boom"); });

    // applyRaw must not throw even though both callback and handler throw.
    CHECK_NOTHROW(reg.applyRaw(one("x", "3")));
    CHECK_EQ(p.get(), 3);
}

PARAMREG_TEST_MAIN()
