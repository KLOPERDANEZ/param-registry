// -----------------------------------------------------------------------------
// bench_paramreg.cpp
//
// Micro-benchmarks for the paramreg header-only library. NO external dependency:
// timing is std::chrono, and allocations are counted via replaced global
// operator new/delete (see bench_common.hpp).
//
// Measures:
//   (1) hot read path ns/op: Parameter<T>::get() for int / double / std::string
//   (2) update/applyRaw latency: single-key and batch
//   (3) subscribe + dispatch cost
//   (4) read throughput under N concurrent readers
//   (5) ALLOCATION PROOF: 1,000,000 Parameter::get() calls in steady state
//       must perform EXACTLY 0 allocations (asserted; process aborts otherwise).
//
// Build (both standards must compile AND run):
//   g++ -std=c++17 -O2 -pthread -Iinclude -Iproviders benchmarks/bench_paramreg.cpp -o bench17
//   g++ -std=c++20 -O2 -pthread -Iinclude -Iproviders benchmarks/bench_paramreg.cpp -o bench20
// -----------------------------------------------------------------------------

#define PARAMREG_BENCH_DEFINE_ALLOC_COUNTER 1
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <paramreg/paramreg.hpp>
#include <string>
#include <thread>
#include <vector>

#include "bench_common.hpp"

using paramreg::ApplyPolicy;
using paramreg::RawUpdate;
using paramreg::Registry;

// ------------------------------ configuration --------------------------------
namespace cfg {
constexpr std::uint64_t kReadIters = 20'000'000;      // hot-read timing iterations
constexpr std::uint64_t kAllocProofIters = 1'000'000; // zero-alloc proof reads
constexpr std::uint64_t kApplyIters = 200'000;        // applyRaw timing iterations
constexpr std::uint64_t kSubscribeIters = 200'000;    // subscribe/unsub cycles
constexpr std::uint64_t kDispatchIters = 200'000;     // dispatched callbacks
constexpr int kThroughputReaders = 4;                 // concurrent reader threads
constexpr std::uint64_t kThroughputPerThread = 20'000'000;
} // namespace cfg

// =============================================================================
// (1) Hot read path: Parameter<T>::get() for int / double / std::string
// =============================================================================
template <class T>
static void bench_hot_read(const char* label, Registry& reg, paramreg::Parameter<T> p) {
    // Warm the reader cache / snapshot for this thread so we measure steady
    // state, not the one-time first-touch resize.
    volatile std::uint64_t guard = 0;
    for (int i = 0; i < 1000; ++i) {
        const T& v = p.get();
        bench::do_not_optimize(v);
    }

    const auto t0 = bench::clock_type::now();
    std::uint64_t acc = 0;
    for (std::uint64_t i = 0; i < cfg::kReadIters; ++i) {
        const T& v = p.get();
        // Fold a byte of the value into an accumulator to keep the load live.
        acc += reinterpret_cast<const unsigned char*>(&v)[0];
    }
    const double total_ns = bench::ns_since(t0);
    guard = acc;
    bench::do_not_optimize_u64(guard);

    bench::record(std::string("hot_read get<") + label + ">",
                  total_ns / static_cast<double>(cfg::kReadIters), cfg::kReadIters);
    (void)reg;
}

// =============================================================================
// (5) ALLOCATION PROOF — must be exactly zero allocations in steady state.
// =============================================================================
static void bench_alloc_proof(paramreg::Parameter<int>& pi) {
    // Warm up: force the thread_local reader-cache vector to be sized and the
    // current snapshot to be cached for THIS thread. Any first-touch allocation
    // happens here, BEFORE we snapshot the counters.
    for (int i = 0; i < 10000; ++i) {
        bench::do_not_optimize(pi.get());
    }

    // Snapshot allocation counters, then perform kAllocProofIters reads with no
    // intervening update. Per DESIGN.md the steady-state read is: one atomic
    // acquire-load + compare + array index + pointer deref. Zero heap traffic.
    bench::AllocScope scope;

    std::uint64_t acc = 0;
    for (std::uint64_t i = 0; i < cfg::kAllocProofIters; ++i) {
        acc += static_cast<std::uint64_t>(pi.get());
    }
    bench::do_not_optimize_u64(acc);

    const std::uint64_t a = scope.allocs();
    const std::uint64_t f = scope.frees();
    const std::uint64_t b = scope.bytes();

    std::printf("\n");
    std::printf("------------------------------------------------------------------------\n");
    std::printf(" ZERO-ALLOCATION PROOF (hot read path)\n");
    std::printf("------------------------------------------------------------------------\n");
    std::printf("   Parameter<int>::get() calls : %llu\n",
                static_cast<unsigned long long>(cfg::kAllocProofIters));
    std::printf("   operator new  calls         : %llu\n", static_cast<unsigned long long>(a));
    std::printf("   operator delete calls       : %llu\n", static_cast<unsigned long long>(f));
    std::printf("   bytes allocated             : %llu\n", static_cast<unsigned long long>(b));
    std::printf("   result accumulator          : %llu (kept live)\n",
                static_cast<unsigned long long>(acc));

    if (a != 0 || f != 0 || b != 0) {
        std::printf("   RESULT: FAIL — hot read path allocated!\n");
        std::fflush(stdout);
        std::abort(); // hard failure: the zero-alloc invariant is broken.
    }
    std::printf("   RESULT: PASS — 0 allocations across %llu reads.\n",
                static_cast<unsigned long long>(cfg::kAllocProofIters));
    std::printf("------------------------------------------------------------------------\n");
}

