<!-- Thanks for contributing to paramreg! Please read CONTRIBUTING.md first. -->

## Summary

<!-- What does this PR do and why? -->

## Related issues

<!-- e.g. Fixes #123 / Refs #123 -->

## Type of change

- [ ] Bug fix (non-breaking change that fixes an issue)
- [ ] New feature (non-breaking change that adds functionality)
- [ ] Breaking change (fix or feature that changes existing behavior)
- [ ] Docs / tooling / CI only

## Checklist

- [ ] Change is focused (one logical change).
- [ ] The format-agnostic core stays pure (new formats → `adapters/`, new sources
      → `providers/`, new types → `Converter<T>` specialization).
- [ ] Builds warning-free under **both** C++17 and C++20
      (`-Wall -Wextra -Wpedantic`, `-Werror` via `-DPARAMREG_WERROR=ON`).
- [ ] Added/updated tests in `tests/` (wired into `tests/CMakeLists.txt`); parser
      or converter changes also update the seed corpus under `fuzz/corpus/`.
- [ ] `ctest` passes locally.
- [ ] `clang-format` clean (`pre-commit run --all-files` or the CI dry-run).
- [ ] Relevant sanitizers pass (`PARAMREG_SANITIZER=address|undefined|thread`).
- [ ] Updated `README.md` / `DESIGN.md` if behavior changed.
- [ ] Added an entry under `[Unreleased]` in `CHANGELOG.md`.

## What I verified locally

<!-- e.g. "g++ 13.3 c++17 + c++20 ctest green; TSan on test_stress clean;
     clang-format --dry-run clean". -->
