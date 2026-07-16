#ifndef PARAMREG_DETAIL_SNAPSHOT_HPP
#define PARAMREG_DETAIL_SNAPSHOT_HPP

#include <cstddef>
#include <memory>
#include <vector>

namespace paramreg {
namespace detail {

// An immutable snapshot of every declared parameter's current value.
//
// slots_[i] points to an immutable, heap-allocated T value for the parameter
// whose index is i (assigned at declare() time, never reused). The pointee is
// type-erased to `const void`; Parameter<T>::get() casts it back to const T*.
//
// A Snapshot is never mutated after construction. On apply, the registry builds
// a NEW Snapshot (copying the shared_ptrs of unchanged slots, minting fresh
// ones only for changed slots) and atomically publishes it. This gives readers
// all-or-nothing visibility and lets an old Snapshot outlive the swap for as
// long as any reader (or reader cache) still references it.
class Snapshot {
public:
    Snapshot() = default;

    explicit Snapshot(std::vector<std::shared_ptr<const void>> slots) : slots_(std::move(slots)) {}

    const void* slot(std::size_t i) const noexcept { return slots_[i].get(); }

    const std::shared_ptr<const void>& slot_ptr(std::size_t i) const noexcept { return slots_[i]; }

    std::size_t size() const noexcept { return slots_.size(); }

    // Produce a mutable copy of the slot vector for building the next snapshot.
    std::vector<std::shared_ptr<const void>> copy_slots() const { return slots_; }

private:
    std::vector<std::shared_ptr<const void>> slots_;
};

} // namespace detail
} // namespace paramreg

#endif // PARAMREG_DETAIL_SNAPSHOT_HPP
