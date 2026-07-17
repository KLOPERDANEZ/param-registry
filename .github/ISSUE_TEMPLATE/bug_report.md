---
name: Bug report
about: Report incorrect behavior, a crash, or a build failure
title: "[bug] "
labels: bug
assignees: ''
---

## Summary

<!-- A clear, one-line description of the bug. -->

## Component

<!-- Which part is affected? -->
- [ ] Core (`include/paramreg/`)
- [ ] Provider (env / file / layered / in-memory)
- [ ] Adapter (JSON / flat)
- [ ] Extension pack (`ext/chrono` / `ext/containers`)
- [ ] Build / packaging (CMake, Conan, vcpkg, FetchContent)
- [ ] Other / not sure

## Steps to reproduce

<!-- Minimal, self-contained reproducer. Include the exact input document or
     key/value pairs if a parser/converter is involved. -->

```cpp
// minimal example
```

## Expected behavior

<!-- What you expected to happen. -->

## Actual behavior

<!-- What actually happened. Include full compiler/sanitizer output or stack
     traces where relevant. -->

## Environment

- paramreg version / commit:
- Compiler and version (e.g. g++ 13.3, clang 18, MSVC):
- C++ standard (17 / 20):
- OS / platform:
- Sanitizer, if any (address / undefined / thread):
- CMake version:

## Additional context

<!-- Anything else that might help — links, related issues, workarounds. -->

> If this is a **security** vulnerability (memory safety, DoS, parser crash on
> untrusted input), please do **not** file a public issue. See
> [SECURITY.md](../../SECURITY.md).
