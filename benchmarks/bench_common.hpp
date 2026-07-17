#ifndef PARAMREG_BENCH_COMMON_HPP
#define PARAMREG_BENCH_COMMON_HPP

// -----------------------------------------------------------------------------
// bench_common.hpp
//
// Zero-dependency benchmarking support for the paramreg micro-benchmarks:
//   * a global allocation counter (operator new / new[] / delete / delete[])
//   * a monotonic-clock timing helper built on std::chrono
//   * a small ns/op results table printer
//
// The allocation counter is defined here (in the header) but the global
// operator new/delete replacements MUST be defined in exactly ONE translation
// unit to avoid ODR violations. Define PARAMREG_BENCH_DEFINE_ALLOC_COUNTER
// before including this header in that single .cpp.
// -----------------------------------------------------------------------------

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

namespace bench {

// -------------------------- allocation counters ------------------------------
// Counters live in an inline struct so every TU shares one instance (C++17
// inline variable). The global operator new/delete overrides (defined in the
// single TU that sets PARAMREG_BENCH_DEFINE_ALLOC_COUNTER) increment them.
struct AllocCounters {
    std::atomic<std::uint64_t> allocs{0}; // number of operator new / new[] calls
    std::atomic<std::uint64_t> frees{0};  // number of operator delete / delete[] calls
    std::atomic<std::uint64_t> bytes{0};  // total bytes requested via new / new[]
};

inline AllocCounters& alloc_counters() {
    static AllocCounters c;
    return c;
}

// A RAII scope that snapshots the alloc counters on construction so a region of
// code can be measured for allocations.
struct AllocScope {
    std::uint64_t base_allocs;
    std::uint64_t base_frees;
    std::uint64_t base_bytes;
    AllocScope() { reset(); }
    void reset() {
        base_allocs = alloc_counters().allocs.load(std::memory_order_relaxed);
        base_frees = alloc_counters().frees.load(std::memory_order_relaxed);
        base_bytes = alloc_counters().bytes.load(std::memory_order_relaxed);
    }
    std::uint64_t allocs() const {
        return alloc_counters().allocs.load(std::memory_order_relaxed) - base_allocs;
    }
    std::uint64_t frees() const {
        return alloc_counters().frees.load(std::memory_order_relaxed) - base_frees;
    }
    std::uint64_t bytes() const {
        return alloc_counters().bytes.load(std::memory_order_relaxed) - base_bytes;
    }
};

// ------------------------------- timing --------------------------------------
using clock_type = std::chrono::steady_clock;

inline double ns_since(clock_type::time_point t0) {
    const auto t1 = clock_type::now();
    return std::chrono::duration<double, std::nano>(t1 - t0).count();
}

// A single benchmark result row.
struct Row {
    std::string name;
    double ns_per_op = 0.0;
    std::uint64_t iters = 0;
    std::string note;
};

inline std::vector<Row>& results() {
    static std::vector<Row> r;
    return r;
}

inline void record(const std::string& name, double ns_per_op, std::uint64_t iters,
                   const std::string& note = "") {
    results().push_back(Row{name, ns_per_op, iters, note});
}

inline void print_table(const char* title) {
    std::printf("\n");
    std::printf("========================================================================\n");
    std::printf(" %s\n", title);
    std::printf("========================================================================\n");
    std::printf(" %-40s %14s %12s\n", "benchmark", "ns/op", "iters");
    std::printf(" %-40s %14s %12s\n", "----------------------------------------", "--------------",
                "------------");
    for (const auto& r : results()) {
        std::printf(" %-40s %14.2f %12llu", r.name.c_str(), r.ns_per_op,
                    static_cast<unsigned long long>(r.iters));
        if (!r.note.empty()) std::printf("   %s", r.note.c_str());
        std::printf("\n");
    }
    std::printf("========================================================================\n");
}

// Prevent the optimizer from discarding a computed value. Portable, no asm.
template <class T>
inline void do_not_optimize(const T& v) {
    // A volatile sink forces the compiler to materialize the value.
    static volatile const void* sink;
    sink = reinterpret_cast<const void*>(&v);
    (void)sink;
}

inline void do_not_optimize_u64(std::uint64_t v) {
    static volatile std::uint64_t sink;
    sink = v;
    (void)sink;
}

} // namespace bench

// -------------------- global operator new / delete overrides -----------------
// Defined only in the single TU that requests it, to keep ODR clean.
#ifdef PARAMREG_BENCH_DEFINE_ALLOC_COUNTER

void* operator new(std::size_t n) {
    bench::alloc_counters().allocs.fetch_add(1, std::memory_order_relaxed);
    bench::alloc_counters().bytes.fetch_add(n, std::memory_order_relaxed);
    if (n == 0) n = 1;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}

void* operator new[](std::size_t n) {
    bench::alloc_counters().allocs.fetch_add(1, std::memory_order_relaxed);
    bench::alloc_counters().bytes.fetch_add(n, std::memory_order_relaxed);
    if (n == 0) n = 1;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}

// Sized and unsized delete forms both route through free() and bump the counter.
// Every allocation above went through std::malloc, so std::free is the correct
// pairing. GCC's -Wmismatched-new-delete heuristic can misfire when it inlines a
// specific sized new/delete pair and then sees the free() here; that pairing is
// correct by construction, so the diagnostic is suppressed locally.
// -Wmismatched-new-delete only exists on GCC >= 11; older GCC errors on the
// unknown pragma option under -Werror=pragmas, so guard on the version.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 11
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void operator delete(void* p) noexcept {
    if (p) bench::alloc_counters().frees.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}
void operator delete[](void* p) noexcept {
    if (p) bench::alloc_counters().frees.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 11
#pragma GCC diagnostic pop
#endif
// Sized forms forward to the unsized ones so there is a single free site.
void operator delete(void* p, std::size_t) noexcept {
    ::operator delete(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    ::operator delete[](p);
}

#endif // PARAMREG_BENCH_DEFINE_ALLOC_COUNTER

#endif // PARAMREG_BENCH_COMMON_HPP