// =============================================================================
// (2) applyRaw latency — single-key and batch
// =============================================================================
static void bench_apply_single(Registry& reg, const std::string& key) {
    // Alternate between two distinct values so every apply actually changes the
    // slot (change detection would otherwise short-circuit and skew the number).
    RawUpdate a;
    a.values.emplace_back(key, "1");
    RawUpdate b;
    b.values.emplace_back(key, "2");

    // warm
    reg.applyRaw(a);
    reg.applyRaw(b);

    const auto t0 = bench::clock_type::now();
    for (std::uint64_t i = 0; i < cfg::kApplyIters; ++i) {
        reg.applyRaw((i & 1) ? a : b);
    }
    const double total_ns = bench::ns_since(t0);
    bench::record("applyRaw single-key (changing)",
                  total_ns / static_cast<double>(cfg::kApplyIters), cfg::kApplyIters);
}

static void bench_apply_batch(Registry& reg, const std::vector<std::string>& keys) {
    RawUpdate a;
    RawUpdate b;
    for (const auto& k : keys) {
        a.values.emplace_back(k, "1");
        b.values.emplace_back(k, "2");
    }
    reg.applyRaw(a);
    reg.applyRaw(b);

    const auto t0 = bench::clock_type::now();
    for (std::uint64_t i = 0; i < cfg::kApplyIters; ++i) {
        reg.applyRaw((i & 1) ? a : b);
    }
    const double total_ns = bench::ns_since(t0);
    const double per_apply = total_ns / static_cast<double>(cfg::kApplyIters);
    bench::record(std::string("applyRaw batch (") + std::to_string(keys.size()) + " keys)",
                  per_apply, cfg::kApplyIters,
                  std::string("(") + std::to_string(per_apply / static_cast<double>(keys.size())) +
                      " ns/key)");
}

// A no-op apply where nothing changes (value equals current): exercises the
// change-detection short-circuit path (no publish, no version bump).
static void bench_apply_nochange(Registry& reg, const std::string& key) {
    reg.applyRaw(RawUpdate{{{key, "7"}}, false}); // set to 7 once
    RawUpdate same;
    same.values.emplace_back(key, "7");

    const auto t0 = bench::clock_type::now();
    for (std::uint64_t i = 0; i < cfg::kApplyIters; ++i) {
        reg.applyRaw(same);
    }
    const double total_ns = bench::ns_since(t0);
    bench::record("applyRaw single-key (no-change)",
                  total_ns / static_cast<double>(cfg::kApplyIters), cfg::kApplyIters);
}

// =============================================================================
// (3) subscribe cost + dispatch cost
// =============================================================================
static void bench_subscribe(paramreg::Parameter<int>& p) {
    // Cost of creating + destroying a subscription (add + remove w/ drain).
    const auto t0 = bench::clock_type::now();
    for (std::uint64_t i = 0; i < cfg::kSubscribeIters; ++i) {
        auto sub = p.subscribe([](const int&) {});
        bench::do_not_optimize(sub);
        // sub destructor unsubscribes here.
    }
    const double total_ns = bench::ns_since(t0);
    bench::record("subscribe+unsubscribe cycle",
                  total_ns / static_cast<double>(cfg::kSubscribeIters), cfg::kSubscribeIters);
}

