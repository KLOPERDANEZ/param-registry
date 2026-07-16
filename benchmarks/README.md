# paramreg benchmarks

Zero-dependency micro-benchmarks for the `paramreg` header-only library. Timing
uses `std::chrono`; heap allocations are counted via replaced global
`operator new`/`delete`. Google Benchmark is **optional** and OFF by default —
the built-in `std::chrono` timer is always used.

## What is measured

1. **Hot read path** ns/op — `Parameter<T>::get()` for `int`, `double`, `std::string`.
2. **applyRaw latency** — single-key (changing), 16-key batch, and no-change.
3. **Subscribe / dispatch** — subscribe+unsubscribe cycle cost, and apply+dispatch.
4. **Concurrent read throughput** — N reader threads hammering `get()` (aggregate Mops/s).
5. **Zero-allocation proof** — 1,000,000 steady-state `get()` calls must perform
   **exactly 0** allocations; the program `abort()`s otherwise.

## Build & run (plain g++)

```sh
mkdir -p build/bench
g++ -std=c++17 -O2 -pthread -Iinclude -Iproviders -Ibenchmarks \
    benchmarks/bench_paramreg.cpp -o build/bench/bench17 && ./build/bench/bench17

g++ -std=c++20 -O2 -pthread -Iinclude -Iproviders -Ibenchmarks \
    benchmarks/bench_paramreg.cpp -o build/bench/bench20 && ./build/bench/bench20
```

## Build & run (CMake)

```sh
cmake -S benchmarks -B build/bench-cmake -DPARAMREG_BENCH_STD=20
cmake --build build/bench-cmake
./build/bench-cmake/bench_paramreg
```

Options: `-DPARAMREG_BENCH_STD=17|20`, `-DPARAMREG_BENCH_USE_GBENCH=ON` (links
Google Benchmark if installed; the source does not require it).

## Files

- `bench_common.hpp` — allocation counters, `std::chrono` timing, results table.
  The global `operator new`/`delete` overrides are compiled only in the single
  TU that defines `PARAMREG_BENCH_DEFINE_ALLOC_COUNTER`.
- `bench_paramreg.cpp` — all five benchmark groups + `main`.
- `CMakeLists.txt` — standalone-usable build.
