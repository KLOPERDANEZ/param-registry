#ifndef PARAMREG_DETAIL_SUBSCRIPTION_LIST_HPP
#define PARAMREG_DETAIL_SUBSCRIPTION_LIST_HPP

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace paramreg {
namespace detail {

// One subscription node. Shared between the SubscriptionList and the RAII
// Subscription token.
//
// The user callback (invoke) is run WITHOUT any node lock held, so a callback
// may freely re-enter the registry (read, subscribe, apply) — including an apply
// that changes the very parameter it is subscribed to — without self-deadlock.
//
// Two guarantees are still upheld:
//   - after unsubscribe() returns, cb will not START again (enabled=false), and
//     any in-flight invocation on ANOTHER thread has completed (drained via the
//     in-flight counter);
//   - a callback may safely destroy its own Subscription without self-deadlock:
//     the reentrant unsubscribe on the dispatching thread does not wait for the
//     in-flight call it is itself running (same-thread detection).
struct SubNode {
    std::atomic<bool> enabled{true};

    // Barrier machinery for unsubscribe(). `active` counts in-flight invoke()
    // calls; `drain_mtx` + `drain_cv` let remove() wait until it reaches zero.
    std::mutex drain_mtx;
    std::condition_variable drain_cv;
    std::size_t active = 0; // guarded by drain_mtx

    // Thread currently executing this node's callback (only meaningful while
    // exactly one call is in flight, which is the reentrant-self-unsubscribe
    // case). Used to skip the drain wait when a callback destroys its own
    // Subscription, avoiding a self-wait deadlock.
    std::atomic<std::thread::id> dispatch_thread{std::thread::id{}};

    // Type-erased bound callback; receives the new value pointer directly (no
    // shared staging cell, so nothing needs a lock held across the call).
    std::function<void(const void*)> invoke;
};

// A generic, thread-safe list of subscription nodes with a stable id key so a
// node can be located and removed on unsubscribe. Guarded by its own mutex,
// independent of the registry read/write paths.
class SubscriptionList {
public:
    // Register a node, returning its id. The node's `invoke` should already be
    // set by the caller.
    std::size_t add(std::shared_ptr<SubNode> node) {
        std::lock_guard<std::mutex> g(mtx_);
        const std::size_t id = next_id_++;
        entries_.push_back(Entry{id, std::move(node)});
        return id;
    }

    // Remove and disable the node with the given id. After this returns, the
    // callback will not start again and any in-flight call on another thread has
    // finished. If the caller is the very thread running that callback (a
    // callback destroying its own Subscription), we skip the drain wait to avoid
    // waiting on ourselves — enabled=false already prevents any further start.
    void remove(std::size_t id) {
        std::shared_ptr<SubNode> node;
        {
            std::lock_guard<std::mutex> g(mtx_);
            for (auto it = entries_.begin(); it != entries_.end(); ++it) {
                if (it->id == id) {
                    node = it->node;
                    entries_.erase(it);
                    break;
                }
            }
        }
        if (!node) return;
        node->enabled.store(false, std::memory_order_release);
        // Reentrant self-unsubscribe: the dispatching thread is us. Do not wait
        // for the in-flight call we are ourselves running.
        if (node->dispatch_thread.load(std::memory_order_acquire) == std::this_thread::get_id()) {
            return;
        }
        // Barrier: wait until any in-flight invocation on another thread ends.
        std::unique_lock<std::mutex> g(node->drain_mtx);
        node->drain_cv.wait(g, [&] { return node->active == 0; });
    }

    // Snapshot the currently-enabled nodes for dispatch.
    std::vector<std::shared_ptr<SubNode>> collect() const {
        std::vector<std::shared_ptr<SubNode>> out;
        std::lock_guard<std::mutex> g(mtx_);
        out.reserve(entries_.size());
        for (const auto& e : entries_) {
            if (e.node->enabled.load(std::memory_order_acquire)) {
                out.push_back(e.node);
            }
        }
        return out;
    }

private:
    struct Entry {
        std::size_t id;
        std::shared_ptr<SubNode> node;
    };

    mutable std::mutex mtx_;
    std::vector<Entry> entries_;
    std::size_t next_id_ = 0;
};

// Handler receives the changed key (or group-prefix marker) and the
// exception. Passed by const-ptr so a null handler means "swallow".
using CallbackErrorHandler = std::function<void(const std::string& key, std::exception_ptr)>;

// Invoke one node's callback with the new value. The user callback runs with NO
// node lock held, so it may re-enter the registry (including an apply that
// re-dispatches this same node) without deadlock. An in-flight counter is
// maintained purely so unsubscribe() can drain in-flight calls from other
// threads; the dispatching thread is recorded so a reentrant self-unsubscribe
// can skip that drain.
//
// If the user callback throws, the exception is routed to `on_error` (if
// non-null and non-empty); otherwise it is swallowed. The try/catch wraps ONLY
// node->invoke, so the active-counter increment/decrement and dispatch_thread
// save/restore stay outside the try and always run — the drain barrier and
// reentrancy contract are preserved even when a callback throws.
inline void dispatch_node(const std::shared_ptr<SubNode>& node, const void* value,
                          const std::string& key, const CallbackErrorHandler* on_error) {
    if (!node->enabled.load(std::memory_order_acquire)) return;

    {
        std::lock_guard<std::mutex> g(node->drain_mtx);
        // Re-check under the lock: if unsubscribe already flipped enabled and is
        // (or is about to be) draining, do not start.
        if (!node->enabled.load(std::memory_order_acquire)) return;
        ++node->active;
    }

    // Record the running thread for reentrant-self-unsubscribe detection. Only
    // meaningful when a single call is in flight; concurrent dispatches on
    // multiple threads are still each safe because that scenario is not a
    // same-thread self-unsubscribe.
    const std::thread::id prev =
        node->dispatch_thread.exchange(std::this_thread::get_id(), std::memory_order_acq_rel);

    try {
        if (node->invoke) node->invoke(value);
    } catch (...) {
        if (on_error && *on_error) {
            // A throwing error handler must never escape dispatch: doing so would
            // break the drain barrier / active-counter epilogue below. The empty
            // catch is deliberate (last-ditch swallow of a misbehaving handler).
            try {
                (*on_error)(key, std::current_exception());
            } catch (...) { // NOLINT(bugprone-empty-catch)
            }
        }
        // else: swallow. Snapshot already committed by caller; not rolled back.
    }

    node->dispatch_thread.store(prev, std::memory_order_release);

    {
        std::lock_guard<std::mutex> g(node->drain_mtx);
        --node->active;
        if (node->active == 0) node->drain_cv.notify_all();
    }
}

// Back-compat overload (no error routing): swallows exceptions.
inline void dispatch_node(const std::shared_ptr<SubNode>& node, const void* value) {
    dispatch_node(node, value, std::string(), nullptr);
}

} // namespace detail
} // namespace paramreg

#endif // PARAMREG_DETAIL_SUBSCRIPTION_LIST_HPP
