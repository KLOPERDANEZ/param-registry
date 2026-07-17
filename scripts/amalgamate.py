#!/usr/bin/env python3
# =============================================================================
# amalgamate.py — generate a single self-contained header for paramreg.
#
# paramreg is a header-only library whose public API is spread across the
# include/paramreg/*.hpp tree, wired together with internal
#   #include "relative/path.hpp"
# directives. This script inlines that whole graph into ONE header so a
# consumer can drop a single file into their tree and
#   #include <paramreg/paramreg.hpp>
# with nothing else on the include path.
#
# What it does:
#   * Starts from a root header (default: include/paramreg/paramreg.hpp) and
#     walks its internal quoted #include graph depth-first, emitting each
#     header's body exactly once (topologically: dependencies before dependents).
#   * Strips each header's own include guard (#ifndef/#define ... trailing
#     #endif) so the amalgamation is guarded once, at the top level.
#   * Rewrites internal quoted includes: the first time a header is reached its
#     body is inlined in place; subsequent references are dropped (de-duped).
#   * Collects every external system include (<...>) and emits the de-duped,
#     sorted set once at the very top — so ordering/repetition of standard
#     headers across files never matters.
#   * Leaves each file's non-guard content otherwise byte-for-byte intact.
#
# Stdlib-only (argparse, pathlib, re). Python 3.6+.
#
# Usage:
#   python3 scripts/amalgamate.py
#       -> writes single_include/paramreg/paramreg.hpp
#   python3 scripts/amalgamate.py --root include/paramreg/paramreg.hpp \
#       --include-dir include --output single_include/paramreg/paramreg.hpp
#   python3 scripts/amalgamate.py --check   # regenerate to a temp + diff
# =============================================================================

import argparse
import re
import sys
from pathlib import Path

# Matches an internal include:  #include "foo/bar.hpp"
_QUOTED_INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"\s*$')
# Matches an external include:  #include <foo>
_ANGLED_INCLUDE = re.compile(r'^\s*#\s*include\s*<([^>]+)>\s*$')
# Matches an include-guard opener: #ifndef PARAMREG_..._HPP
_GUARD_IFNDEF = re.compile(r'^\s*#\s*ifndef\s+([A-Za-z_][A-Za-z0-9_]*)\s*$')
_GUARD_DEFINE = re.compile(r'^\s*#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)\s*$')


def strip_include_guard(lines, path):
    """Remove a header's own #ifndef/#define ... #endif include guard.

    Recognizes the conventional pattern where the first two non-blank,
    non-comment lines are `#ifndef GUARD` / `#define GUARD` and the last
    non-blank line is the matching `#endif`. Returns the body lines with the
    guard removed. If no guard is found the lines are returned unchanged.
    """
    n = len(lines)

    # Find the opening #ifndef, skipping leading blanks and // comments.
    i = 0
    while i < n:
        s = lines[i].strip()
        if s == "" or s.startswith("//"):
            i += 1
            continue
        break
    m = _GUARD_IFNDEF.match(lines[i]) if i < n else None
    if not m:
        return lines  # no guard we recognize; leave intact
    guard = m.group(1)
    # The very next non-blank line must be `#define GUARD`.
    j = i + 1
    while j < n and lines[j].strip() == "":
        j += 1
    if j >= n or not (_GUARD_DEFINE.match(lines[j]) and
                      _GUARD_DEFINE.match(lines[j]).group(1) == guard):
        return lines  # #ifndef not followed by matching #define: not a guard

    # Find the trailing #endif (last non-blank line).
    k = n - 1
    while k > j and lines[k].strip() == "":
        k -= 1
    if k <= j or not lines[k].strip().startswith("#endif") \
            and not lines[k].strip().startswith("# endif"):
        # Be lenient: accept any "#endif" spelling.
        if k <= j or "#endif" not in lines[k].replace(" ", ""):
            raise SystemExit(
                f"amalgamate: {path}: found guard opener '{guard}' but no "
                f"matching trailing #endif")

    # Body is everything strictly between the #define (j) and the #endif (k).
    return lines[j + 1:k]


