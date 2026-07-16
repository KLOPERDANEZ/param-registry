# paramreg format adapters

**Format adapters live OUTSIDE the paramreg core.** The core
(`include/paramreg/**`) only ever speaks raw string key/value pairs. It knows
nothing about JSON, INI, TOML, XML or YAML. Everything in this directory is
**optional** and lives under `adapters/` — deliberately *not* under
`include/paramreg/` — so a user who doesn't need a given format never compiles or
links it.

```
document (JSON / INI / TOML / …)
        │   ┌───────────────────────────────┐
        └──▶│  adapter  (this directory)     │  parse + flatten nested
            │  format  ->  key -> string map │  structure to dotted keys
            └───────────────┬───────────────┘
                            │  std::vector<std::pair<std::string,std::string>>
                            ▼
            paramreg::RawUpdate{ .values = … }
                            │
              ┌─────────────┴─────────────┐
              ▼                           ▼
   Registry::applyRaw(update)     a provider's UpdateSink
                            │
                            ▼
              typed Parameter<T>::get()   (core does the T conversion)
```

## The adapter contract

An adapter is a free function (header-only, in its own namespace) that takes a
formatted document and returns the exact type the core consumes for a batch:

```cpp
using KeyValues = std::vector<std::pair<std::string, std::string>>;
KeyValues parse(const std::string& document /*, options… */);
```

That vector is dropped straight into `paramreg::RawUpdate::values`. Rules every
adapter follows:

1. **Flatten nested structure to dotted hierarchical keys.**
   `{"net":{"timeout_ms":3000}}` becomes `"net.timeout_ms" = "3000"`. This matches
   how parameters are declared in the core (`reg.declare<int>("net.timeout_ms", …)`
   or `reg.group("net").declare<int>("timeout_ms", …)`).

2. **Arrays become indexed keys.** `{"servers":["a","b"]}` becomes
   `"servers.0" = "a"`, `"servers.1" = "b"`.

3. **Scalars are stringified, never type-interpreted.** The adapter emits
   strings only. Turning `"3000"` into an `int`, `"true"` into a `bool`, or
   `"0.25"` into a `double` is the job of the core `Converter<T>` at `applyRaw`
   time — the adapter must not second-guess the declared type. This keeps the
   core the single source of truth for typing and validation.

4. **No external dependency for the built-in adapters.** Both adapters shipped
   here are zero-dependency (the JSON one vendors a small parser entirely inside
   `adapters/json/detail/`). This is a demonstration constraint, not a
   requirement of the contract — see "Third-party-backed adapters" below.

Because the output is just a key -> string map, an adapter can feed the core two
ways, both shown in `example_adapter_usage.cpp`:

- **Directly:** `reg.applyRaw(paramreg::RawUpdate{ parse(doc), /*full=*/false });`
- **Through a provider:** hand the pairs to something implementing `IProvider`
  (e.g. `InMemoryProvider::set`) whose sink is wired to `applyRaw` via
  `Registry::attach`.

Set `RawUpdate::full = true` when the document is a *complete* configuration
snapshot: the core then resets any declared parameter absent from the map back to
its declared default. Use `full = false` for a partial patch.

## Shipped adapters

### `flat/FlatAdapter.hpp` — INI-with-dotted-sections, zero deps

Line-based `key = value` (`:` also accepted). `#` / `;` start comments;
`[section.sub]` headers prefix subsequent keys into dotted form; values may be
single- or double-quoted to preserve surrounding spaces or a literal `#`/`;`.
Returns the flat key -> string list directly.

### `json/JsonAdapter.hpp` — JSON, zero deps

Flattens objects (dotted keys), arrays (indexed keys `.0`, `.1`, …) and scalars
(stringified). It depends **only** on a small, from-scratch JSON parser vendored
entirely under `json/detail/json_parser.hpp` — no third-party library, and
nothing added to the core include tree. The parser supports the full JSON grammar
(objects, arrays, strings with `\uXXXX` + surrogate pairs, numbers,
`true`/`false`/`null`). Numbers are carried as their original textual token so
integers stringify without a spurious `.0`.

Notes on scalar stringification:
- `true`/`false` -> `"true"`/`"false"` (accepted by the core `bool` converter).
- `null` -> `""` (empty string). The core has no "unset" concept; a caller who
  wants null to mean "revert to default" filters those keys out before applying.

## Third-party-backed adapters (TOML / XML / YAML)

The contract makes the core format-agnostic, so adding a new format never touches
`include/paramreg/**`. You write **one** thin `parse` function that walks the
third-party library's parse tree and applies the same three rules (dotted keys,
indexed arrays, stringified scalars). Suggested wiring:

### TOML — via [`toml++`](https://github.com/marzer/tomlplusplus) (header-only)

```cpp
// adapters/toml/TomlAdapter.hpp   (depends on <toml++/toml.h>)
#include <toml++/toml.h>
KeyValues parse(const std::string& doc) {
    KeyValues out;
    auto tbl = toml::parse(doc);
    std::function<void(const toml::node&, const std::string&)> walk =
        [&](const toml::node& n, const std::string& prefix) {
            if (auto* t = n.as_table()) {
                for (auto&& [k, v] : *t) walk(v, prefix.empty() ? std::string(k.str())
                                                                : prefix + "." + std::string(k.str()));
            } else if (auto* a = n.as_array()) {
                for (std::size_t i = 0; i < a->size(); ++i)
                    walk(*a->get(i), prefix + "." + std::to_string(i));
            } else {
                out.emplace_back(prefix, /* stringify scalar */ toml_scalar_to_string(n));
            }
        };
    walk(tbl, "");
    return out;
}
```

### YAML — via [`yaml-cpp`](https://github.com/jbeder/yaml-cpp)

```cpp
// adapters/yaml/YamlAdapter.hpp   (links libyaml-cpp)
#include <yaml-cpp/yaml.h>
void flatten(const YAML::Node& n, const std::string& prefix, KeyValues& out) {
    if (n.IsMap())      for (auto it : n) flatten(it.second, join(prefix, it.first.as<std::string>()), out);
    else if (n.IsSequence()) for (std::size_t i = 0; i < n.size(); ++i) flatten(n[i], join(prefix, std::to_string(i)), out);
    else if (n.IsScalar())   out.emplace_back(prefix, n.Scalar());   // already a string
}
```

### XML — via [`pugixml`](https://github.com/zeux/pugixml)

Map element nesting to dotted keys; repeated sibling elements of the same name
map to indexed keys (`item.0`, `item.1`); attributes can become
`element.@attr`; text nodes are the stringified scalar. The exact element->key
convention is a policy choice you encode in that one adapter — the core is
unaffected.

In every case:

- The third-party dependency is confined to *that adapter's* directory and build
  target. Users who don't use TOML never pull in `toml++`.
- The core stays pure C++ standard library, header-only, and format-agnostic.
- The adapter's public surface is still just
  `KeyValues parse(const std::string&)`, so `applyRaw` / provider wiring is
  identical across formats.

## Building the example

```sh
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread \
    -Iinclude -Iproviders -Iadapters \
    adapters/example_adapter_usage.cpp -o build/example17 && ./build/example17
# and again with -std=c++20
```

Both standards build warning-free and the example's built-in checks print
`PASS`.
