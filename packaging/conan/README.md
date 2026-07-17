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
# The recipe pins version = "1.0.0", so no --version flag is needed.
conan create packaging/conan/conanfile.py -s compiler.cppstd=17
# and, to validate C++20 too:
conan create packaging/conan/conanfile.py -s compiler.cppstd=20
```

Because the library is header-only, `package_id()` calls `self.info.clear()`,
so a single binary package id is produced regardless of compiler / build type.

## Consume it

The recommended, modern Conan 2 flow is a consumer `conanfile.py` plus the
generated CMake presets.

`conanfile.py`:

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
cmake_minimum_required(VERSION 3.23)
project(app CXX)

find_package(paramreg CONFIG REQUIRED)

add_executable(app main.cpp)
target_link_libraries(app PRIVATE paramreg::paramreg)
# For the bundled in-memory provider:
#   target_link_libraries(app PRIVATE paramreg::providers)
```

Build with `conan install` + CMake presets:

```sh
conan install . --build=missing -s compiler.cppstd=17
cmake --preset conan-release
cmake --build --preset conan-release
./build/Release/app
```

`conan install` writes a `CMakeUserPresets.json` that includes the generated
`conan-release` preset (its name follows the build type; a Debug install yields
`conan-debug`). This directory ships both halves of the example: use
`consumer_conanfile.py` as the consumer recipe and `example_consumer.cpp` as a
ready-to-compile `main.cpp` for the `CMakeLists.txt` above.

### Terse alternative: `conanfile.txt`

If you prefer not to write a recipe, a `conanfile.txt` works the same way:

```ini
[requires]
paramreg/1.0.0

[generators]
CMakeDeps
CMakeToolchain
```

Consume it with the identical `conan install` + `cmake --preset` commands
shown above.

## Targets exposed

| Target                 | Header entry point                     |
|------------------------|----------------------------------------|
| `paramreg::paramreg`   | `<paramreg/paramreg.hpp>` (core)       |
| `paramreg::providers`  | `<inmemory/InMemoryProvider.hpp>`      |

Format adapters (`flat` / `json`) live under `adapters/` and are intentionally
not packaged as part of the core; copy the header you need into your project or
add it as a separate include path.