class Amalgamator:
    def __init__(self, include_dir):
        self.include_dir = Path(include_dir).resolve()
        self.emitted = set()       # resolved paths already inlined
        self.system_includes = set()
        self.body_chunks = []      # list of (header_label, [lines])

    def _resolve(self, quoted, current_file):
        """Resolve a quoted include relative to the including file, then to the
        include dir. Returns a resolved Path or None if it is not an in-tree
        header (e.g. it lives outside include_dir)."""
        cand = (current_file.parent / quoted).resolve()
        if cand.exists():
            return cand
        cand = (self.include_dir / quoted).resolve()
        if cand.exists():
            return cand
        return None

    def process(self, path):
        path = path.resolve()
        if path in self.emitted:
            return
        self.emitted.add(path)

        raw = path.read_text(encoding="utf-8").splitlines()
        body = strip_include_guard(raw, path)

        out = []
        for line in body:
            qm = _QUOTED_INCLUDE.match(line)
            if qm:
                target = self._resolve(qm.group(1), path)
                if target is not None:
                    # Inline the dependency first (depth-first), THEN continue.
                    self.process(target)
                    # Drop the include line itself (its content is inlined).
                    continue
                # A quoted include we cannot resolve in-tree: keep verbatim.
                out.append(line)
                continue

            am = _ANGLED_INCLUDE.match(line)
            if am:
                self.system_includes.add(am.group(1))
                continue  # emitted once, collected at top

            out.append(line)

        # Trim leading/trailing blank lines from the chunk for tidy output.
        while out and out[0].strip() == "":
            out.pop(0)
        while out and out[-1].strip() == "":
            out.pop()

        label = str(path.relative_to(self.include_dir)) \
            if str(path).startswith(str(self.include_dir)) else path.name
        self.body_chunks.append((label, out))

    def render(self, root_rel, guard):
        lines = []
        lines.append("// =============================================================================")
        lines.append("// paramreg — single-header amalgamation. GENERATED FILE — DO NOT EDIT.")
        lines.append("//")
        lines.append(f"// This file is the entire include/paramreg/ tree inlined into one header by")
        lines.append("// scripts/amalgamate.py. Edit the sources under include/paramreg/ and")
        lines.append("// regenerate; do not edit this file by hand.")
        lines.append("//")
        lines.append(f"//   Regenerate:  python3 scripts/amalgamate.py")
        lines.append(f"//   Root header: {root_rel}")
        lines.append("//")
        lines.append("// Header-only. Link a threads implementation (-pthread / Threads::Threads).")
        lines.append("// Requires C++17 (builds under C++17 and C++20).")
        lines.append("// =============================================================================")
        lines.append(f"#ifndef {guard}")
        lines.append(f"#define {guard}")
        lines.append("")
        lines.append("// ---- Standard library includes (de-duplicated) ----")
        for inc in sorted(self.system_includes):
            lines.append(f"#include <{inc}>")
        lines.append("")
        for label, chunk in self.body_chunks:
            lines.append("// =============================================================================")
            lines.append(f"// >>> {label}")
            lines.append("// =============================================================================")
            lines.extend(chunk)
            lines.append("")
        lines.append(f"#endif // {guard}")
        lines.append("")
        return "\n".join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Amalgamate paramreg into a single header.")
    ap.add_argument("--root", default="include/paramreg/paramreg.hpp",
                    help="Root umbrella header to inline (default: %(default)s).")
    ap.add_argument("--include-dir", default="include",
                    help="Include root the quoted includes resolve against (default: %(default)s).")
    ap.add_argument("--output", default="single_include/paramreg/paramreg.hpp",
                    help="Output path for the amalgamated header (default: %(default)s).")
    ap.add_argument("--guard", default="PARAMREG_SINGLE_INCLUDE_PARAMREG_HPP",
                    help="Top-level include guard macro (default: %(default)s).")
    ap.add_argument("--check", action="store_true",
                    help="Regenerate in memory and fail if it differs from --output (no write).")
    args = ap.parse_args(argv)

    # Resolve paths relative to the repo root (the script's grandparent dir),
    # so it works from any working directory.
    repo_root = Path(__file__).resolve().parent.parent
    root = (repo_root / args.root) if not Path(args.root).is_absolute() else Path(args.root)
    include_dir = (repo_root / args.include_dir) if not Path(args.include_dir).is_absolute() else Path(args.include_dir)
    output = (repo_root / args.output) if not Path(args.output).is_absolute() else Path(args.output)

    if not root.exists():
        ap.error(f"root header not found: {root}")
    if not include_dir.is_dir():
        ap.error(f"include dir not found: {include_dir}")

    amal = Amalgamator(include_dir)
    amal.process(root)
    try:
        root_rel = str(root.resolve().relative_to(include_dir.resolve()))
    except ValueError:
        root_rel = root.name
    text = amal.render(root_rel, args.guard)

    if args.check:
        if not output.exists():
            print(f"amalgamate --check: {output} does not exist", file=sys.stderr)
            return 1
        current = output.read_text(encoding="utf-8")
        if current != text:
            print(f"amalgamate --check: {output} is stale; rerun scripts/amalgamate.py",
                  file=sys.stderr)
            return 1
        print(f"amalgamate --check: {output} is up to date.")
        return 0

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(text, encoding="utf-8")
    n_headers = len(amal.body_chunks)
    n_sys = len(amal.system_includes)
    print(f"amalgamate: wrote {output} "
          f"({n_headers} headers inlined, {n_sys} system includes, "
          f"{text.count(chr(10)) + 1} lines).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
