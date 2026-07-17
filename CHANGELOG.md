# Changelog

All notable changes to **paramreg** are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

_Nothing yet._

## [1.0.0] - 2026-07-17

Initial public release of paramreg — a declarative, typed, runtime-updatable
parameter registry for modern C++, with a lock-free hot read path, fully
decoupled from data source and wire format. Header-only, no dependencies beyond
the standard library and a threads implementation, buildable under C++17 **and**
C++20.

### Added

- **Typed parameters.** `declare<T>(name, default, validator)` for `bool`, all
  integer widths, `float`/`double`, `std::string`, `std::wstring`, and enums,
  extensible to any type by specializing `Converter<T>` without touching the
  core.
- **Lock-free hot read path.** `Parameter<T>::get()` returns a `const T&` from an
  immutable snapshot via a per-thread cache gated on an atomic version counter —
  no lock, no allocation, no string parsing in steady state (verified: 1,000,000
  steady-state reads perform 0 heap allocations).
- **Atomic, all-or-nothing updates.** A whole batch becomes one immutable
  snapshot swapped in a single atomic store; readers never observe a torn update.
  `ApplyPolicy::AllOrNothing` rolls back the batch if any known key fails
  conversion or validation.
- **Change-only callbacks.** Per-parameter and per-group subscriptions fire only
  on an actual value change; RAII `Subscription` tokens unsubscribe and drain
  in-flight callbacks on destruction, and self-unsubscription from inside a
  callback is safe.
- **Hierarchical names.** `group("a").group("b").declare("c", …)` declares
  `a.b.c`.
- **Format-agnostic core** with external **adapters** (shipped: JSON via a
  from-scratch vendored parser, INI/flat) and **providers** exchanging raw
  `key -> string` pairs. Bundled `InMemoryProvider`.
- **Extension packs** (opt-in headers, not pulled in by the umbrella):
  `<paramreg/ext/chrono.hpp>` for any `std::chrono::duration`, and
  `<paramreg/ext/containers.hpp>` for `vector`/`list`/`set`/`unordered_set`/
  `map`/`unordered_map`.
- **Packaging & integration.** Modern CMake `INTERFACE` targets
  `paramreg::paramreg` and `paramreg::providers`, with `find_package`,
  `FetchContent`, Conan (2.x), and vcpkg consumption paths.

### Hardening (P0/P1)

- **Sanitizer CI.** Clean AddressSanitizer / UndefinedBehaviorSanitizer /
  ThreadSanitizer runs wired through `PARAMREG_SANITIZER`, plus a `test_stress`
  target (concurrent readers + `applyRaw` writers + subscribe/unsubscribe churn,
  including a self-unsubscribing callback) as the primary TSan target.
- **Fuzzing.** libFuzzer targets (`paramreg_fuzz_json`, `paramreg_fuzz_utf8`,
  `paramreg_fuzz_chrono`, `paramreg_fuzz_containers`) under Clang, plus
  standalone corpus-replay smoke tests under any compiler, gated by
  `PARAMREG_BUILD_FUZZERS` and seeded from `fuzz/corpus/`.
- **JSON parser depth guard.** The recursive-descent JSON parser enforces a
  configurable maximum nesting depth (default 200); documents nested deeper are
  rejected with a `ParseError` instead of overflowing the native stack.
- **Bundled providers.** Portable, zero-dependency `EnvProvider` (one-shot env
  read), `FileProvider` (parser-injected file load with optional mtime watch and
  `reload()`), and `LayeredProvider` (precedence-ordered merge of child
  providers).
- **Introspection.** `list()`, `snapshotValues()`, `contains()`, and `valueOf()`
  cold-path queries that take exactly one snapshot and never touch the hot read
  path.
- **Parameter metadata & range validation.** `ParamOptions<T>` carrying
  `description`, `unit`, a validator, and recorded numeric min/max, with
  `range<T>(lo, hi)` / `rangeOptions<T>(lo, hi)` helpers.
- **Callback error handler.** `setCallbackErrorHandler(...)` observes exceptions
  thrown by subscriber callbacks (the published snapshot is not rolled back and
  sibling subscribers still fire); a throwing handler is contained.
- **Coverage.** gcov/lcov instrumentation via `PARAMREG_COVERAGE`, uploaded to
  Codecov in CI.

[Unreleased]: https://github.com/KLOPERDANEZ/param-registry/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/KLOPERDANEZ/param-registry/releases/tag/v1.0.0
