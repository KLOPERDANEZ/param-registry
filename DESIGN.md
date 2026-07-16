# paramreg — Architecture & Design

`paramreg` is a modern, **header-only** C++17/C++20 library for **declarative,
typed, runtime-updatable** service parameters, fully decoupled from the data
source and the wire format.

- Namespace: `paramreg`
- Include root: `include/paramreg/` — users `#include <paramreg/paramreg.hpp>`
- No external runtime dependencies (C++ standard library only)
- RAII everywhere, no UB, no undefined-behavior aliasing
- Builds clean under `g++ -std=c++17` **and** `-std=c++20` with
  `-Wall -Wextra -Wpedantic`

---

## 1. The single most important invariant: the hot read path

Reading a parameter's current value **must not** touch a provider, perform any
string/type conversion, invoke any callback, allocate memory, or take a global
lock. In steady state a read is:

> one **atomic acquire-load** of a `uint64_t` version counter + a branch +
> an index into an array + return a reference.

### 1.1 How this is achieved

- The `Registry` owns **one immutable `Snapshot`** (`detail/snapshot.hpp`)
  holding a contiguous `std::vector<std::shared_ptr<const void>> slots`, one
  entry per declared parameter. The index is assigned at `declare()` time and
  **never reused**. Each slot points to an immutable heap `T` value
  (`shared_ptr<const T>` type-erased to `shared_ptr<const void>`).

- The registry publishes the current snapshot via
  `std::atomic<std::shared_ptr<const Snapshot>> current_` (C++20) or a
  mutex-guarded `shared_ptr` (C++17 fallback), **plus** a
  `std::atomic<std::uint64_t> version_`.

- Each `Registry` gets a monotonically-increasing integer **id** from a static
  atomic counter (`next_registry_id()`), **never reused**.

- Readers keep a **per-thread cache** indexed by that id
  (`detail/reader_cache.hpp`):

  ```cpp
  struct ReaderCache {
      std::shared_ptr<const Snapshot> keep;   // strong ref keeps `snap` alive
      const Snapshot* snap = nullptr;
      std::uint64_t version = UINT64_MAX;
  };
  static thread_local std::vector<ReaderCache> t_caches;  // indexed by registry id
  ```

- The hot read (`Registry::current_snapshot()`):

  ```cpp
  const std::uint64_t gv = version_.load(std::memory_order_acquire);   // (1)
  auto& caches = detail::reader_caches();
  if (id_ >= caches.size()) caches.resize(id_ + 1);   // RARE: first touch/thread
  ReaderCache& c = caches[id_];
  if (c.version != gv) {                               // RARE: version advanced
      c.keep    = load_current();                      //   only here we touch the
      c.snap    = c.keep.get();                         //   atomic shared_ptr /
      c.version = gv;                                   //   striped lock / refcount
  }
  return *c.snap;                                       // (2) steady state
  ```

  When nothing changed, this is exactly **acquire-load a `uint64` + compare +
  index + return** — no lock, no allocation, no `shared_ptr` refcount touch.

- `Parameter<T>::get()` returns a reference into the cached snapshot slot:

  ```cpp
  const T& get() const {
      const Snapshot& s = registry_->current_snapshot();
      return *static_cast<const T*>(s.slot(index_));
  }
  ```

### 1.2 Hot-path invariant proof

In steady state (`c.version == gv`) the body executes only lines (1) and (2):

1. `version_.load(acquire)` — a single atomic integer load. No lock: `std::atomic<uint64_t>`
   is lock-free on every target of interest.
2. `caches[id_]` — an indexed array access into a `thread_local` vector already
   sized (the resize branch is not taken).
3. `return *c.snap` — `c.snap` is a raw pointer; `slot(index_)` is a
   `vector::operator[]` returning a raw `const void*`; the cast is a no-op.

No provider is consulted, no string/type conversion occurs, no callback runs, no
heap allocation happens, and no mutex or `shared_ptr` refcount is touched. ∎

