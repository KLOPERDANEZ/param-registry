# Consuming paramreg via Conan

`paramreg` is a header-only package. The recipe in `conanfile.py` reuses the
project's own CMake install rules, so the packaged artifact is exactly the
installed header tree plus the generated `paramregConfig.cmake` /
`paramregConfigVersion.cmake`. Consumers use standard CMake `find_package`.

Requires Conan 2.x.

## Create the package locally

The recipe lives in `packaging/conan/`, but the sources it packages
(`CMakeLists.txt`, `cmake/`, `include/`, `providers/`, `LICENSE`) live at the
repository root. In Conan 2.x, `exports_sources` globs resolve relative to the
recipe's own directory, so the recipe uses an explicit `export_sources()`
method that copies those files from the repo root (two levels up). You can
therefore run `conan create` from anywhere:

```sh
conan create packaging/conan/conanfile.py --version 1.0.0 \
    -s compiler.cppstd=17
# and, to validate C++20 too:
conan create packaging/conan/conanfile.py --version 1.0.0 \
    -s compiler.cppstd=20
```

Because the library is header-only, `package_id()` calls `self.info.clear()`,
so a single binary package id is produced regardless of compiler / build type.

## Consume it

`conanfile.txt`:

```ini
[requires]
paramreg/1.0.0

[generators]
CMakeDeps
CMakeToolchain
```

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
project(app CXX)
set(CMAKE_CXX_STANDARD 17)

find_package(paramreg CONFIG REQUIRED)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE paramreg::paramreg)
# For the bundled in-memory provider:
#   target_link_libraries(app PRIVATE paramreg::providers)
```

Build:

```sh
conan install . --output-folder=build --build=missing -s compiler.cppstd=17
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake
cmake --build build
```

`example_consumer.cpp` in this directory is a ready-to-compile `main.cpp` for
the snippet above.

## Targets exposed

| Target                 | Header entry point                     |
|------------------------|----------------------------------------|
| `paramreg::paramreg`   | `<paramreg/paramreg.hpp>` (core)       |
| `paramreg::providers`  | `<inmemory/InMemoryProvider.hpp>`      |

Format adapters (`flat` / `json`) live under `adapters/` and are intentionally
not packaged as part of the core; copy the header you need into your project or
add it as a separate include path.
