# Consuming paramreg via CMake FetchContent

`paramreg` is header-only and ships a modern CMake `INTERFACE` target, so a
downstream project can pull it in with `FetchContent` and just link
`paramreg::paramreg`.

## Minimal integration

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

That is enough for `#include <paramreg/paramreg.hpp>`. `paramreg::paramreg`
also carries the C++17 requirement and links `Threads::Threads` transitively.

## Using the bundled in-memory provider

The optional in-memory provider (`<inmemory/InMemoryProvider.hpp>`) is exposed
as a companion target:

```cmake
target_link_libraries(app PRIVATE paramreg::paramreg paramreg::providers)
```

## This directory

This folder is a complete, self-contained example consumer:

- `CMakeLists.txt` — declares the dependency and one executable.
- `main.cpp` — declares parameters, reads them on the hot path, applies a
  runtime update through the bundled provider, and checks a subscription fires.

By default it consumes the paramreg checkout **two directories up** (this repo),
so it builds without network access:

```sh
cmake -S . -B build
cmake --build build
./build/fetchcontent_consumer      # prints "paramreg FetchContent consumer: PASS"
ctest --test-dir build --output-on-failure
```

Options:

- `-DPARAMREG_FROM_GIT=ON` — fetch a tagged release from GitHub instead of the
  local tree.
- `-DPARAMREG_SOURCE_DIR=/path/to/param-registry` — consume a different local
  checkout.
- `-DCMAKE_CXX_STANDARD=20` — build against C++20 (17 is the default).

## paramreg's own build options

When paramreg is added as a subproject (FetchContent / `add_subdirectory`) its
developer targets stay **off** — tests, examples, benchmarks and adapters are
only built when explicitly enabled (`-DPARAMREG_BUILD_TESTS=ON`, etc.) and its
install rules are disabled by default, so it never pollutes your install tree.
