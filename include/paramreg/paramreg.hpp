#ifndef PARAMREG_PARAMREG_HPP
#define PARAMREG_PARAMREG_HPP

// paramreg — declarative, typed, runtime-updatable service parameters.
//
// Header-only. Include this single umbrella header to get the full public API:
//   paramreg::Registry, Group, Parameter<T>, Subscription,
//   IProvider, RawUpdate, ApplyPolicy, Converter<T>, ConversionError, ...
//
// See DESIGN.md for the architecture, hot-path invariant, and extension points.

#include "error.hpp"
#include "group.hpp"
#include "parameter.hpp"
#include "provider.hpp"
#include "registry.hpp"
#include "subscription.hpp"
#include "traits/converter.hpp"
#include "update.hpp"

#endif // PARAMREG_PARAMREG_HPP
