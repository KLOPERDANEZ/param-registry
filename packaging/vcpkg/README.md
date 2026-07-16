# Consuming paramreg via vcpkg

`paramreg` is header-only and installs a standard CMake package config, so vcpkg
integration is a thin port that runs the project's own install rules.

## As a manifest dependency

Add `paramreg` to your project's `vcpkg.json`:

```json
{
  "name": "my-app",
  "version": "0.1.0",
  "dependencies": [ "paramreg" ]
}
```

Then configure with the vcpkg toolchain and use plain CMake `find_package`:

```cmake
find_package(paramreg CONFIG REQUIRED)
target_link_libraries(app PRIVATE paramreg::paramreg)
# bundled provider:
#   target_link_libraries(app PRIVATE paramreg::providers)
```

```sh
cmake -S . -B build \
    -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

## Files in this directory

- `vcpkg.json` — the port manifest. It declares the header-only helpers
  `vcpkg-cmake` and `vcpkg-cmake-config` as host dependencies.
- `portfile.ptx` — the port build script. **In a real overlay this file is named
  `portfile.cmake`**; it is kept as `.ptx` here so it is not mistaken for a
  buildable CMake file inside this repo. It fetches the tagged source, runs the
  project's CMake install with the dev targets off, and fixes up the config
  location to `share/paramreg`.
- `usage` — the message vcpkg prints after install, showing the CMake targets.

## Registering the port (overlay)

To try the port before it lands in the vcpkg registry, use an overlay:

```sh
mkdir -p my-overlay/paramreg
cp packaging/vcpkg/vcpkg.json          my-overlay/paramreg/vcpkg.json
cp packaging/vcpkg/portfile.ptx        my-overlay/paramreg/portfile.cmake
cp packaging/vcpkg/usage               my-overlay/paramreg/usage

vcpkg install paramreg --overlay-ports=my-overlay
```

Before publishing, fill in the real `SHA512` in `portfile.cmake` (vcpkg prints
the expected value on the first `vcpkg install` run) and confirm `REF`/`REPO`
point at the intended release tag.

## Targets exposed

| Target                 | Header entry point                     |
|------------------------|----------------------------------------|
| `paramreg::paramreg`   | `<paramreg/paramreg.hpp>` (core)       |
| `paramreg::providers`  | `<inmemory/InMemoryProvider.hpp>`      |
