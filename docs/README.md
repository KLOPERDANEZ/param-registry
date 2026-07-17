# paramreg API documentation

The public API reference for **paramreg** is generated with
[Doxygen](https://www.doxygen.nl/) from the header-only sources under
`include/` (plus the bundled `providers/` and the optional format `adapters/`).

## Reading it online

The latest docs for `main` are published to GitHub Pages:

<https://kloperdanez.github.io/param-registry/>

They are rebuilt and redeployed automatically on every push to `main` by
[`.github/workflows/docs.yml`](../.github/workflows/docs.yml).

## Building it locally

From the repository root:

```sh
doxygen Doxyfile
```

This writes the HTML site to `build/doxygen/html/`; open
`build/doxygen/html/index.html` in a browser. The output directory is a build
artifact and is not tracked in git.

The configuration lives in the repo-root [`Doxyfile`](../Doxyfile). It documents
the public headers only — `tests/`, `examples/`, `benchmarks/`, `fuzz/`,
`packaging/` and the internal `detail/` implementation headers are excluded — and
uses `README.md` as the landing page.
