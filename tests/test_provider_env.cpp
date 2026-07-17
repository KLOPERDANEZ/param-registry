// Coverage: EnvProvider — default_env_name policy, one-shot partial/full push
// wired through Registry::attach, custom mapper, idempotent stop().

#include <cstdlib>
#include <env/EnvProvider.hpp>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>
#include <vector>

using namespace paramreg;

namespace {

// Portable setenv helper for the test. Returns false if unavailable.
bool set_env(const char* name, const char* value) {
#if defined(_WIN32)
    return _putenv_s(name, value) == 0;
#else
    return ::setenv(name, value, 1) == 0;
#endif
}

} // namespace

TEST(env_default_env_name_policy) {
    EnvProvider::Options opts;
    opts.prefix = "PARAMREG_";
    CHECK_EQ(EnvProvider::default_env_name("server.port", opts),
             std::string("PARAMREG_SERVER_PORT"));
    CHECK_EQ(EnvProvider::default_env_name("a/b.c", opts), std::string("PARAMREG_A_B_C"));

    EnvProvider::Options no_upper;
    no_upper.uppercase = false;
    CHECK_EQ(EnvProvider::default_env_name("Host.Name", no_upper),
             std::string("PARAMREG_Host_Name"));
}

TEST(env_start_pushes_partial_update) {
    REQUIRE(set_env("PARAMREG_HOST", "example.com"));
    REQUIRE(set_env("PARAMREG_PORT", "8080"));

    Registry reg;
    auto host = reg.declare<std::string>("host", std::string("localhost"));
    auto port = reg.declare<int>("port", 80);
    auto other = reg.declare<int>("other", 5);

    auto prov =
        std::make_shared<EnvProvider>(std::vector<std::string>{"host", "port", "missing_key"});
    reg.attach(prov);

    CHECK_EQ(host.get(), std::string("example.com"));
    CHECK_EQ(port.get(), 8080);
    // partial update: params without env vars keep their default.
    CHECK_EQ(other.get(), 5);
}

TEST(env_full_resets_unmentioned) {
    REQUIRE(set_env("PARAMREG_ALPHA", "111"));

    Registry reg;
    auto alpha = reg.declare<int>("alpha", 1);
    auto beta = reg.declare<int>("beta", 2);

    // Pre-set beta via a separate partial apply so we can observe the reset.
    RawUpdate pre;
    pre.full = false;
    pre.values.emplace_back("beta", "99");
    reg.applyRaw(pre);
    CHECK_EQ(beta.get(), 99);

    EnvProvider::Options opts;
    opts.full = true;
    // beta has no env var; a full snapshot must reset it to its default.
    auto prov = std::make_shared<EnvProvider>(std::vector<std::string>{"alpha", "beta"}, opts);
    reg.attach(prov);

    CHECK_EQ(alpha.get(), 111);
    CHECK_EQ(beta.get(), 2); // reset to default by full snapshot
}

TEST(env_custom_mapper_overrides_policy) {
    REQUIRE(set_env("MY_CUSTOM_VAR", "custom"));

    Registry reg;
    auto val = reg.declare<std::string>("thing", std::string("default"));

    auto prov = std::make_shared<EnvProvider>(std::vector<std::string>{"thing"},
                                              [](const std::string& key) -> std::string {
                                                  (void)key;
                                                  return "MY_CUSTOM_VAR";
                                              });
    reg.attach(prov);

    CHECK_EQ(val.get(), std::string("custom"));
}

TEST(env_stop_is_idempotent) {
    REQUIRE(set_env("PARAMREG_Z", "1"));
    Registry reg;
    auto z = reg.declare<int>("z", 0);
    auto prov = std::make_shared<EnvProvider>(std::vector<std::string>{"z"});
    reg.attach(prov);
    CHECK_EQ(z.get(), 1);

    CHECK_NOTHROW(prov->stop());
    CHECK_NOTHROW(prov->stop());
    // Starting again after stop pushes again (env is static, no crash).
    CHECK_NOTHROW(prov->start([](const RawUpdate&) {}));
    CHECK_NOTHROW(prov->stop());
}

PARAMREG_TEST_MAIN()
