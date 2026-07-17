// 04_subscriptions.cpp
//
// Per-parameter and group subscriptions. Demonstrates:
//   - change-only firing (applying the same value fires no callback),
//   - group subscriptions receiving the changed keys under a prefix,
//   - RAII unsubscribe (destroying/reset()ing the token stops callbacks).
//
// Build (CMake target: example_04_subscriptions), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude examples/04_subscriptions.cpp -o
//   ex04
//   ./ex04

#include <iostream>
#include <paramreg/paramreg.hpp>
#include <string>
#include <vector>

namespace {

// Helper: build a partial RawUpdate from a single key/value.
paramreg::RawUpdate one(const std::string& k, const std::string& v) {
    paramreg::RawUpdate u;
    u.full = false;
    u.values.emplace_back(k, v);
    return u;
}

} // namespace

int main() {
    paramreg::Registry reg;

    auto level = reg.declare<int>("log.level", 1);
    auto tag = reg.declare<std::string>("log.tag", "app");
    auto enabled = reg.declare<bool>("log.enabled", true);

    int level_fires = 0;
    int last_level = -1;
    int group_fires = 0;
    std::vector<std::string> last_group_keys;

    // Per-parameter subscription: fires only when log.level actually changes.
    auto sub_level = level.subscribe([&](const int& v) {
        ++level_fires;
        last_level = v;
    });

    // Group subscription on the "log" prefix: fires once per apply if any
    // parameter under "log." changed, receiving the set of changed keys.
    auto sub_group = reg.subscribeGroup("log", [&](const paramreg::ChangeSet& cs) {
        ++group_fires;
        last_group_keys = cs.keys();
    });

    // Change log.level: both the per-param and the group callback fire.
    reg.applyRaw(one("log.level", "5"));
    if (level_fires != 1 || last_level != 5) return 1;
    if (group_fires != 1) return 1;

    // Apply the SAME value again: change detection suppresses all callbacks.
    reg.applyRaw(one("log.level", "5"));
    if (level_fires != 1) return 1; // unchanged: no per-param callback
    if (group_fires != 1) return 1; // unchanged: no group callback

    // Change a different key under "log.": the group fires, but the
    // per-parameter log.level subscription does NOT.
    reg.applyRaw(one("log.tag", "worker"));
    if (level_fires != 1) return 1; // log.level didn't change
    if (group_fires != 2) return 1; // log.tag is under "log."
    if (last_group_keys.size() != 1 || last_group_keys[0] != "log.tag") return 1;

    std::cout << "group callback last saw changed key: " << last_group_keys[0] << "\n";
    std::cout << "log.level subscription fired " << level_fires << " time(s)\n";

    // ---- RAII unsubscribe: explicitly drop the per-parameter subscription. ----
    // After unsubscribe() returns, the callback will not fire again.
    sub_level.unsubscribe();
    if (sub_level.active()) return 1;

    reg.applyRaw(one("log.level", "9"));
    if (level_fires != 1) return 1; // stayed at 1: subscription is gone
    if (group_fires != 3) return 1; // group still active, log.level changed

    // ---- RAII via scope exit: the group token unsubscribes on destruction. ----
    {
        int scoped_fires = 0;
        auto scoped = enabled.subscribe([&](const bool&) { ++scoped_fires; });
        reg.applyRaw(one("log.enabled", "false"));
        if (scoped_fires != 1) return 1;
        // `scoped` destructor runs here -> unsubscribes.
    }
    // Now toggling log.enabled again fires nothing for the (destroyed) sub.
    reg.applyRaw(one("log.enabled", "true"));

    std::cout << "04_subscriptions: OK\n";
    return 0;
}
