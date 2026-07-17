// -----------------------------------------------------------------------------
// example_adapter_usage.cpp
//
// Demonstrates the "format adapters live OUTSIDE the core" design:
//   1. A JSON document and a flat/INI document are each parsed by an adapter
//      into a flat, dotted key -> string map.
//   2. Those maps become paramreg::RawUpdate::values and are pushed through an
//      InMemoryProvider into a Registry (exactly how a real provider would feed
//      the core).
//   3. We read the resulting typed parameter values back and print them.
//
// The core never sees JSON or INI — only key/string pairs. Formats are optional,
// pluggable adapters.
//
// Build (CMake target: example_adapter_usage), or standalone (compiles and runs
// under both -std=c++17 and -std=c++20):
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude -Iproviders -Iadapters
//   adapters/example_adapter_usage.cpp -o example_adapter_usage
//   ./example_adapter_usage
// -----------------------------------------------------------------------------

#include <flat/FlatAdapter.hpp>
#include <inmemory/InMemoryProvider.hpp>
#include <iostream>
#include <json/JsonAdapter.hpp>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <string>

namespace fadapt = paramreg::adapters::flat;
namespace jadapt = paramreg::adapters::json;

// Feed a flattened key/value list into a provider as individual set() calls.
// (A real provider would ingest the whole map; set() per key keeps the example
// simple and still exercises the core's partial-update path.)
static void feed(paramreg::InMemoryProvider& prov,
                 const std::vector<std::pair<std::string, std::string>>& kvs) {
    for (const auto& kv : kvs) {
        prov.set(kv.first, kv.second);
    }
}

int main() {
    paramreg::Registry reg;

    // ---- declare typed parameters (defaults shown) --------------------------
    auto net_timeout = reg.declare<int>("net.timeout_ms", 1000);
    auto net_retries = reg.declare<int>("net.retries", 0);
    auto net_tls = reg.declare<bool>("net.tls", false);
    auto log_level = reg.declare<std::string>("log.level", "info");
    auto log_rate = reg.declare<double>("log.sample_rate", 0.0);
    auto server0 = reg.declare<std::string>("servers.0", "");
    auto server1 = reg.declare<std::string>("servers.1", "");
    auto feature = reg.declare<std::string>("feature.name", "none");

    // ---- attach an in-memory provider (its sink is wired to applyRaw) -------
    auto provider = std::make_shared<paramreg::InMemoryProvider>();
    reg.attach(provider);

    std::cout << "=== defaults ===\n";
    std::cout << "net.timeout_ms  = " << net_timeout.get() << "\n";
    std::cout << "net.retries     = " << net_retries.get() << "\n";
    std::cout << "net.tls         = " << (net_tls.get() ? "true" : "false") << "\n";
    std::cout << "log.level       = " << log_level.get() << "\n";
    std::cout << "log.sample_rate = " << log_rate.get() << "\n";
    std::cout << "servers.0       = " << server0.get() << "\n";
    std::cout << "servers.1       = " << server1.get() << "\n";
    std::cout << "feature.name    = " << feature.get() << "\n";

    // ---- 1) JSON document -> flattened dotted keys --------------------------
    const std::string json_doc = R"({
        "net": { "timeout_ms": 3000, "retries": 5, "tls": true },
        "servers": ["alpha", "beta"]
    })";

    auto json_kvs = jadapt::parse(json_doc);
    std::cout << "\n=== JSON adapter produced (dotted keys) ===\n";
    for (const auto& kv : json_kvs) {
        std::cout << "  " << kv.first << " = " << kv.second << "\n";
    }
    feed(*provider, json_kvs);

    // ---- 2) Flat / INI document -> flattened dotted keys --------------------
    const std::string flat_doc =
        "# logging configuration\n"
        "[log]\n"
        "level = debug          ; inline comment\n"
        "sample_rate = 0.25\n"
        "\n"
        "[feature]\n"
        "name = \"fast path\"    # quoted, preserves the space\n";

    auto flat_kvs = fadapt::parse(flat_doc);
    std::cout << "\n=== Flat adapter produced (dotted keys) ===\n";
    for (const auto& kv : flat_kvs) {
        std::cout << "  " << kv.first << " = " << kv.second << "\n";
    }
    feed(*provider, flat_kvs);

    // ---- read the resulting typed values back -------------------------------
    std::cout << "\n=== resolved parameter values (typed) ===\n";
    std::cout << "net.timeout_ms  = " << net_timeout.get() << "  (int)\n";
    std::cout << "net.retries     = " << net_retries.get() << "  (int)\n";
    std::cout << "net.tls         = " << (net_tls.get() ? "true" : "false") << "  (bool)\n";
    std::cout << "log.level       = " << log_level.get() << "  (string)\n";
    std::cout << "log.sample_rate = " << log_rate.get() << "  (double)\n";
    std::cout << "servers.0       = " << server0.get() << "  (string)\n";
    std::cout << "servers.1       = " << server1.get() << "  (string)\n";
    std::cout << "feature.name    = '" << feature.get() << "'  (string)\n";

    // ---- basic sanity checks (fail loudly if the wiring is wrong) -----------
    bool ok = true;
    ok &= (net_timeout.value() == 3000);
    ok &= (net_retries.value() == 5);
    ok &= (net_tls.value() == true);
    ok &= (log_level.value() == "debug");
    ok &= (server0.value() == "alpha");
    ok &= (server1.value() == "beta");
    ok &= (feature.value() == "fast path"); // space preserved by quoting

    std::cout << "\n=== checks: " << (ok ? "PASS" : "FAIL") << " ===\n";
    return ok ? 0 : 1;
}
