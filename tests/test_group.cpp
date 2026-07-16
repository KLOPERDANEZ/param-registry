// Coverage: hierarchical Group prefixing, nested groups, and that a Group
// declares under the accumulated dotted prefix.

#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>

using namespace paramreg;

static RawUpdate one(const std::string& k, const std::string& v) {
    RawUpdate u;
    u.values.emplace_back(k, v);
    return u;
}

TEST(group_prefixes_parameter_name) {
    Registry reg;
    Group net = reg.group("net");
    auto port = net.declare<int>("port", 8080);
    CHECK_EQ(port.name(), std::string("net.port"));
    CHECK_EQ(port.get(), 8080);
    // update via the fully-qualified key
    reg.applyRaw(one("net.port", "9090"));
    CHECK_EQ(port.get(), 9090);
}

TEST(nested_groups_accumulate_prefix) {
    Registry reg;
    Group net = reg.group("net");
    Group tls = net.group("tls");
    auto verify = tls.declare<bool>("verify", true);
    CHECK_EQ(verify.name(), std::string("net.tls.verify"));
    CHECK_EQ(tls.prefix(), std::string("net.tls"));
    reg.applyRaw(one("net.tls.verify", "false"));
    CHECK_EQ(verify.get(), false);
}

TEST(group_and_registry_share_namespace) {
    Registry reg;
    auto top = reg.declare<int>("top", 1);
    Group g = reg.group("sub");
    auto inner = g.declare<int>("top", 2); // "sub.top" distinct from "top"
    CHECK_EQ(top.name(), std::string("top"));
    CHECK_EQ(inner.name(), std::string("sub.top"));
    reg.applyRaw(one("top", "10"));
    CHECK_EQ(top.get(), 10);
    CHECK_EQ(inner.get(), 2); // unaffected
    reg.applyRaw(one("sub.top", "20"));
    CHECK_EQ(inner.get(), 20);
    CHECK_EQ(top.get(), 10); // unaffected
}

TEST(empty_prefix_group_does_not_prefix) {
    Registry reg;
    Group g = reg.group("");
    auto p = g.declare<int>("plain", 5);
    CHECK_EQ(p.name(), std::string("plain"));
}

PARAMREG_TEST_MAIN()
