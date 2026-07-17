---
name: Feature request
about: Suggest a new capability or improvement
title: "[feature] "
labels: enhancement
assignees: ''
---

## Problem / motivation

<!-- What are you trying to do that paramreg does not (cleanly) let you do?
     Describe the use case, not just the proposed solution. -->

## Proposed solution

<!-- How you imagine it working, ideally with a snippet of the API you'd like. -->

```cpp
// sketch of the desired usage
```

## Where it belongs

<!-- paramreg keeps the core pure: new formats go in adapters/, new data sources
     in providers/, and new types via Converter<T> specialization. Which layer
     does this touch? -->
- [ ] Core
- [ ] Provider
- [ ] Adapter
- [ ] Extension pack / new `Converter<T>`
- [ ] Tooling / packaging / docs

## Constraints to keep in mind

<!-- Confirm the request stays compatible with the project's invariants. -->
- [ ] Keeps the library header-only with no new runtime dependencies
- [ ] Builds under both C++17 and C++20
- [ ] Does not require editing the format-agnostic core (or explains why it must)

## Alternatives considered

<!-- Other approaches you thought about and why you rejected them. -->

## Additional context

<!-- Links, prior art, related issues. -->