static void bench_dispatch(Registry& reg, const std::string& key) {
    // One live subscription; each changing apply dispatches exactly one callback.
    std::atomic<std::uint64_t> hits{0};
    auto sub = reg.subscribeGroup(
        key, [&hits](const paramreg::ChangeSet&) { hits.fetch_add(1, std::memory_order_relaxed); });

    RawUpdate a;
    a.values.emplace_back(key, "1");
    RawUpdate b;
    b.values.emplace_back(key, "2");
    reg.applyRaw(a);

    const auto t0 = bench::clock_type::now();
    for (std::uint64_t i = 0; i < cfg::kDispatchIters; ++i) {
        reg.applyRaw((i & 1) ? a : b);
    }
    const double total_ns = bench::ns_since(t0);
    bench::do_not_optimize_u64(hits.load());

    // This includes the applyRaw cost; we report apply+dispatch and let the
    // reader compare against the plain applyRaw single-key row above.
    bench::record("applyRaw + 1 group-dispatch",
                  total_ns / static_cast<double>(cfg::kDispatchIters), cfg::kDispatchIters,
                  std::string("(") + std::to_string(hits.load()) + " callbacks fired)");
}

// =============================================================================
// (4) read throughput under N concurrent readers
// =============================================================================
static void bench_concurrent_reads(paramreg::Parameter<int> p) {
    std::atomic<bool> go{false};
    std::atomic<int> ready{0};
    std::vector<std::thread> threads;
    std::vector<std::uint64_t> sinks(cfg::kThroughputReaders, 0);

    for (int t = 0; t < cfg::kThroughputReaders; ++t) {
        threads.emplace_back([&, t]() {
            // Warm this thread's reader cache.
            for (int i = 0; i < 1000; ++i) bench::do_not_optimize(p.get());
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire)) {
            }
            std::uint64_t acc = 0;
            for (std::uint64_t i = 0; i < cfg::kThroughputPerThread; ++i) {
                acc += static_cast<std::uint64_t>(p.get());
            }
            sinks[t] = acc;
        });
    }

    while (ready.load(std::memory_order_acquire) < cfg::kThroughputReaders) {
    }
    const auto t0 = bench::clock_type::now();
    go.store(true, std::memory_order_release);
    for (auto& th : threads) th.join();
    const double total_ns = bench::ns_since(t0);

    for (auto s : sinks) bench::do_not_optimize_u64(s);

    const double total_ops = static_cast<double>(cfg::kThroughputReaders) *
                             static_cast<double>(cfg::kThroughputPerThread);
    const double ns_per_op = total_ns / total_ops;
    const double mops_per_sec = total_ops / (total_ns / 1e9) / 1e6;

    bench::record(
        std::string("concurrent read (") + std::to_string(cfg::kThroughputReaders) + " threads)",
        ns_per_op, static_cast<std::uint64_t>(total_ops),
        std::string("(") + std::to_string(mops_per_sec) + " Mops/s aggregate)");
}

// =============================================================================
// main
// =============================================================================
int main() {
    std::printf("paramreg benchmarks  |  C++ standard: %ld  |  %d concurrent readers\n",
                static_cast<long>(__cplusplus), cfg::kThroughputReaders);

    Registry reg;

    // Declare the parameters used across all benchmarks.
    auto p_int = reg.declare<int>("hot.int", 0);
    auto p_dbl = reg.declare<double>("hot.double", 0.0);
    auto p_str = reg.declare<std::string>("hot.string", std::string("initial-value"));

    // Extra parameters for the batch-apply benchmark.
    std::vector<std::string> batch_keys;
    for (int i = 0; i < 16; ++i) {
        std::string name = "batch.k" + std::to_string(i);
        reg.declare<int>(name, 0);
        batch_keys.push_back(name);
    }

    // ---- (5) allocation proof FIRST, before any apply churns the snapshot ----
    bench_alloc_proof(p_int);

    // ---- (1) hot read path ----
    bench_hot_read<int>("int", reg, p_int);
    bench_hot_read<double>("double", reg, p_dbl);
    bench_hot_read<std::string>("string", reg, p_str);

    // ---- (2) applyRaw latency ----
    bench_apply_single(reg, "hot.int");
    bench_apply_batch(reg, batch_keys);
    bench_apply_nochange(reg, "hot.int");

    // ---- (3) subscribe + dispatch ----
    bench_subscribe(p_int);
    bench_dispatch(reg, "hot.int");

    // ---- (4) concurrent read throughput ----
    bench_concurrent_reads(p_int);

    bench::print_table("paramreg ns/op results");

    // Re-confirm the process-wide allocation counter is still consistent
    // (frees may exceed allocs due to teardown ordering; that's fine). The
    // zero-alloc PROOF above is the load-bearing assertion.
    std::printf("\nDone. Zero-alloc hot-read invariant: PROVEN above.\n");
    return 0;
}
