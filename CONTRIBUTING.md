# Contributing to paramreg

Thanks for your interest in improving **paramreg** — a header-only C++17/20 typed
runtime parameter registry. This guide covers how to build and test the project,
the developer options, the sanitizer / coverage / fuzzing workflows, the
formatting and linting expectations, and the pull-request flow.

By participating you agree to abide by our
[Code of Conduct](CODE_OF_CONDUCT.md).

---

## Ground rules

- **The core stays pure.** Everything under `include/paramreg/` speaks only raw
  `key -> string` pairs and depends on nothing but the C++ standard library.
  New formats belong in an **adapter** (`adapters/`), new data sources belong in
  a **provider** (`providers/`), and new types are added by specializing
  `Converter<T>` in your own code — never by editing the core.
- **Both standards must build.** The shipped headers compile as **C++17 and
  C++20** under `-Wall -Wextra -Wpedantic`. Do not introduce a C++20-only
  construct without gating it (see how `std::atomic<std::shared_ptr>` sits behind
  `__cpp_lib_atomic_shared_ptr`).
- **Header-only, zero deps.** No new runtime dependency beyond the standard
  library and a threads implementation.
- **Warning-free.** CI builds the whole matrix with `-Werror` / `/WX` via
  `-DPARAMREG_WERROR=ON`; a new warning breaks the build.

---

## Prerequisites

- A C++17 (or C++20) compiler. Locally the project is developed against
  **g++ 13.3**; CI additionally covers GCC 7–14, Clang 6–19, MSVC, and Apple
  Clang.
- **CMake** 3.16 or newer.
- Always compile with a threads implementation (`-pthread` / `Threads::Threads`).

Optional tooling for the full developer loop: `clang-format` (>= 12),
`clang-tidy`, `lcov`, `cppcheck`, and `clang` (for the libFuzzer targets).

---

## Building & testing

The library itself is header-only — there is nothing to compile to *use* it.
The CMake build exists for the developer targets (tests, examples, adapters,
benchmarks, fuzzers) and the install/package rules.

### Configure & run the tests

```sh
cmake -S . -B build/dev -DPARAMREG_BUILD_TESTS=ON      # add -DCMAKE_CXX_STANDARD=20 for C++20
cmake --build build/dev -j
ctest --test-dir build/dev --output-on-failure
```

The suite (`test_types`, `test_update`, `test_callbacks`, `test_group`,
`test_provider`, `test_concurrency`, `test_ext_types`, `test_metadata`,
`test_introspection`, `test_callback_errors`, `test_json_robust`,
`test_provider_env`, `test_provider_file`, `test_provider_layered`,
`test_stress`) uses the tiny built-in harness in `tests/framework/`
(`paramreg_test.hpp`) — **no GoogleTest required**.

### A single example, by hand

```sh
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude -Iproviders \
    examples/01_basic.cpp -o build/ex01 && ./build/ex01
```

### Developer CMake options

All developer targets are **OFF by default** and never build for downstream
consumers. Enable them explicitly:

| Option | Default | Effect |
|---|---|---|
| `PARAMREG_BUILD_TESTS` | OFF | Build the test suite (`tests/`). |
| `PARAMREG_BUILD_EXAMPLES` | OFF | Build `examples/`. |
| `PARAMREG_BUILD_ADAPTERS` | OFF | Build the format adapters (`adapters/`). |
| `PARAMREG_BUILD_BENCHMARKS` | OFF | Build `benchmarks/`. |
| `PARAMREG_BUILD_FUZZERS` | OFF | Build the libFuzzer / standalone-replay targets (`fuzz/`). |
| `PARAMREG_WERROR` | OFF | Treat warnings as errors on the dev targets (CI turns this ON). |
| `PARAMREG_SANITIZER` | `""` | `address` \| `undefined` \| `thread` on the dev targets. |
| `PARAMREG_COVERAGE` | OFF | Instrument dev targets with gcov/llvm-cov. |
| `PARAMREG_INSTALL` | ON at top level | Generate install + package-config rules. |

These flags reach only the dev-only warning/instrumentation target, so the
public `paramreg::paramreg` interface never inherits any of them.

---

## Sanitizers, coverage & fuzzing

### Sanitizers

`PARAMREG_SANITIZER` selects AddressSanitizer, UndefinedBehaviorSanitizer, or
ThreadSanitizer. The `thread` build specifically exercises
`tests/test_stress.cpp` (many concurrent readers + `applyRaw` writers +
subscribe/unsubscribe churn, including a callback that unsubscribes itself).

