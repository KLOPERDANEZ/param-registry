#ifndef PARAMREG_SUBSCRIPTION_HPP
#define PARAMREG_SUBSCRIPTION_HPP

#include <cstddef>
#include <functional>
#include <utility>

namespace paramreg {

// Move-only RAII token representing an active subscription. Destroying (or
// reset()/unsubscribe()) removes the callback. Default-constructed = empty.
//
// After unsubscribe() returns, the callback will not start again and any
// in-flight invocation has completed. Destroying a Subscription from inside its
// own callback is safe and does not deadlock (the list detects same-thread
// reentrancy).
class Subscription {
public:
    Subscription() = default;

    // The unsubscribe action is captured as a closure so this token does not
    // depend on Registry's full definition.
    explicit Subscription(std::function<void()> unsub) : unsub_(std::move(unsub)) {}

    Subscription(Subscription&& other) noexcept : unsub_(std::move(other.unsub_)) {
        other.unsub_ = nullptr;
    }

    Subscription& operator=(Subscription&& other) noexcept {
        if (this != &other) {
            reset();
            unsub_ = std::move(other.unsub_);
            other.unsub_ = nullptr;
        }
        return *this;
    }

    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;

    ~Subscription() { reset(); }

    // True if this token still owns an active subscription.
    bool active() const noexcept { return static_cast<bool>(unsub_); }

    // Explicitly unsubscribe now. Idempotent.
    void unsubscribe() { reset(); }

    void reset() {
        if (unsub_) {
            auto fn = std::move(unsub_);
            unsub_ = nullptr;
            fn();
        }
    }

private:
    std::function<void()> unsub_;
};

} // namespace paramreg

#endif // PARAMREG_SUBSCRIPTION_HPP
