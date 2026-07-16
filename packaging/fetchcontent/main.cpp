// FetchContent consumer smoke test for paramreg.
//
// Declares a couple of typed parameters, reads them on the hot path, pushes a
// runtime update through the bundled in-memory provider, and verifies a
// subscription fires. Exits non-zero on any mismatch so CTest / CI can gate on
// it.
#include <inmemory/InMemoryProvider.hpp>
#include <iostream>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <string>

int main() {
    paramreg::Registry reg;

    auto timeout = reg.declare<int>("net.timeout_ms", 3000, [](const int& v) { return v > 0; });
    auto name = reg.declare<std::string>("service.name", "svc");

    // Hot-path read of declared defaults.
    if (timeout.get() != 3000 || name.get() != "svc") {
        std::cerr << "FAIL: unexpected defaults\n";
        return 1;
    }

    // Observe change events via a subscription.
    int fired = 0;
    auto sub = timeout.subscribe([&](const int& v) {
        std::cout << "timeout changed -> " << v << "\n";
        ++fired;
    });

    // Attach the bundled provider and push a runtime update.
    auto provider = std::make_shared<paramreg::InMemoryProvider>();
    reg.attach(provider);
    provider->set("net.timeout_ms", "5000");

    if (timeout.get() != 5000) {
        std::cerr << "FAIL: update not applied, got " << timeout.get() << "\n";
        return 1;
    }
    if (fired != 1) {
        std::cerr << "FAIL: subscription fired " << fired << " times\n";
        return 1;
    }

    // Validator must reject a bad value, preserving the previous one.
    provider->set("net.timeout_ms", "-1");
    if (timeout.get() != 5000) {
        std::cerr << "FAIL: invalid value was not rejected\n";
        return 1;
    }

    std::cout << "paramreg FetchContent consumer: PASS\n";
    return 0;
}
