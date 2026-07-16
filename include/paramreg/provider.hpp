#ifndef PARAMREG_PROVIDER_HPP
#define PARAMREG_PROVIDER_HPP

#include "update.hpp"

namespace paramreg {

// A provider is a source of raw parameter updates. It speaks raw string
// key/value only; it knows nothing about types or formats.
//
// Lifecycle:
//   start(sink): begin producing updates, delivering each RawUpdate to `sink`.
//   stop():      stop producing; after stop() returns, no further calls to the
//                sink are made. Must be safe to call multiple times.
class IProvider {
public:
    virtual ~IProvider() = default;
    virtual void start(UpdateSink sink) = 0;
    virtual void stop() noexcept = 0;
};

} // namespace paramreg

#endif // PARAMREG_PROVIDER_HPP
