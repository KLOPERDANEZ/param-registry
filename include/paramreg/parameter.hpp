#ifndef PARAMREG_PARAMETER_HPP
#define PARAMREG_PARAMETER_HPP

#include <cstddef>
#include <functional>
#include <string>

#include "subscription.hpp"

namespace paramreg {

class Registry;

// A lightweight, copyable handle to a declared parameter.
//
// Holds only: the owning Registry*, the slot index, and a cached name. All
// value access goes through the registry's hot read path.
template <class T>
class Parameter {
public:
    Parameter() = default;

    // HOT PATH. Returns a reference into the calling thread's cached snapshot
    // slot. The reference remains valid until this thread NEXT observes a
    // version change (i.e., the next call to get()/value() on any parameter of
    // this registry that sees a newer version). This is the Folly-observer
    // contract: do not cache the reference across a potential update point.
    const T& get() const;

    // Convenience: returns the current value by copy. Safe to hold indefinitely.
    T value() const { return get(); }

    // Subscribe to value changes for this parameter. Fires only on actual
    // change, with the new value. RAII: destroy the returned Subscription to
    // stop receiving callbacks.
    Subscription subscribe(std::function<void(const T& newValue)> cb) const;

    const std::string& name() const noexcept { return name_; }
    std::size_t index() const noexcept { return index_; }
    bool valid() const noexcept { return registry_ != nullptr; }

private:
    friend class Registry;
    Parameter(Registry* reg, std::size_t index, std::string name)
        : registry_(reg), index_(index), name_(std::move(name)) {}

    Registry* registry_ = nullptr;
    std::size_t index_ = 0;
    std::string name_;
};

} // namespace paramreg

#endif // PARAMREG_PARAMETER_HPP
