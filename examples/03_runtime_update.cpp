// 03_runtime_update.cpp
//
// Update parameter values at runtime through the bundled InMemoryProvider,
// showing both a partial update (set) and a full snapshot (publishSnapshot),
// with hot-path reads reflecting the new values without any restart.
//
// Build (CMake target: example_03_runtime_update), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude -Iproviders
//   examples/03_runtime_update.cpp -o ex03
//   ./ex03

#include <inmemory/InMemoryProvider.hpp>
#include <iostream>
#include <memory>
#include <paramreg/paramreg.hpp>
#include <string>

int main() {
    paramreg::Registry reg;

    auto workers = reg.declare<int>("pool.workers", 4);
    auto host = reg.declare<std::string>("pool.host", "localhost");
    auto retry = reg.declare<bool>("pool.retry", false);

    // Attach an in-memory provider. attach() calls provider->start() and wires
    // its sink to Registry::applyRaw, so any set()/publishSnapshot() flows in.
    auto provider = std::make_shared<paramreg::InMemoryProvider>();
    reg.attach(provider);

    std::cout << "initial: workers=" << workers.get() << " host=" << host.get()
              << " retry=" << std::boolalpha << retry.get() << "\n";

    // ---- Partial update: only touches the keys we set; others untouched. ----
    provider->set("pool.workers", "16");
    provider->set("pool.retry", "yes");

    std::cout << "after partial: workers=" << workers.get() << " host=" << host.get()
              << " retry=" << retry.get() << "\n";

    if (workers.get() != 16) return 1;
    if (host.get() != "localhost") return 1; // untouched by the partial update
    if (retry.get() != true) return 1;

    // ---- Full snapshot: the store holds only what we've set(); any declared
    //      parameter NOT present resets to its declared default. Here the store
    //      contains pool.workers and pool.retry but NOT pool.host, so host
    //      stays at its default; we also change host via the store first. ----
    provider->set("pool.host", "db.internal"); // partial: now in the store too
    provider->publishSnapshot();               // full snapshot of the store

    std::cout << "after snapshot: workers=" << workers.get() << " host=" << host.get()
              << " retry=" << retry.get() << "\n";

    if (workers.get() != 16) return 1;
    if (host.get() != "db.internal") return 1;
    if (retry.get() != true) return 1;

    // ---- Demonstrate reset-to-default via a full snapshot: erase() drops a
    //      key from the store and pushes a full snapshot, so pool.workers
    //      (now absent) reverts to its declared default of 4. ----
    provider->erase("pool.workers");

    std::cout << "after erase(pool.workers): workers=" << workers.get() << " (reset to default)\n";

    if (workers.get() != 4) return 1;

    std::cout << "03_runtime_update: OK\n";
    return 0;
}
