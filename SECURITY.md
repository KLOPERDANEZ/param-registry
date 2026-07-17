# Security Policy

**paramreg** is a header-only C++ library that parses untrusted input: format
adapters (JSON, INI/flat) turn documents into `key -> string` pairs, providers
read files/environment, and `Converter<T>` specializations parse individual
values. Because the library may sit on a path that ingests attacker-controlled
configuration, we take memory-safety and denial-of-service issues seriously.

## Supported versions

paramreg follows [Semantic Versioning](https://semver.org/). Security fixes are
applied to the latest release line; older majors are not maintained.

| Version | Supported          |
| ------- | ------------------ |
| 1.0.x   | :white_check_mark: |
| < 1.0   | :x:                |

## Reporting a vulnerability

**Please do not report security vulnerabilities through public GitHub issues,
pull requests, or discussions.**

Instead, use GitHub's **private vulnerability reporting**:

1. Go to the repository's **Security** tab:
   <https://github.com/KLOPERDANEZ/param-registry/security/advisories/new>
2. Click **Report a vulnerability** and fill in the advisory form.

This opens a private channel visible only to you and the maintainers.

Please include, as far as you can:

- The affected component (adapter / provider / converter / core) and version or
  commit.
- A minimal reproducer — ideally the exact input document or `key -> string`
  pair — and the build configuration (compiler, C++ standard, sanitizer).
- The observed impact (crash, out-of-bounds read/write, excessive memory or CPU,
  stack overflow, etc.) and any stack traces or sanitizer output.

### Response expectations

- **Acknowledgement:** within 5 business days.
- **Assessment & triage:** we aim to confirm and classify the issue within 14
  days.
- **Fix & disclosure:** coordinated through the GitHub Security Advisory. We will
  keep you informed of progress and credit you in the advisory unless you prefer
  to remain anonymous.

## Scope & hardening notes

The following areas are the most security-relevant and are actively hardened and
continuously fuzzed in CI (libFuzzer under Clang, plus standalone corpus-replay
smoke tests under GCC — targets `paramreg_fuzz_json`, `paramreg_fuzz_utf8`,
`paramreg_fuzz_chrono`, `paramreg_fuzz_containers`):

- **Vendored JSON parser** (`adapters/json/detail/`). A from-scratch,
  recursive-descent parser. It enforces a **configurable maximum nesting depth**
  (default 200) so a maliciously deep document is rejected with a `ParseError`
  rather than overflowing the native stack (`parse(text, maxDepth)` overrides the
  limit). Malformed input must always yield a `ParseError`, never undefined
  behavior or a crash.
- **UTF-8 / wide-string conversion** (`std::wstring` converter). Implemented from
  scratch (no `<codecvt>`); fuzzed against invalid/truncated byte sequences and
  surrogate handling.
- **`std::chrono` and container converters** (opt-in `ext/` headers). Fuzzed
  against malformed durations and delimited sequences/maps.
- **Providers** (`env`, `file`, `layered`). Parse environment variables and
  files into raw pairs. Malformed input is surfaced as errors on the cold
  `applyRaw` write path and never aborts an all-or-nothing batch improperly.

CI additionally enforces clean AddressSanitizer / UndefinedBehaviorSanitizer /
ThreadSanitizer runs, cppcheck, clang-tidy, and CodeQL on every push and pull
request.

If you find a way to make any parser crash, read/write out of bounds, exhaust
memory, or recurse without bound, that is in scope — please report it privately
as described above.