The rare branch (version changed or first touch) is the **update-detection**
path, not the steady-state path. It is allowed to touch the atomic `shared_ptr`
(which may use the standard library's internal striped lock) and to `resize` the
thread-local cache once per (thread, registry).

---

## 2. Memory-ordering rationale

There are exactly two synchronizing variables: `current_` (the published
snapshot) and `version_` (the generation counter).

**Writer** (`applyRaw`, under `write_mtx_`):

```cpp
store_current(new_snapshot);                       // release-publish the snapshot
version_.fetch_add(1, std::memory_order_release);  // release-bump the version
```

**Reader** (`current_snapshot`):

```cpp
gv = version_.load(std::memory_order_acquire);     // acquire the version
if (c.version != gv) c.keep = load_current();      // acquire-load the snapshot
```

- The writer stores the new snapshot **before** bumping `version_`. The bump is a
  `release` store; the reader's `version_.load(acquire)` establishes a
  happens-before edge. Therefore any reader that observes the *new* `gv` and then
  loads `current_` is guaranteed to see the snapshot the writer published for
  that generation (`store_current` is itself release; `load_current` is acquire).

- A reader that still observes the *old* `gv` keeps using its cached snapshot —
  which is still a valid immutable object (the old `Snapshot` is kept alive by
  the reader cache's `keep` and/or by any other holder). Readers therefore see
  **all-or-nothing**: never a torn or partial batch, because the entire batch is
  one new immutable `Snapshot` swapped in a single atomic store.

- The `version_` gate means the expensive `current_` load happens **only** when
  the generation actually changed. Reusing the `shared_ptr` in `keep` across many
  reads avoids repeated atomic-`shared_ptr` traffic entirely in steady state.

**C++17 vs C++20.** `std::atomic<std::shared_ptr<T>>` requires
`__cpp_lib_atomic_shared_ptr` (C++20 / libstdc++). Under C++17 the code compiles
a mutex-guarded fallback (`current_mtx_` guards a plain `shared_ptr`). This mutex
is taken **only on the rare path** (`load_current`/`store_current`), never in the
steady-state hot read — consistent with the invariant. The selection is a
compile-time `#if` on the feature-test macro, so both standards build clean.

---

## 3. Reader-cache lifetime contract (the Folly-observer contract)

`Parameter<T>::get()` returns `const T&` **into the current thread's cached
snapshot slot**. That reference is valid **until this thread next observes a
version change** — i.e., until the next call to `get()`/`value()` on *any*
parameter of the *same* registry that sees a newer `version_`.

- Safe: read, use immediately, or copy out with `value()` (returns `T` by value
  and may be held indefinitely).
- Unsafe: stash a `const T&` from `get()` in a long-lived location and read it
  after the same thread has performed another `get()` that crossed an update.

`value()` is provided for the common "just give me the number" case and for any
value the caller wants to outlive the next update point.

Because `keep` is a `shared_ptr<const Snapshot>`, an old snapshot is not
destroyed while any thread's cache still references it, even after the registry
has swapped in a newer one. There is no use-after-free across the swap.

Note: `declare()` bumps `version_` (it grows the snapshot by one slot). Declaring
a new parameter is a rare structural operation; like any update it invalidates
outstanding `get()` references on the next read, per the contract above. The new
slot is appended and the snapshot is published **before** the version bump, so a
concurrent reader never indexes past the end of the snapshot it is holding.

---

## 4. Public API

```cpp
class Registry {
    template<class T> Parameter<T> declare(std::string name, T def, Validator<T> v = {});
    Group    group(std::string prefix);
    ApplyResult applyRaw(const RawUpdate&, ApplyPolicy = ApplyPolicy::BestEffort);
    void     attach(std::shared_ptr<IProvider>);
    Subscription subscribeGroup(std::string prefix, GroupCallback cb);
};

class Group {   // cheap value type: Registry* + accumulated dotted prefix
    template<class T> Parameter<T> declare(std::string name, T def, Validator<T> v = {});
    Group        group(std::string prefix);              // child = prefix + "." + name
    Subscription subscribeGroup(std::string prefix, GroupCallback cb);
};

template<class T> class Parameter {   // lightweight copyable handle
    const T&     get() const;                            // HOT PATH (§1)
    T            value() const;                          // copy-out convenience
    Subscription subscribe(std::function<void(const T&)> cb) const;
    const std::string& name() const;
};

template<class T> using Validator = std::function<bool(const T&)>;  // empty = always valid
enum class ApplyPolicy { BestEffort, AllOrNothing };
```

`Parameter<T>` is a copyable handle holding `Registry*` + slot index + cached
name. `Group` is a copyable value referring to its `Registry` and prefix.

---

## 5. Provider abstraction (format-agnostic)

Providers speak **raw string** key/value. Formats (JSON/TOML/XML/YAML) are
**external adapters** that produce `key -> string` maps and are *not* part of
core.

```cpp
using RawKey = std::string;
struct RawUpdate {
    std::vector<std::pair<RawKey, std::string>> values;  // key -> raw string
    bool full = false;   // true => full snapshot: absent keys reset to declared default
};
using UpdateSink = std::function<void(const RawUpdate&)>;

class IProvider {
public:
    virtual ~IProvider() = default;
    virtual void start(UpdateSink sink) = 0;
    virtual void stop() noexcept = 0;
};
```

`providers/inmemory/InMemoryProvider.hpp` is a thread-safe in-memory provider for
tests/examples: `set(key,value)`, `erase(key)`, `publishSnapshot()`. `set()`
pushes a partial update; `erase()` and `publishSnapshot()` push a full snapshot.

`Registry::attach()` records the provider and wires its sink to `applyRaw`. The
`Registry` destructor `stop()`s every attached provider first, so no sink can
fire into a destroyed registry.

---

## 6. Apply / update semantics (the rare write path)

`applyRaw` serializes writers with `write_mtx_`; **readers are never blocked**.
Steps (all under `write_mtx_`):

1. Copy the current `Snapshot`'s slot vector into a candidate vector.
2. For each key: resolve the target parameter; convert the raw string via
   `Converter<T>::from_string`. If conversion **throws** or the validator returns
   **false**, that parameter **keeps its previous value** (best-effort) and an
   error is recorded in `ApplyResult::errors`.
3. If `full == true`, every declared parameter **not present** in the update is
   staged back to its **declared default**.
4. For each staged value, compare to the old value via `Converter<T>::equals`.
   **Only actually-changed slots** get a fresh `shared_ptr` and generate a change
   event.
5. If **zero** slots changed: do nothing — no version bump, **no callbacks**.
6. Otherwise publish the new snapshot with one atomic store, then
   `version_.fetch_add(1, release)`.

**`ApplyPolicy::AllOrNothing`**: if *any* known key fails conversion/validation,
the whole batch is aborted — publish nothing, every parameter preserved.
(Unknown keys are recorded as errors but never abort a batch, since they are not
this registry's parameters.)

**Atomicity**: the whole batch becomes one new immutable `Snapshot` swapped in a
single atomic store — readers observe all-or-nothing, never a partial batch.

**Change detection**: callbacks fire **only** on an actual value change.

**Callback dispatch happens AFTER `write_mtx_` is released** and **outside any
internal registry lock**, so user callbacks may re-enter the registry (read,
subscribe, apply) without deadlock.

---

## 7. Subscriptions (RAII, thread-safe, safe unsubscribe)

`class Subscription` is a **move-only RAII** token; its destructor
unsubscribes. `reset()`/`unsubscribe()` are explicit and idempotent.
Default-constructed = empty.

The subscription list (`detail/subscription_list.hpp`) is guarded by **its own
mutex**, independent of the read/write paths. Each subscription is a
`shared_ptr<SubNode>` holding an `atomic<bool> enabled`, the callback, and a
small **drain barrier** (a mutex + condition variable + in-flight counter).

**Dispatch** (`dispatch_node`) — the user callback runs with **no node lock
held**:

```cpp
if (!node->enabled.load(acquire)) return;
{ std::lock_guard g(node->drain_mtx);            // brief: bump in-flight counter
  if (!node->enabled.load(acquire)) return;
  ++node->active; }
auto prev = node->dispatch_thread.exchange(this_thread::get_id());
node->invoke(value);                             // user callback: NO node lock held
node->dispatch_thread.store(prev);
{ std::lock_guard g(node->drain_mtx);            // brief: drop counter, maybe notify
  if (--node->active == 0) node->drain_cv.notify_all(); }
```

The registry collects `shared_ptr` copies of matching enabled nodes **under the
sub mutex**, releases it, and only then dispatches — so **no internal registry
lock is held while a user callback runs**. Crucially, the per-node `drain_mtx` is
held only to adjust the in-flight counter, **never across `invoke()`**. This is
what lets a callback re-enter `applyRaw` and change the very parameter it is
subscribed to: the nested apply re-dispatches the same node on the same thread
without any lock to re-acquire, so there is **no self-deadlock**.

**Unsubscribe** (`SubscriptionList::remove`, called from the token's dtor/reset):

```cpp
// under sub mutex: locate + erase the node from the list
node->enabled.store(false, release);
if (node->dispatch_thread.load(acquire) == this_thread::get_id())
    return;                                      // reentrant self-destroy: skip drain
std::unique_lock g(node->drain_mtx);             // barrier: wait out in-flight calls
node->drain_cv.wait(g, [&]{ return node->active == 0; });
```

Guarantees: after `unsubscribe()` returns, the callback **will not start again**
(`enabled = false`), and any **in-flight** invocation on another thread has
**completed** (drained via the counter).

**Self-deadlock caveat, handled correctly**: destroying a `Subscription` from
**inside its own callback** must not wait for the very call it is running. We
detect same-thread reentrancy via `dispatch_thread` and skip the drain wait —
`enabled = false` alone is sufficient there, since the callback will not be
re-entered after it returns. (Verified by the smoke test.)

**Group subscriptions**: `GroupCallback = std::function<void(const ChangeSet&)>`.
A group subscription fires **once per apply** if any parameter under its prefix
changed; `ChangeSet::keys()` lists the changed keys under that prefix. Prefix
matching is exact-or-`prefix + "."` (see `key_under_prefix`).

---

## 8. Type system / converters (extensible without touching core)

Primary template, left **undefined** so unknown types fail to compile with a
clear "incomplete type" message:

```cpp
template<class T, class Enable = void> struct Converter;   // undefined
```

Contract for a `Converter<T>`:

```cpp
static T           from_string(const std::string& utf8);   // throws ConversionError
static std::string to_string(const T&);                    // round-trip / debug
static bool        equals(const T& a, const T& b);          // default: a == b
```

Built-in specializations (`traits/converter.hpp`):

- `bool` — accepts `true/false/1/0/yes/no/on/off`, case-insensitive.
- signed integers — `short`, `int`, `long`, `long long` (range-checked).
- unsigned integers — `unsigned short/int/long/long long` (reject negatives,
  range-checked).
- `double`, `float`.
- `std::string` — identity.
- `std::wstring` — UTF-8 ⇄ UTF-16/UTF-32 conversion **implemented from scratch**
  in `detail/utf8.hpp`: **no `<codecvt>`**, no deprecated APIs, no external deps.
  Width (`sizeof(wchar_t)`) is detected at compile time so the same code targets
  both Linux (UTF-32) and Windows (UTF-16).
- generic **enum** via `std::enable_if_t<std::is_enum_v<T>>` — converts through
  the underlying integer by default, and consults an optional per-enum
  name↔value map first.

`struct ConversionError : std::runtime_error` (`error.hpp`).

### 8.1 Extension point — specialize `Converter<MyType>` in your own code

```cpp
struct Duration { long ms; };

template <>
struct paramreg::Converter<Duration> {
    static Duration from_string(const std::string& s) {
        return Duration{ paramreg::Converter<long>::from_string(s) };
    }
    static std::string to_string(const Duration& d) {
        return paramreg::Converter<long>::to_string(d.ms);
    }
    static bool equals(const Duration& a, const Duration& b) { return a.ms == b.ms; }
};

// Now usable directly:
auto timeout = reg.declare<Duration>("timeout", Duration{5000});
```

**Core is never edited** to add a type.

### 8.2 Enum name↔value registration

```cpp
enum class Color : int { Red, Green, Blue };

paramreg::EnumNames<Color>::register_name("red",   Color::Red);
paramreg::EnumNames<Color>::register_name("green", Color::Green);
paramreg::EnumNames<Color>::register_name("blue",  Color::Blue);

auto c = reg.declare<Color>("color", Color::Red);
// Now `applyRaw` accepts "blue" (name) or "2" (underlying int); to_string emits "blue".
```

Names are registered during init (before concurrent use). If no names are
registered, the enum converter transparently falls back to the underlying
integer.

---

## 9. File layout

```
include/paramreg/
  paramreg.hpp                 # umbrella; the only header users include
  error.hpp                    # ConversionError
  update.hpp                   # RawKey, RawUpdate, UpdateSink, Validator<T>,
                               #   ApplyPolicy, ChangeSet, GroupCallback, ApplyResult
  provider.hpp                 # IProvider
  parameter.hpp                # Parameter<T> handle
  group.hpp                    # Group value type
  subscription.hpp             # Subscription RAII token
  registry.hpp                 # Registry: hot read path + rare write path + dispatch
  traits/converter.hpp         # Converter<T> + built-ins + enum + EnumNames<E>
  ext/chrono.hpp               # opt-in: Converter for std::chrono::duration<...>
  ext/containers.hpp           # opt-in: Converter for vector/list/set/map/...
  detail/snapshot.hpp          # immutable Snapshot (slot vector)
  detail/reader_cache.hpp      # thread_local per-registry ReaderCache
  detail/subscription_list.hpp # SubNode + SubscriptionList + dispatch_node
  detail/utf8.hpp              # from-scratch UTF-8 <-> wide conversion
providers/inmemory/
  InMemoryProvider.hpp         # thread-safe in-memory provider (tests/examples)
tests/
  framework/paramreg_test.hpp  # tiny zero-dependency test harness
  test_*.cpp                   # unit tests (incl. test_ext_types.cpp)
```

The `ext/` headers are opt-in and are **not** included by the umbrella
`paramreg.hpp`; they only add `Converter<T>` specializations, so the core is
never touched.

---

## 10. Building & testing

Header-only: add `include/` (and `providers/` if you use the bundled provider)
to your include path. The shipped CMake `INTERFACE` target exposes
`paramreg::paramreg` (and `paramreg::providers`) via `find_package`, FetchContent,
Conan or vcpkg — see the README "Integration" section. All non-template globals
use C++17 `inline` (function-local statics / `inline` functions) so the library
stays header-only with no ODR issues.

Tests and examples build via CMake + CTest (both standards must pass with zero
warnings under `-Wall -Wextra -Wpedantic`):

```sh
cmake -S . -B build/c17 -DCMAKE_CXX_STANDARD=17 \
    -DPARAMREG_BUILD_TESTS=ON -DPARAMREG_BUILD_EXAMPLES=ON \
    -DPARAMREG_BUILD_ADAPTERS=ON -DPARAMREG_BUILD_BENCHMARKS=ON
cmake --build build/c17 -j && (cd build/c17 && ctest --output-on-failure)
# repeat with -B build/c20 -DCMAKE_CXX_STANDARD=20
```

The `tests/` suite covers: every built-in type incl. an enum and `std::wstring`
plus the opt-in `ext/` chrono and container types; hot-path reads; partial +
full-snapshot updates via `InMemoryProvider`; change-only callbacks (same value
⇒ no callback, new value ⇒ callback); validator rejection preserving the old
value; conversion failure preserving the old value; RAII and explicit
unsubscribe; cross-thread unsubscribe drain; group subscriptions; `AllOrNothing`
rollback; unknown-key handling; and reentrant self-unsubscribe from inside a
callback.

Additionally validated (not required, developer checks): clean under
`-fsanitize=address,undefined` on both standards, and race-free under
`-fsanitize=thread` with 4 concurrent readers against a hot writer loop.
