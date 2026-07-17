# paramreg

[![CI](https://github.com/KLOPERDANEZ/param-registry/actions/workflows/ci.yml/badge.svg)](https://github.com/KLOPERDANEZ/param-registry/actions/workflows/ci.yml)
[![CodeQL](https://github.com/KLOPERDANEZ/param-registry/actions/workflows/codeql.yml/badge.svg)](https://github.com/KLOPERDANEZ/param-registry/actions/workflows/codeql.yml)
[![codecov](https://codecov.io/gh/KLOPERDANEZ/param-registry/branch/main/graph/badge.svg)](https://codecov.io/gh/KLOPERDANEZ/param-registry)
[![Docs](https://img.shields.io/badge/docs-online-blue)](https://kloperdanez.github.io/param-registry/)
[![Release](https://img.shields.io/github/v/release/KLOPERDANEZ/param-registry?sort=semver)](https://github.com/KLOPERDANEZ/param-registry/releases/latest)

**Declarative, typed, runtime-updatable service parameters for modern C++ — with a
lock-free hot read path, fully decoupled from your data source and wire format.**

`paramreg` lets you *declare* your service's tunables once, as strongly-typed
parameters with defaults and validators, and then read them on a hot path that is
**one atomic load + a branch + an array index** — no lock, no allocation, no
string parsing, no provider round-trip. Values can be updated at runtime from any
source (a file, an HTTP endpoint, etcd, a message bus) through pluggable
*providers* that speak only raw `key -> string` pairs, while *format adapters*
(JSON, INI/flat, TOML, XML, YAML) live entirely **outside** the core. Updates are
**atomic and all-or-nothing**, and subscribers are notified **only when a value
actually changes**. It is header-only, depends on nothing but the C++ standard
library, and builds clean under C++17 **and** C++20.

---

## Features → requirements

| Capability | What you get |
|---|---|
| **Typed parameters** | `declare<T>(name, default, validator)` for `bool`, all integer widths, `float`/`double`, `std::string`, `std::wstring`, and enums — extensible to any type. |
| **Lock-free hot reads** | `Parameter<T>::get()` returns `const T&` from an immutable snapshot via a per-thread cache gated on an atomic version counter. **Provably zero allocations** in steady state. |
| **Runtime updates** | Push new values through a provider or `applyRaw()`; hot reads see them with no restart. |
| **Atomic, all-or-nothing batches** | A whole batch becomes one immutable snapshot swapped in a single atomic store — readers never observe a torn/partial update. `ApplyPolicy::AllOrNothing` rolls back the entire batch if any *known* key fails conversion or validation (unknown keys are recorded as errors but never abort the batch). |
| **Change-only callbacks** | Per-parameter and per-group subscriptions fire **only** on an actual value change; applying the same value fires nothing. |
| **RAII subscriptions** | `Subscription` is a move-only token; its destructor unsubscribes and drains in-flight callbacks. Safe to unsubscribe from inside your own callback. |
| **Hierarchical names** | `group("server").group("http").declare<int>("port", 8080)` declares `server.http.port`. |
| **Format-agnostic core** | The core speaks only raw strings. JSON/INI/TOML/XML/YAML are optional *adapters* outside `include/paramreg/`. |
| **Custom types** | Specialize `Converter<T>` in your own code — **the core is never edited**. |
| **Header-only, no deps** | `#include <paramreg/paramreg.hpp>`. C++ standard library only (plus a threads impl). |
| **C++17 & C++20** | Builds warning-free under both with `-Wall -Wextra -Wpedantic`. |

---

## Design highlights

- **Lock-free hot read path.** The registry owns one immutable `Snapshot` (a
  contiguous slot vector). Readers keep a `thread_local` cache gated by an atomic
  `uint64_t` version counter; in steady state a read is *acquire-load the version
  → compare → index the cached snapshot → return a reference*. No lock, no
  allocation, no `shared_ptr` refcount touched. (Verified: 1,000,000 steady-state
  `get()` calls perform **exactly 0** heap allocations.)
- **Format-agnostic providers.** Providers exchange only raw `key -> string`.
  Formats are external adapters that flatten a document to dotted keys.
- **Atomic updates.** A batch is staged into a new immutable snapshot and
  published with a single atomic store — readers see all-or-nothing.
- **Change-only callbacks.** Change detection (`Converter<T>::equals`) means a
  no-op apply publishes nothing and fires no callbacks.

See **[DESIGN.md](DESIGN.md)** for the full architecture, memory-ordering proof,
and the reader-cache lifetime contract.

---

## Quick Start

```cpp
#include <iostream>
#include <string>
#include <paramreg/paramreg.hpp>

int main() {
    paramreg::Registry reg;

    // 1. Declare typed parameters with defaults.
    auto max_conn = reg.declare<int>("max_connections", 128);
    auto host     = reg.declare<std::string>("host", "localhost");
    auto verbose  = reg.declare<bool>("verbose", false);

    // A validator runs at apply() time; the declared default is trusted as-is.
    auto load_factor = reg.declare<double>(
        "load_factor", 0.75,
        [](const double& v) { return v > 0.0 && v <= 1.0; });

    // 2. Typed hot read: get() returns a const T& into the current snapshot.
    //    No provider is consulted, no conversion happens, no lock is taken.
    std::cout << "max_connections = " << max_conn.get() << "\n";
    std::cout << "host            = " << host.get() << "\n";

    // value() copies the value out; safe to hold past future updates.
    const int copied = max_conn.value();
    (void)copied;
}
```

> This is `examples/01_basic.cpp`.
> Build: `mkdir -p build && g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude -Iproviders examples/01_basic.cpp -o build/ex01 && build/ex01`

### Runtime update through a provider

```cpp
#include <memory>
#include <inmemory/InMemoryProvider.hpp>
#include <paramreg/paramreg.hpp>

paramreg::Registry reg;
auto workers = reg.declare<int>("pool.workers", 4);
auto retry   = reg.declare<bool>("pool.retry", false);

// attach() calls provider->start() and wires its sink to Registry::applyRaw,
// so any set()/publishSnapshot() flows straight into the registry.
auto provider = std::make_shared<paramreg::InMemoryProvider>();
reg.attach(provider);

provider->set("pool.workers", "16");   // partial update: only this key changes
provider->set("pool.retry", "yes");    // "yes" -> true (bool converter)

// Hot reads reflect the new values with no restart:
//   workers.get() == 16,  retry.get() == true

// A full snapshot resets any declared parameter NOT present to its default:
provider->publishSnapshot();
```

> Condensed from `examples/03_runtime_update.cpp`.

### Subscribe (change-only)

```cpp
#include <paramreg/paramreg.hpp>

paramreg::Registry reg;
auto level = reg.declare<int>("log.level", 1);

int fires = 0;
// Per-parameter subscription: fires only when log.level actually changes.
auto sub = level.subscribe([&](const int& v) {
    ++fires;
    (void)v;
});

// Group subscription on the "log" prefix: fires once per apply if any
// parameter under "log." changed, receiving the set of changed keys.
auto gsub = reg.subscribeGroup("log", [&](const paramreg::ChangeSet& cs) {
    for (const auto& key : cs.keys()) { /* key changed */ (void)key; }
});

reg.applyRaw(paramreg::RawUpdate{ {{"log.level", "5"}}, /*full=*/false });
// fires == 1

reg.applyRaw(paramreg::RawUpdate{ {{"log.level", "5"}}, /*full=*/false });
// fires == 1 still: same value ⇒ change detection suppresses the callback

sub.unsubscribe();   // RAII: also happens automatically when `sub` is destroyed
```

> Condensed from `examples/04_subscriptions.cpp`.

---

## Hierarchical parameters

A `Group` is a cheap value type that accumulates a dotted prefix.
`group("a").group("b").declare("c", …)` declares the fully-qualified name
`a.b.c`, and `Parameter<T>::name()` reflects that dotted key.

```cpp
paramreg::Registry reg;

auto server = reg.group("server");
auto http   = server.group("http");
auto port      = http.declare<int>("port", 8080);       // "server.http.port"
auto keepalive = http.declare<bool>("keepalive", true);  // "server.http.keepalive"

auto tls = server.group("tls");
auto tls_enabled = tls.declare<bool>("enabled", false);  // "server.tls.enabled"

auto app_name = reg.declare<std::string>("app_name", "demo");  // no prefix

// port.name() == "server.http.port"
```

> This is `examples/02_hierarchical.cpp`. Group subscriptions
> (`reg.subscribeGroup("server", cb)`) match a key that equals the prefix or
> begins with `prefix + "."`.

---

## Custom types via `Converter` specialization

Adding a brand-new type is purely a matter of specializing `paramreg::Converter<T>`
in **your own** translation unit. The core library is never touched.

```cpp
#include <paramreg/paramreg.hpp>

// A user-defined type: a duration in milliseconds, parsed from "500ms", "2s",
// or a bare number (interpreted as milliseconds).
struct Duration { long ms = 0; };

template <>
struct paramreg::Converter<Duration> {
    static Duration from_string(const std::string& s) {
        if (s.size() >= 2 && s.compare(s.size() - 2, 2, "ms") == 0)
            return Duration{ Converter<long>::from_string(s.substr(0, s.size() - 2)) };
        if (!s.empty() && s.back() == 's')
            return Duration{ Converter<long>::from_string(s.substr(0, s.size() - 1)) * 1000 };
        return Duration{ Converter<long>::from_string(s) };  // throws ConversionError if malformed
    }
    static std::string to_string(const Duration& d) {
        return Converter<long>::to_string(d.ms) + "ms";
    }
    static bool equals(const Duration& a, const Duration& b) { return a.ms == b.ms; }
};

// Now usable directly, including with a validator:
paramreg::Registry reg;
auto timeout = reg.declare<Duration>(
    "timeout", Duration{5000},
    [](const Duration& d) { return d.ms > 0 && d.ms <= 60'000; });

reg.applyRaw(paramreg::RawUpdate{ {{"timeout", "2s"}}, false });   // -> 2000ms
// On conversion failure or a rejected validator, BestEffort keeps the old value
// and records an error in the returned ApplyResult (res.published == false).
```

> This is `examples/05_custom_type.cpp`.

**Enums** work out of the box (through the underlying integer). To accept and emit
names, register them once at init:

```cpp
enum class Color : int { Red, Green, Blue };
paramreg::EnumNames<Color>::register_name("red",   Color::Red);
paramreg::EnumNames<Color>::register_name("green", Color::Green);
paramreg::EnumNames<Color>::register_name("blue",  Color::Blue);

auto c = reg.declare<Color>("color", Color::Red);
// applyRaw now accepts "blue" (name) or "2" (underlying int); to_string emits "blue".
```

## Opt-in extension types (`std::chrono`, containers)

Two ready-made converter packs ship as **separate, opt-in headers**. They are
**not** pulled in by `<paramreg/paramreg.hpp>` — include them only where needed.
Each is just a `Converter<T>` specialization, so the core is never touched, and
they compose (a `std::vector<std::chrono::milliseconds>` works if you include
both).

### `<paramreg/ext/chrono.hpp>` — durations

Adds `Converter<std::chrono::duration<Rep, Period>>`, so **every** duration type
is supported at once.

```cpp
#include <paramreg/ext/chrono.hpp>
using namespace std::chrono_literals;

auto timeout = reg.declare<std::chrono::milliseconds>("net.timeout", 500ms);
reg.applyRaw({{{"net.timeout", "2s"}}, false});    // -> 2000ms
```

Accepts `"300ms"`, `"1.5s"`, `"500us"` / `"500µs"`, `"10ns"`, `"5min"`, `"2h"`,
`"1d"`, negative values, and a **bare number** (interpreted in the target's own
units). Units are case-insensitive. Converting to a coarser integral unit rounds
to the nearest tick (`"1500us"` → `2ms`); use a floating-point rep
(`duration<double, std::milli>`) for lossless conversion.

### `<paramreg/ext/containers.hpp>` — containers from a delimited string

Adds converters for `std::vector`, `std::list`, `std::set`, `std::unordered_set`,
`std::map` and `std::unordered_map`. Element / key / value types use their own
`Converter<T>`.

```cpp
#include <paramreg/ext/containers.hpp>

auto ports  = reg.declare<std::vector<int>>("net.ports", {80, 443});
auto limits = reg.declare<std::map<std::string, int>>("limits", {});

reg.applyRaw({{
    {"net.ports", "80, 443, 8080"},     // -> {80, 443, 8080}
    {"limits",    "cpu=4, mem=16, io=2"} // -> {cpu:4, mem:16, io:2}
}, false});
```

Defaults: `,` between elements/entries, `=` between a map key and value.
Elements are trimmed; an empty string yields an empty container; there is no
escaping. Override delimiters per type by specializing `ContainerFormat<C>`, or
call the `parse_sequence<C>(s, delim)` / `parse_map<M>(s, item, kv)` helpers for
a one-off custom delimiter:

```cpp
template <> struct paramreg::ContainerFormat<std::vector<std::string>> {
    static constexpr char item = ';';   // "a;b;c"
    static constexpr char pair = '=';
};
```

> See `examples/07_extra_types.cpp` and `tests/test_ext_types.cpp`.

---

## Writing a Provider

A provider is anything implementing `paramreg::IProvider`. It pushes raw
`key -> string` updates into the sink handed to `start()`. `attach()` calls
`start()` and wires the sink to `Registry::applyRaw`; the `Registry` destructor
`stop()`s every attached provider first, so no sink ever fires into a destroyed
registry.

```cpp
class IProvider {
public:
    virtual ~IProvider() = default;
    virtual void start(UpdateSink sink) = 0;   // begin producing updates
    virtual void stop() noexcept = 0;          // idempotent; stop producing
};
```

A minimal provider that pushes updates from a background thread:

```cpp
class PollingProvider : public paramreg::IProvider {
public:
    void start(paramreg::UpdateSink sink) override {
        { std::lock_guard<std::mutex> g(mtx_);
          if (running_) return;
          sink_ = std::move(sink); running_ = true; }
        worker_ = std::thread([this] { run(); });
    }
    void stop() noexcept override {
        { std::lock_guard<std::mutex> g(mtx_); running_ = false; }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard<std::mutex> g(mtx_); sink_ = nullptr;
    }
private:
    void run() {
        // ... when new config is observed, translate it to raw pairs and push:
        paramreg::UpdateSink sink;
        { std::lock_guard<std::mutex> g(mtx_); sink = sink_; }
        if (sink) {
            paramreg::RawUpdate u;
            u.full = false;                                  // partial patch
            u.values.emplace_back("feed.rate", "200");
            sink(u);                                         // -> Registry::applyRaw
        }
    }
    std::mutex mtx_; std::condition_variable cv_;
    paramreg::UpdateSink sink_; std::thread worker_; bool running_ = false;
};

paramreg::Registry reg;
auto rate = reg.declare<int>("feed.rate", 10);
reg.attach(std::make_shared<PollingProvider>());
```

> Full working version (with a scripted update sequence and clean teardown) in
> `examples/06_provider.cpp`. The bundled thread-safe
> `paramreg::InMemoryProvider` (`providers/inmemory/InMemoryProvider.hpp`)
> exposes `set(key, value)`, `erase(key)`, and `publishSnapshot()`.

---

## Bundled providers

Beyond the in-memory provider, paramreg ships three header-only providers under
`providers/` (reachable as `<env/EnvProvider.hpp>`, `<file/FileProvider.hpp>`,
`<layered/LayeredProvider.hpp>`). All are portable (POSIX + Windows), zero
external deps, and only feed the cold `applyRaw` write path.

- **EnvProvider** — one-shot: reads a fixed set of declared keys from the
  environment at `start()` and pushes exactly one `RawUpdate`. Keys map to env
  var names by a policy (`prefix + uppercase + '.'/'/'->'_'`, default prefix
  `PARAMREG_`) or a custom mapper. `full=false` (partial) by default so it never
  stomps params it does not own.

  ```cpp
  #include <env/EnvProvider.hpp>
  auto p = std::make_shared<paramreg::EnvProvider>(
      std::vector<std::string>{"server.port", "server.host"});
  reg.attach(p);   // reads PARAMREG_SERVER_PORT, PARAMREG_SERVER_HOST
  ```

- **FileProvider** — loads a file into key/value pairs via an injected
  `FileParser` (formats stay out of core; default is lenient `KEY=VALUE` with
  `#` comments). Pushes a full snapshot at `start()` and optionally polls the
  file's mtime on a background thread, pushing on change. `reload()` forces a
  re-read (SIGHUP-friendly); the watch thread is joined cleanly in
  `stop()`/the destructor.

  ```cpp
  #include <file/FileProvider.hpp>
  paramreg::FileProvider::Options opts;
  opts.watch = true;
  opts.poll_interval = std::chrono::milliseconds(500);
  auto p = std::make_shared<paramreg::FileProvider>(
      "config.conf", paramreg::FileProvider::default_parser(), opts);
  reg.attach(p);
  ```

- **LayeredProvider** — composes N child providers with precedence (later index
  overrides earlier) and presents one provider. On any child update it rebuilds
  a deterministic low→high merge and emits a full snapshot, so high-priority
  layers always win.

  ```cpp
  #include <layered/LayeredProvider.hpp>
  auto p = std::make_shared<paramreg::LayeredProvider>(
      std::vector<std::shared_ptr<paramreg::IProvider>>{defaults, file, env});
  reg.attach(p);   // env overrides file overrides defaults
  ```

## The adapter model — formats live outside the core

The core (`include/paramreg/**`) only ever speaks raw string key/value pairs. It
knows nothing about JSON, INI, TOML, XML, or YAML. A **format adapter** is a thin,
optional, header-only `parse` function under `adapters/` that turns a document into
the exact type the core consumes:

```cpp
using KeyValues = std::vector<std::pair<std::string, std::string>>;
KeyValues parse(const std::string& document);
```

Every adapter follows three rules: **flatten nested structure to dotted keys**
(`{"net":{"timeout_ms":3000}}` → `net.timeout_ms = "3000"`), **arrays become
indexed keys** (`servers.0`, `servers.1`), and **scalars are stringified, never
type-interpreted** — turning `"3000"` into an `int` is the core `Converter<T>`'s
job. The resulting vector drops straight into `RawUpdate::values`:

```cpp
#include <flat/FlatAdapter.hpp>
#include <json/JsonAdapter.hpp>

namespace jadapt = paramreg::adapters::json;

auto kvs = jadapt::parse(R"({ "net": { "timeout_ms": 3000, "tls": true } })");
reg.applyRaw(paramreg::RawUpdate{ std::move(kvs), /*full=*/false });
// or feed the pairs through a provider's sink (InMemoryProvider::set, etc.)
```

> Shown end-to-end in `adapters/example_adapter_usage.cpp`.

**Shipped, zero-dependency:**

- `adapters/json/JsonAdapter.hpp` — JSON, backed by a from-scratch parser vendored
  under `adapters/json/detail/` (full grammar: objects, arrays, `\uXXXX` +
  surrogate pairs, numbers, `true`/`false`/`null`).
- `adapters/flat/FlatAdapter.hpp` — INI-with-dotted-sections (`[section.sub]`,
  `key = value` or `key: value`, `#`/`;` comments, quoted values).

**Pluggable (bring your own library, one thin `parse` each):** TOML via
[`toml++`](https://github.com/marzer/tomlplusplus), YAML via
[`yaml-cpp`](https://github.com/jbeder/yaml-cpp), XML via
[`pugixml`](https://github.com/zeux/pugixml). Each third-party dependency is
confined to *that adapter's* directory; the core stays pure standard library. See
[`adapters/README.md`](adapters/README.md) for worked skeletons.

---

## Metadata, introspection & safety

### Parameter metadata & range validation

`declare` accepts an optional `ParamOptions<T>` carrying a human-readable
`description`, a `unit` string, a `validator`, and (for numeric types) recorded
min/max bounds. An empty `ParamOptions{}` behaves exactly like the 3-argument
`declare(name, default, validator)`.

```cpp
paramreg::ParamOptions<int> opts;
opts.description = "request timeout";
opts.unit        = "ms";
auto timeout = reg.declare<int>("timeout", 100, opts);

// inclusive [lo,hi] range validator (also fills min/max for introspection)
auto level = reg.declare<int>("level", 5, paramreg::rangeOptions<int>(1, 10));

// the bare validator, usable as the 3-arg declare validator
auto ratio = reg.declare<double>("ratio", 0.5, paramreg::range<double>(0.0, 1.0));
```

`range<T>(lo, hi)` returns a `Validator<T>` for the inclusive interval;
`rangeOptions<T>(lo, hi)` additionally pre-renders `min`/`max` for introspection.
Both overloads are available on `Group::declare`.

### Introspection

The registry can be queried for its declared parameters and their current
values (rendered via `Converter<T>::to_string`, so the API is plain strings):

```cpp
for (const auto& p : reg.list()) {
    // p.name, p.value (current), p.description, p.unit
}
std::unordered_map<std::string,std::string> vals = reg.snapshotValues();
bool has = reg.contains("timeout");
std::optional<std::string> v = reg.valueOf("timeout");   // nullopt if unknown
```

These are cold-path, write-lock-guarded reads that take exactly one snapshot;
the lock-free hot read path (`Parameter<T>::get()`) is unaffected.

### Callback exception policy

If a subscriber callback throws during `applyRaw` dispatch, the published
snapshot is **not** rolled back and sibling subscribers still fire. By default
the exception is swallowed; install a handler to observe it:

```cpp
reg.setCallbackErrorHandler([](const std::string& key, std::exception_ptr ep) {
    try { if (ep) std::rethrow_exception(ep); }
    catch (const std::exception& e) { log("callback for " + key + " threw: " + e.what()); }
});
```

The handler receives the changed key (or the group prefix for a group
subscription) and a rethrowable `std::exception_ptr`, runs with no node lock
held, and a handler that itself throws is contained.

### JSON parser depth guard (DoS hardening)

The vendored JSON parser (`adapters/json/detail/`) is recursive-descent. To stop
a maliciously deep document from overflowing the native stack, it enforces a
configurable maximum nesting depth (default 200); documents nested deeper are
rejected with a `ParseError` (never a crash), and accepted valid JSON is
unchanged. `parse(text, maxDepth)` overrides the limit.

## Building & running

Nothing to build for the library itself — it's header-only. Add `include/` (and
`providers/` if you use the bundled provider, `adapters/` for the adapters) to
your include path and always compile with `-pthread`.

### Examples

```sh
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude -Iproviders \
    examples/01_basic.cpp -o build/ex01 && ./build/ex01
```

### Tests (CMake + CTest, zero external deps)

```sh
cmake -S . -B build/dev -DPARAMREG_BUILD_TESTS=ON      # add -DCMAKE_CXX_STANDARD=20 for C++20
cmake --build build/dev -j
(cd build/dev && ctest --output-on-failure)
```

The suite (`test_types`, `test_update`, `test_callbacks`, `test_callback_errors`,
`test_group`, `test_metadata`, `test_introspection`, `test_provider`,
`test_provider_env`, `test_provider_file`, `test_provider_layered`,
`test_json_robust`, `test_concurrency`, `test_stress`, `test_ext_types`) uses the
tiny built-in harness in `tests/framework/` — no GoogleTest required.

### Benchmarks

```sh
mkdir -p build/bench
g++ -std=c++20 -O2 -pthread -Iinclude -Iproviders -Ibenchmarks \
    benchmarks/bench_paramreg.cpp -o build/bench/bench20 && ./build/bench/bench20
```

Timing uses `std::chrono`; heap allocations are counted via replaced global
`operator new`/`delete` (Google Benchmark is optional and off by default). See
[`benchmarks/README.md`](benchmarks/README.md).

#### Benchmark results

Measured locally with **g++ 13.3, `-O2 -std=c++20`** on this machine (single run;
your numbers will vary by hardware):

| Benchmark | ns/op |
|---|---:|
| `hot_read get<int>` | **2.22** |
| `hot_read get<double>` | 2.22 |
| `hot_read get<std::string>` | 2.57 |
| `applyRaw` single-key (changing) | 259.81 |
| `applyRaw` batch (16 keys) | 1580.74 (≈98.8 ns/key) |
| `applyRaw` single-key (no-change) | 148.71 |
| subscribe + unsubscribe cycle | 132.57 |
| `applyRaw` + 1 group-dispatch | 353.51 |
| concurrent read, 4 threads | 2.23 (≈448 Mops/s aggregate) |

The **zero-allocation proof** passes: 1,000,000 steady-state `Parameter<int>::get()`
calls perform **0** `operator new` / `operator delete` calls (the benchmark
`abort()`s otherwise). Hot reads stay ~2 ns and scale linearly across threads,
confirming the lock-free read path.

---

### Sanitizers, coverage & fuzzing

CI enforces clean AddressSanitizer / UndefinedBehaviorSanitizer /
ThreadSanitizer runs, gcov coverage, and (opt-in) libFuzzer targets. All are
driven from CMake options wired onto the **dev-only** targets, so the public
`paramreg::paramreg` interface never inherits any of these flags.

```sh
# Sanitizers: PARAMREG_SANITIZER = address | undefined | thread (empty = off).
# The thread build specifically exercises tests/test_stress.cpp.
cmake -S . -B build/tsan -DPARAMREG_SANITIZER=thread -DPARAMREG_BUILD_TESTS=ON
cmake --build build/tsan -j && ctest --test-dir build/tsan --output-on-failure

# Coverage (gcov + lcov):
cmake -S . -B build/cov -DPARAMREG_COVERAGE=ON -DPARAMREG_BUILD_TESTS=ON
cmake --build build/cov -j && ctest --test-dir build/cov

# Fuzzers (OFF by default). Under Clang with -fsanitize=fuzzer these are real
# libFuzzer binaries; under any other compiler the same sources build as
# standalone corpus-replay binaries, smoke-tested by ctest (-R fuzz_smoke).
cmake -S . -B build/fuzz -DPARAMREG_BUILD_FUZZERS=ON -DCMAKE_CXX_COMPILER=clang++
cmake --build build/fuzz -j
./build/fuzz/fuzz/paramreg_fuzz_json -max_total_time=60 fuzz/corpus/json
```

`test_stress` (many concurrent readers + `applyRaw` writers + subscribe/
unsubscribe churn, including a callback that unsubscribes itself) is the primary
ThreadSanitizer target and is data-race clean under TSan/ASan/UBSan in both
C++17 and C++20.

## Integration

`paramreg` ships a modern CMake `INTERFACE` target. Two targets are exposed:

| Target | Header entry point |
|---|---|
| `paramreg::paramreg` | `<paramreg/paramreg.hpp>` (core) |
| `paramreg::providers` | `<inmemory/InMemoryProvider.hpp>` (bundled provider) |

### CMake `find_package`

After installing the package (`cmake --install`), consume it with standard
`find_package`:

```cmake
find_package(paramreg CONFIG REQUIRED)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE paramreg::paramreg)
# For the bundled in-memory provider:
#   target_link_libraries(app PRIVATE paramreg::providers)
```

`paramreg::paramreg` carries the C++17 requirement and links `Threads::Threads`
transitively.

### CMake `FetchContent` (copy-paste)

```cmake
include(FetchContent)

FetchContent_Declare(
    paramreg
    GIT_REPOSITORY https://github.com/KLOPERDANEZ/param-registry.git
    GIT_TAG        v1.0.0)          # pin a tag / commit
FetchContent_MakeAvailable(paramreg)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE paramreg::paramreg)
```

That is enough for `#include <paramreg/paramreg.hpp>`. When added as a subproject,
paramreg's dev targets (tests/examples/benchmarks/adapters) and install rules stay
**off** by default, so it never pollutes your build or install tree. A complete,
network-free example consumer lives in
[`packaging/fetchcontent/`](packaging/fetchcontent/README.md).

### Conan (2.x)

Add a consumer `conanfile.py` (the modern Conan 2 idiom):

```python
from conan import ConanFile
from conan.tools.cmake import cmake_layout

class AppConan(ConanFile):
    settings = "os", "compiler", "build_type", "arch"
    generators = "CMakeToolchain", "CMakeDeps"

    def requirements(self):
        self.requires("paramreg/1.0.0")

    def layout(self):
        cmake_layout(self)
```

`CMakeLists.txt`:

```cmake
find_package(paramreg CONFIG REQUIRED)
target_link_libraries(app PRIVATE paramreg::paramreg)   # + paramreg::providers if needed
```

Build (Conan 2 generates a `CMakePresets` you configure against):

```sh
conan install . --build=missing -s compiler.cppstd=17
cmake --preset conan-release
cmake --build --preset conan-release
```

The preset name follows the build type (`conan-release` here; use
`-s build_type=Debug` → `conan-debug`). A terse `conanfile.txt` with
`[requires] paramreg/1.0.0` and `[generators] CMakeDeps CMakeToolchain` also
works if you prefer it. The recipe (`packaging/conan/conanfile.py`) reuses the
project's own CMake install rules; being header-only, `package_id()` clears to a
single binary id. See [`packaging/conan/README.md`](packaging/conan/README.md).

### vcpkg

Add to your `vcpkg.json`:

```json
{ "name": "my-app", "version": "0.1.0", "dependencies": [ "paramreg" ] }
```

Then configure with the vcpkg toolchain and use plain `find_package`:

```cmake
find_package(paramreg CONFIG REQUIRED)
target_link_libraries(app PRIVATE paramreg::paramreg)   # + paramreg::providers if needed
```

The port (`packaging/vcpkg/`) is a thin overlay that runs the project's install
rules. See [`packaging/vcpkg/README.md`](packaging/vcpkg/README.md).

---

### pkg-config

After `cmake --install`, a `paramreg.pc` is installed to `<libdir>/pkgconfig`, so
non-CMake builds can use `pkg-config --cflags --libs paramreg` (yields
`-I<includedir> -pthread`).

### Single-header (amalgamation)

For drop-in use without CMake or a package manager, paramreg ships a
pre-generated **single self-contained header** at
[`single_include/paramreg/paramreg.hpp`](single_include/paramreg/paramreg.hpp).
It inlines the entire `include/paramreg/` tree into one file, so you only need
that one header on your include path:

```sh
# Copy single_include/paramreg/paramreg.hpp into your project, then:
g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Isingle_include app.cpp -o app
```

It is the same public API as the modular headers and builds warning-free under
`-std=c++17` and `-std=c++20` (threads still required, keep `-pthread`). The
opt-in extension packs (`<paramreg/ext/chrono.hpp>`,
`<paramreg/ext/containers.hpp>`) are **not** part of the amalgamation by design;
use the modular `include/` tree if you need them.

**Regenerating** (after editing anything under `include/paramreg/`):

```sh
python3 scripts/amalgamate.py            # rewrites single_include/paramreg/paramreg.hpp
python3 scripts/amalgamate.py --check    # CI-friendly: fails if the committed file is stale
```

## Supported types

Built-in `Converter<T>` specializations (`include/paramreg/traits/converter.hpp`):

| Type | Accepted string forms |
|---|---|
| `bool` | `true`/`false`/`1`/`0`/`yes`/`no`/`on`/`off` (case-insensitive) |
| `short`, `int`, `long`, `long long` | decimal integers, range-checked |
| `unsigned short/int/long/long long` | decimal integers, negatives rejected, range-checked |
| `float`, `double` | floating-point literals |
| `std::string` | identity (verbatim) |
| `std::wstring` | UTF-8 ⇄ UTF-16/UTF-32, implemented from scratch (no `<codecvt>`, no deps) |
| any `enum` / `enum class` | underlying integer, or registered names via `EnumNames<E>` |
| **your type `T`** | specialize `paramreg::Converter<T>` — no core edits |

Opt-in extension packs (separate headers, not pulled in by the umbrella):

| Header | Types | Accepted string forms |
|---|---|---|
| `<paramreg/ext/chrono.hpp>` | any `std::chrono::duration<Rep, Period>` | `"300ms"`, `"1.5s"`, `"500us"`/`"µs"`, `"10ns"`, `"5min"`, `"2h"`, `"1d"`, or a bare number in the target's units |
| `<paramreg/ext/containers.hpp>` | `std::vector`, `std::list`, `std::set`, `std::unordered_set`, `std::map`, `std::unordered_map` | delimited (`,` items, `=` key/value by default; configurable via `ContainerFormat<C>`) |

Conversion failures raise `paramreg::ConversionError` (subclass of
`std::runtime_error`), which `applyRaw` records as an error while preserving the
previous value.

---

## Requirements & compatibility

- **Header-only.** Just add the include path(s); nothing to compile or link for the
  library itself.
- **C++17 and C++20.** Builds warning-free under both with
  `-Wall -Wextra -Wpedantic`. Under C++20 it uses
  `std::atomic<std::shared_ptr>`; under C++17 it compiles a mutex-guarded fallback
  taken only on the rare update path.
- **No runtime dependencies** beyond the C++ standard library and a threads
  implementation (link `-pthread` / `Threads::Threads`).
- **CMake** 3.16 or newer (developed against 3.28).

### Tested compilers

Every push and pull request is built **and** tested on GitHub Actions across the
matrix below (each entry runs the full test + example + adapter suite via CTest).
The primary `{gcc, clang} × {C++17, C++20} × {Debug, Release}` matrix, the
dedicated gcc-14 job, and the MSVC/macOS jobs enforce warnings-as-errors
(`-Werror` / `/WX`); the broad version sweeps build and test without `-Werror`
so a version-specific compiler warning never fails the sweep. The `.clang-format`
and `.clang-tidy` gates run on the same CI. Locally the library is additionally
built and tested with **g++ 13.3** under `-std=c++17` and `-std=c++20`.

| Toolchain | Versions | Standards | Platform |
| --- | --- | --- | --- |
| **GCC** | 9 – 14 | C++17 and C++20 | Ubuntu |
| **Clang** | 11 – 19 | C++17 and C++20 | Ubuntu, libstdc++ |
| **MSVC** | Visual Studio (windows-latest) | `/std:c++17`, `/std:c++20` | Windows |
| **Apple Clang** | Xcode (macos-latest) | C++17, C++20 | macOS, libc++ |

The version floor (gcc-9 / clang-11) is the oldest each compiler is installable
at on current GitHub-hosted runners without containers. The single C++20-only
construct (`std::atomic<std::shared_ptr>`) sits behind
`__cpp_lib_atomic_shared_ptr`, so the C++20 rows compile even where the standard
library lacks that feature — they take the mutex-guarded fallback.

---

## Documentation

Full API reference (generated with Doxygen from the public headers) is published
to GitHub Pages: <https://kloperdanez.github.io/param-registry/>. Build it
locally with `doxygen Doxyfile`, or `cmake --build build --target docs` after
configuring with `-DPARAMREG_BUILD_DOCS=ON`. See [`docs/README.md`](docs/README.md).

---

## Contributing

Contributions are welcome! Please read **[CONTRIBUTING.md](CONTRIBUTING.md)** for
how to build and test (CMake options, CTest, the built-in harness in
`tests/framework/`), run the sanitizer / coverage / fuzzing workflows, satisfy
the clang-format / clang-tidy gates, and the pull-request and commit conventions.
Everyone participating is expected to follow the
**[Code of Conduct](CODE_OF_CONDUCT.md)** (Contributor Covenant v2.1).

Found a security issue? Please **do not** open a public issue — see
**[SECURITY.md](SECURITY.md)** and use GitHub private vulnerability reporting.
The `[Unreleased]` section of the **[CHANGELOG](CHANGELOG.md)** tracks changes
since the last release.

---

## License

MIT — see [LICENSE](LICENSE). Copyright (c) 2026 Maksim Karpunkin.

---

## Support

If `paramreg` saves you time, consider supporting its development:

[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-donate-ffdd00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/kloperdane3)

Or just the plain link: <https://buymeacoffee.com/kloperdane3>
