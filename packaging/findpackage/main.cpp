// find_package consumer smoke test for an INSTALLED paramreg package.
//
// This is consumed via `find_package(paramreg CONFIG REQUIRED)` against a
// staged install prefix (CMAKE_PREFIX_PATH), so it exercises the generated
// paramregConfig.cmake / paramregTargets.cmake and the INSTALL_INTERFACE
// include dirs — NOT a from-source rebuild. Exits non-zero on any mismatch so
// CTest / CI can gate on it.
#include <inmemory/InMemoryProvider.hpp>
#include <iostream>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <string>

int main() {
    paramreg::Registry reg;

    auto timeout = reg.declare<int>("net.timeout_ms", 3000, [](const int& v) { return v > 0; });
    auto name = reg.declare<std::string>("service.name", "svc");

    if (timeout.get() != 3000 || name.get() != "svc") {
        std::cerr << "FAIL: unexpected defaults\n";
        return 1;
    }

    int fired = 0;
    auto sub = timeout.subscribe([&](const int& v) {
        std::cout << "timeout changed -> " << v << "\n";
        ++fired;
    });

    // Exercise the bundled provider target (paramreg::providers) too.
    auto provider = std::make_shared<paramreg::InMemoryProvider>();
    reg.attach(provider);
    provider->set("net.timeout_ms", "5000");

    if (timeout.get() != 5000 || fired != 1) {
        std::cerr << "FAIL: update/subscription not applied\n";
        return 1;
    }

    std::cout << "paramreg find_package consumer: PASS\n";
    return 0;
}
