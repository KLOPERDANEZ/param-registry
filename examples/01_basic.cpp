// 01_basic.cpp
//
// Declare parameters of several built-in types with defaults and a validator,
// then read them via the hot path (get()) and print.
//
// Build (CMake target: example_01_basic), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude examples/01_basic.cpp -o ex01
//   ./ex01

#include <iostream>
#include <paramreg/paramreg.hpp>
#include <string>

int main() {
    paramreg::Registry reg;

    // Declare parameters of several types, each with a default value.
    auto max_conn = reg.declare<int>("max_connections", 128);
    auto host = reg.declare<std::string>("host", "localhost");
    auto verbose = reg.declare<bool>("verbose", false);

    // A parameter with a validator: the load factor must be in (0.0, 1.0].
    // The validator runs at apply() time; the declared default is trusted as-is.
    auto load_factor = reg.declare<double>("load_factor", 0.75,
                                           [](const double& v) { return v > 0.0 && v <= 1.0; });

    // Hot read path: get() returns a `const T&` into the current snapshot slot.
    // No provider is consulted, no conversion happens, no lock is taken.
    std::cout << "max_connections = " << max_conn.get() << "\n";
    std::cout << "host            = " << host.get() << "\n";
    std::cout << "verbose         = " << std::boolalpha << verbose.get() << "\n";
    std::cout << "load_factor     = " << load_factor.get() << "\n";

    // value() copies the value out; safe to hold past future updates.
    const int copied = max_conn.value();

    // Basic sanity checks so the example doubles as a smoke test.
    if (copied != 128) return 1;
    if (host.get() != "localhost") return 1;
    if (verbose.get() != false) return 1;
    if (load_factor.get() != 0.75) return 1;

    std::cout << "01_basic: OK\n";
    return 0;
}