```sh
cmake -S . -B build/tsan -DPARAMREG_SANITIZER=thread -DPARAMREG_BUILD_TESTS=ON
cmake --build build/tsan -j && ctest --test-dir build/tsan --output-on-failure
```

Swap `thread` for `address` or `undefined` for the other two. New code must stay
data-race clean under TSan and clean under ASan/UBSan in **both** C++17 and
C++20.

### Coverage

```sh
cmake -S . -B build/cov -DPARAMREG_COVERAGE=ON -DPARAMREG_BUILD_TESTS=ON
cmake --build build/cov -j && ctest --test-dir build/cov
```

### Fuzzing

Fuzzers are OFF by default. Under Clang with `-fsanitize=fuzzer` they are real
libFuzzer binaries; under any other compiler the same sources build as
standalone corpus-replay binaries, smoke-tested by ctest (`ctest -R fuzz_smoke`).

```sh
cmake -S . -B build/fuzz -DPARAMREG_BUILD_FUZZERS=ON -DCMAKE_CXX_COMPILER=clang++
cmake --build build/fuzz -j
./build/fuzz/paramreg_fuzz_json -max_total_time=60 fuzz/corpus/json
```

Targets: `paramreg_fuzz_json`, `paramreg_fuzz_utf8`, `paramreg_fuzz_chrono`,
`paramreg_fuzz_containers`. If you touch a parser or converter, add or extend a
seed corpus under `fuzz/corpus/<target>/`.

---

## Formatting & linting

### clang-format

Formatting is enforced in CI (`clang-format` job) and must be clean. The style
lives in `.clang-format` (Google base, 4-space indent, 100-column limit) and
requires **clang-format >= 12**.

```sh
# Format everything you touched, e.g.:
clang-format -i include/paramreg/registry.hpp

# Or replicate the CI check locally:
files=$(find include providers adapters tests examples benchmarks \
          -type f \( -name '*.hpp' -o -name '*.cpp' \))
clang-format --dry-run --Werror --style=file $files
```

Installing the [`pre-commit`](https://pre-commit.com) hooks runs clang-format
(plus trailing-whitespace / end-of-file fixers) automatically:

```sh
pre-commit install
pre-commit run --all-files
```

### clang-tidy

The `.clang-tidy` gate runs over the shipped public headers
(`HeaderFilterRegex: 'paramreg/.*\.hpp$'`) with `--warnings-as-errors='*'` in CI.
Reproduce it locally against a compile database:

```sh
cmake -S . -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DPARAMREG_BUILD_TESTS=ON -DPARAMREG_BUILD_ADAPTERS=ON
run-clang-tidy -p build -warnings-as-errors='*' -quiet
```

Note that `modernize-*` checks pushing C++20-only constructs are deliberately
disabled — the headers must stay C++17-buildable.

### Other CI gates

`cppcheck` (fatal), CodeQL, and MSVC `/analyze` + `include-what-you-use`
(non-fatal, advisory) also run. Keep changes clean against `cppcheck`; the
`.cppcheck-suppressions` file only silences header-only false positives.

---

## Pull-request flow

1. **Fork & branch.** Create a topic branch off `main` (do not commit to `main`
   directly).
2. **Keep the change focused.** One logical change per PR.
3. **Add tests.** New behavior needs a test in `tests/` (wire it into
   `tests/CMakeLists.txt`); parser/converter changes should update the fuzz
   corpus.
4. **Run the local gates.** At minimum: build + `ctest` in both C++17 and C++20,
   `clang-format`, and the relevant sanitizer(s).
5. **Update docs.** Touch `README.md` / `DESIGN.md` when behavior changes, and
   add a note under the `[Unreleased]` section of [CHANGELOG.md](CHANGELOG.md).
6. **Open the PR** using the pull-request template; link any related issue and
   describe what you verified locally.
7. **Green CI.** The full matrix (compilers, sanitizers, coverage, fuzz smoke,
   packaging consumers) must pass before review.

### Commit style

- Prefix the subject with the affected area, e.g. `core:`, `providers:`,
  `adapters:`, `tests:`, `ci:`, `docs:`.
- Write in the imperative mood ("add depth guard", not "added depth guard").
- Keep the subject <= 72 characters; explain the *why* in the body.
- Reference issues with `Fixes #123` / `Refs #123` where relevant.

---

## Reporting bugs & requesting features

Use the GitHub issue templates (bug report / feature request). For **security**
vulnerabilities, do **not** open a public issue — follow
[SECURITY.md](SECURITY.md) and use GitHub private vulnerability reporting.

Thanks for contributing!
