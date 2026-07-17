// -----------------------------------------------------------------------------
// 07_extra_types.cpp
//
// Opt-in converter extensions: std::chrono durations and standard containers
// populated from a delimited string. These live in separate headers that are
// NOT pulled in by <paramreg/paramreg.hpp> — you include them only when needed,
// and they add support via Converter<T> specializations without touching core.
//
// Build (CMake target: example_07_extra_types), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude examples/07_extra_types.cpp -o ex07
//   ./ex07
// -----------------------------------------------------------------------------
#include <chrono>
#include <iostream>
#include <map>
#include <paramreg/ext/chrono.hpp>     // Converter<std::chrono::duration<...>>
#include <paramreg/ext/containers.hpp> // Converter<vector/set/map/...>
#include <paramreg/paramreg.hpp>
#include <string>
#include <vector>

using namespace std::chrono_literals;
namespace ch = std::chrono;

template <class T>
static void print_vec(const char* label, const std::vector<T>& v) {
    std::cout << label;
    for (std::size_t i = 0; i < v.size(); ++i) std::cout << (i ? ", " : " ") << v[i];
    std::cout << "\n";
}

int main() {
    paramreg::Registry reg;

    // Duration-typed parameter with a validator (reject non-positive timeouts).
    auto timeout = reg.declare<ch::milliseconds>("net.timeout", 500ms,
                                                 [](const ch::milliseconds& d) { return d > 0ms; });

    // Container-typed parameters filled from a delimited string.
    auto ports = reg.declare<std::vector<int>>("net.ports", std::vector<int>{80, 443});
    auto limits = reg.declare<std::map<std::string, int>>("limits", {});

    std::cout << "=== defaults ===\n";
    std::cout << "net.timeout = " << timeout.get().count() << "ms\n";
    print_vec("net.ports =", ports.get());

    // A group subscription: fires once per apply, listing the changed keys.
    auto sub = reg.subscribeGroup("net", [](const paramreg::ChangeSet& cs) {
        std::cout << "[changed under net]:";
        for (const auto& k : cs.keys()) std::cout << " " << k;
        std::cout << "\n";
    });

    // Runtime update: strings from any source (file, Consul, network) get parsed
    // by the extension converters at apply time.
    reg.applyRaw(paramreg::RawUpdate{{
                                         {"net.timeout", "2s"},          // -> 2000ms
                                         {"net.ports", "80, 443, 8080"}, // -> {80,443,8080}
                                         {"limits", "cpu=4, mem=16, io=2"},
                                     },
                                     /*full=*/false});

    std::cout << "\n=== after update ===\n";
    std::cout << "net.timeout = " << timeout.get().count() << "ms\n";
    print_vec("net.ports =", ports.get());
    std::cout << "limits = ";
    for (const auto& kv : limits.get()) std::cout << kv.first << ":" << kv.second << "  ";
    std::cout << "\n";

    // Validation failure preserves the previous value (timeout stays 2000ms).
    reg.applyRaw(paramreg::RawUpdate{{{"net.timeout", "-5s"}}, false});
    std::cout << "\nafter rejected '-5s': net.timeout = " << timeout.get().count()
              << "ms (unchanged)\n";

    bool ok = timeout.value() == 2000ms && ports.value() == std::vector<int>({80, 443, 8080}) &&
              limits.value().at("cpu") == 4;
    std::cout << "\n=== checks: " << (ok ? "PASS" : "FAIL") << " ===\n";
    return ok ? 0 : 1;
}
