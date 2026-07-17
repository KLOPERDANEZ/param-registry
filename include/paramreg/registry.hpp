#ifndef PARAMREG_REGISTRY_HPP
#define PARAMREG_REGISTRY_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "detail/reader_cache.hpp"
#include "detail/snapshot.hpp"
#include "detail/subscription_list.hpp"
#include "group.hpp"
#include "parameter.hpp"
#include "provider.hpp"
#include "subscription.hpp"
#include "traits/converter.hpp"
#include "update.hpp"

namespace paramreg {

// Registry: owns all declared parameters and the single immutable current
// Snapshot. Provides a lock-free hot read path and a mutex-serialized rare
// write path (applyRaw). Readers are never blocked by writers.
class Registry {
public:
    Registry()
        : id_(next_registry_id().fetch_add(1, std::memory_order_relaxed)),
          current_(std::make_shared<const detail::Snapshot>()) {}

    ~Registry() {
        // Detach all providers so no sink fires into a destroyed registry.
        std::vector<std::shared_ptr<IProvider>> providers;
        {
            std::lock_guard<std::mutex> g(write_mtx_);
            providers.swap(providers_);
        }
        for (auto& p : providers) {
            if (p) p->stop();
        }
    }

    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    Registry(Registry&&) = delete;
    Registry& operator=(Registry&&) = delete;

    // ------------------- declaration -------------------
    template <class T>
    Parameter<T> declare(std::string name, T default_value, Validator<T> validator = {});

    // Declare with optional metadata (description/unit/validator/bounds).
    template <class T>
    Parameter<T> declare(std::string name, T default_value, ParamOptions<T> opts);

    Group group(std::string prefix) { return Group(this, std::move(prefix)); }

    // ------------------- introspection -------------------
    // A read-only view of one declared parameter and its CURRENT value, as
    // rendered by Converter<T>::to_string. Plain strings only (no template
    // leakage into the introspection API).
    struct ParamView {
        std::string name;
        std::string value; // Converter::to_string of CURRENT value
        std::string description;
        std::string unit;
    };
    std::vector<ParamView> list() const;
    std::unordered_map<std::string, std::string> snapshotValues() const;
    bool contains(const std::string& name) const;
    std::optional<std::string> valueOf(const std::string& name) const;

    // ------------------- callback error policy -------------------
    // Install a handler invoked (with the changed key and the exception) when a
    // subscriber callback throws during applyRaw dispatch. Default: empty =>
    // exceptions are swallowed. The handler runs with no node lock held.
    void setCallbackErrorHandler(detail::CallbackErrorHandler handler) {
        std::lock_guard<std::mutex> g(write_mtx_);
        cb_error_handler_ = std::move(handler);
    }

    // ------------------- hot read path -------------------
    // Returns the current snapshot for THIS thread with a lock-free fast path.
    // See DESIGN.md for the memory-ordering and lifetime rationale.
    const detail::Snapshot& current_snapshot() const {
        const std::uint64_t gv = version_.load(std::memory_order_acquire);
        auto& caches = detail::reader_caches();
        if (id_ >= caches.size()) {
            caches.resize(id_ + 1); // rare: first touch of this registry on this thread
        }
        detail::ReaderCache& c = caches[id_];
        if (c.version != gv) {
            // RARE path: version advanced (or first read). Refresh from the
            // atomic shared_ptr. This is the only place we touch the striped
            // internal lock / refcount.
            c.keep = load_current();
            c.snap = c.keep.get();
            c.version = gv;
        }
        return *c.snap;
    }

    // ------------------- rare write path -------------------
    ApplyResult applyRaw(const RawUpdate& update, ApplyPolicy policy = ApplyPolicy::BestEffort);

    // ------------------- providers -------------------
    void attach(std::shared_ptr<IProvider> provider) {
        if (!provider) return;
        {
            std::lock_guard<std::mutex> g(write_mtx_);
            providers_.push_back(provider);
        }
        // Wire the provider's sink to applyRaw. A full snapshot from a provider
        // is applied with `full` semantics; policy is BestEffort by default.
        provider->start([this](const RawUpdate& u) { this->applyRaw(u); });
    }

    // ------------------- subscriptions -------------------
    Subscription subscribeGroup(std::string prefix, GroupCallback cb);

    std::size_t size() const {
        std::lock_guard<std::mutex> g(write_mtx_);
        return params_.size();
    }

private:
    template <class T>
    friend class Parameter;
    friend class Group;

    // Static, monotonically-increasing registry id source (never reused).
    static std::atomic<std::uint64_t>& next_registry_id() {
        static std::atomic<std::uint64_t> counter{0};
        return counter;
    }

    // Type-erased per-parameter metadata needed by the write path.
    struct ParamMeta {
        std::string name;
        std::size_t index = 0;
        // Convert raw string -> heap value; throws ConversionError on failure.
        std::function<std::shared_ptr<const void>(const std::string&)> from_string;
        // Equality between two type-erased slot values.
        std::function<bool(const void*, const void*)> equals;
        // User validator applied to the type-erased value; true if valid.
        std::function<bool(const void*)> validate;
        // Type-erased Converter<T>::to_string of a slot value (for introspection).
        std::function<std::string(const void*)> to_string;
        // Static metadata captured at declare time.
        std::string description; // "" if none
        std::string unit;        // "" if none
        bool has_min = false;
        bool has_max = false;
        std::string min_str; // Converter<T>::to_string(lo) when has_min
        std::string max_str; // Converter<T>::to_string(hi) when has_max
        // The declared default value, as a ready-made heap slot.
        std::shared_ptr<const void> default_value;
        std::shared_ptr<detail::SubscriptionList> subs;
    };

    // True if `key` equals `prefix` or lives under `prefix` (prefix + ".").
    static bool key_under_prefix(const std::string& key, const std::string& prefix) {
        if (prefix.empty()) return true;
        if (key == prefix) return true;
        return key.size() > prefix.size() && key.compare(0, prefix.size(), prefix) == 0 &&
               key[prefix.size()] == '.';
    }

    // Load the current snapshot from the atomic shared_ptr (rare path).
    std::shared_ptr<const detail::Snapshot> load_current() const {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        return current_.load(std::memory_order_acquire);
#else
        std::lock_guard<std::mutex> g(current_mtx_);
        return current_;
#endif
    }

    void store_current(std::shared_ptr<const detail::Snapshot> s) {
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
        current_.store(std::move(s), std::memory_order_release);
#else
        std::lock_guard<std::mutex> g(current_mtx_);
        current_ = std::move(s);
#endif
    }

    template <class T>
    Subscription subscribe_param(std::size_t index, std::function<void(const T&)> cb);

    // Shared implementation for both declare() overloads.
    template <class T>
    Parameter<T> declare_impl(std::string name, T default_value, Validator<T> validator,
                              const std::string& description, const std::string& unit, bool has_min,
                              const std::string& min_str, bool has_max, const std::string& max_str);

    // Registry id, index into the per-thread reader cache vector.
    std::uint64_t id_;

    // ---- hot-read publication ----
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
    std::atomic<std::shared_ptr<const detail::Snapshot>> current_;
#else
    mutable std::mutex current_mtx_;
    std::shared_ptr<const detail::Snapshot> current_;
#endif
    std::atomic<std::uint64_t> version_{0};

    // ---- write path state (guarded by write_mtx_) ----
    mutable std::mutex write_mtx_;
    std::vector<ParamMeta> params_; // by index
    std::unordered_map<std::string, std::size_t> by_name_;
    std::vector<std::shared_ptr<IProvider>> providers_;
    detail::CallbackErrorHandler cb_error_handler_; // default: empty (swallow)

    // ---- group subscriptions (own mutex) ----
    std::shared_ptr<detail::SubscriptionList> group_subs_ =
        std::make_shared<detail::SubscriptionList>();
    // Prefix per group node, needed to filter by changed keys at dispatch time.
    std::mutex group_meta_mtx_;
    std::unordered_map<detail::SubNode*, std::string> group_prefix_;
};

template <class T>
Parameter<T> Registry::declare(std::string name, T default_value, Validator<T> validator) {
    return declare_impl<T>(std::move(name), std::move(default_value), std::move(validator), "", "",
                           false, "", false, "");
}

template <class T>
Parameter<T> Registry::declare(std::string name, T default_value, ParamOptions<T> opts) {
    return declare_impl<T>(std::move(name), std::move(default_value), std::move(opts.validator),
                           opts.description, opts.unit, opts.has_min, opts.min_str, opts.has_max,
                           opts.max_str);
}

template <class T>
Parameter<T> Registry::declare_impl(std::string name, T default_value, Validator<T> validator,
                                    const std::string& description, const std::string& unit,
                                    bool has_min, const std::string& min_str, bool has_max,
                                    const std::string& max_str) {
    std::lock_guard<std::mutex> g(write_mtx_);

    if (by_name_.count(name)) {
        throw std::runtime_error("paramreg: duplicate parameter name: " + name);
    }

    const std::size_t index = params_.size();

    ParamMeta meta;
    meta.name = name;
    meta.index = index;
    meta.default_value = std::make_shared<const T>(default_value);

    meta.from_string = [](const std::string& raw) -> std::shared_ptr<const void> {
        // May throw ConversionError; propagated to applyRaw.
        return std::make_shared<const T>(Converter<T>::from_string(raw));
    };
    meta.equals = [](const void* a, const void* b) -> bool {
        return Converter<T>::equals(*static_cast<const T*>(a), *static_cast<const T*>(b));
    };
    if (validator) {
        meta.validate = [validator](const void* v) -> bool {
            return validator(*static_cast<const T*>(v));
        };
    }
    meta.to_string = [](const void* v) -> std::string {
        return Converter<T>::to_string(*static_cast<const T*>(v));
    };
    meta.description = description;
    meta.unit = unit;
    meta.has_min = has_min;
    meta.min_str = min_str;
    meta.has_max = has_max;
    meta.max_str = max_str;
    meta.subs = std::make_shared<detail::SubscriptionList>();

    // Grow the current snapshot by one slot (append default). This is a rare,
    // write-locked operation.
    {
        auto slots = load_current()->copy_slots();
        slots.push_back(meta.default_value);
        store_current(std::make_shared<const detail::Snapshot>(std::move(slots)));
        // No version bump needed for a brand-new slot: no existing reader holds
        // an index >= old size, and a fresh read will pick up the new snapshot.
        version_.fetch_add(1, std::memory_order_release);
    }

    params_.push_back(std::move(meta));
    by_name_.emplace(std::move(name), index);

    return Parameter<T>(this, index, params_[index].name);
}

template <class T>
Subscription Registry::subscribe_param(std::size_t index, std::function<void(const T&)> cb) {
    std::shared_ptr<detail::SubscriptionList> subs;
    {
        std::lock_guard<std::mutex> g(write_mtx_);
        subs = params_.at(index).subs;
    }

    auto node = std::make_shared<detail::SubNode>();
    node->invoke = [cb](const void* v) {
        if (v) cb(*static_cast<const T*>(v));
    };

    const std::size_t sid = subs->add(node);
    std::weak_ptr<detail::SubscriptionList> subs_weak = subs;

    return Subscription([subs_weak, sid]() {
        if (auto s = subs_weak.lock()) {
            s->remove(sid);
        }
    });
}

inline Subscription Registry::subscribeGroup(std::string prefix, GroupCallback cb) {
    auto node = std::make_shared<detail::SubNode>();
    node->invoke = [cb](const void* v) {
        if (v) cb(*static_cast<const ChangeSet*>(v));
    };
    {
        std::lock_guard<std::mutex> g(group_meta_mtx_);
        group_prefix_[node.get()] = prefix;
    }

    const std::size_t sid = group_subs_->add(node);
    std::weak_ptr<detail::SubscriptionList> subs_weak = group_subs_;
    detail::SubNode* node_raw = node.get();

    return Subscription([this, subs_weak, sid, node_raw]() {
        if (auto s = subs_weak.lock()) {
            s->remove(sid);
        }
        std::lock_guard<std::mutex> g(group_meta_mtx_);
        group_prefix_.erase(node_raw);
    });
}

// applyRaw — the rare, mutex-serialized write path.
inline ApplyResult Registry::applyRaw(const RawUpdate& update, ApplyPolicy policy) {
    ApplyResult result;

    // Data captured under the write lock; callbacks dispatched AFTER release.
    struct ChangedParam {
        std::size_t index;
        std::shared_ptr<const void> new_value; // keep alive for callback
        std::string name;                      // captured under write_mtx_ for dispatch
    };
    std::vector<ChangedParam> changed;
    std::vector<std::string> changed_keys;

    {
        std::lock_guard<std::mutex> g(write_mtx_);

        auto base = load_current();
        auto slots = base->copy_slots();

        // Track which indices this update touches (for full=true reset logic).
        std::vector<char> touched(params_.size(), 0);

        // Pre-resolve and stage new values. In AllOrNothing we must validate the
        // whole batch before mutating anything observable.
        struct Staged {
            std::size_t index;
            std::shared_ptr<const void> value;
        };
        std::vector<Staged> staged;
        bool batch_failed = false;

        for (const auto& kv : update.values) {
            const auto it = by_name_.find(kv.first);
            if (it == by_name_.end()) {
                // Unknown key: record as error, ignore for value purposes.
                result.errors.emplace_back(kv.first, "unknown parameter");
                if (policy == ApplyPolicy::AllOrNothing) {
                    // Unknown keys do not abort the batch (they are not our
                    // params). Continue best-effort for known keys.
                }
                continue;
            }
            const std::size_t idx = it->second;
            ParamMeta& meta = params_[idx];
            touched[idx] = 1;

            std::shared_ptr<const void> newv;
            try {
                newv = meta.from_string(kv.second);
            } catch (const std::exception& e) {
                result.errors.emplace_back(kv.first, std::string("conversion: ") + e.what());
                if (policy == ApplyPolicy::AllOrNothing) {
                    batch_failed = true;
                    break;
                }
                continue; // best-effort: keep previous value
            }

            if (meta.validate && !meta.validate(newv.get())) {
                result.errors.emplace_back(kv.first, "validation failed");
                if (policy == ApplyPolicy::AllOrNothing) {
                    batch_failed = true;
                    break;
                }
                continue; // best-effort: keep previous value
            }

            staged.push_back(Staged{idx, std::move(newv)});
        }

        // full=true: any declared parameter not present in this update resets to
        // its declared default.
        if (!batch_failed && update.full) {
            for (std::size_t i = 0; i < params_.size(); ++i) {
                if (!touched[i]) {
                    staged.push_back(Staged{i, params_[i].default_value});
                }
            }
        }

        if (batch_failed) {
            // AllOrNothing rollback: publish nothing.
            result.published = false;
            result.changed = 0;
            return result;
        }

        // Apply staged values, detecting actual changes only.
        for (const auto& s : staged) {
            ParamMeta& meta = params_[s.index];
            const void* oldv = slots[s.index].get();
            if (oldv && meta.equals(oldv, s.value.get())) {
                continue; // no actual change
            }
            slots[s.index] = s.value;
            changed.push_back(ChangedParam{s.index, s.value, meta.name});
            changed_keys.push_back(meta.name);
        }

        if (changed.empty()) {
            // Nothing changed: no version bump, no callbacks.
            result.published = false;
            result.changed = 0;
            return result;
        }

        // Publish the new immutable snapshot atomically, then bump version.
        store_current(std::make_shared<const detail::Snapshot>(std::move(slots)));
        version_.fetch_add(1, std::memory_order_release);

        result.published = true;
        result.changed = changed.size();
    } // write_mtx_ released here — callbacks run OUTSIDE the write lock.

    // Copy the callback error handler once (cold path) so its address stays
    // valid for the whole dispatch and no per-node lock is needed.
    detail::CallbackErrorHandler err_handler;
    {
        std::lock_guard<std::mutex> g(write_mtx_);
        err_handler = cb_error_handler_;
    }

    // ---- dispatch per-parameter change callbacks ----
    for (const auto& cp : changed) {
        std::shared_ptr<detail::SubscriptionList> subs;
        {
            std::lock_guard<std::mutex> g(write_mtx_);
            subs = params_[cp.index].subs;
        }
        auto nodes = subs->collect();
        for (auto& node : nodes) {
            detail::dispatch_node(node, cp.new_value.get(), cp.name, &err_handler);
        }
    }

    // ---- dispatch group callbacks (once per apply if any key under prefix) ----
    if (!changed_keys.empty()) {
        auto nodes = group_subs_->collect();
        for (auto& node : nodes) {
            std::string prefix;
            {
                std::lock_guard<std::mutex> g(group_meta_mtx_);
                const auto it = group_prefix_.find(node.get());
                if (it == group_prefix_.end()) continue;
                prefix = it->second;
            }
            // Filter changed keys under this prefix.
            std::vector<std::string> under;
            for (const auto& k : changed_keys) {
                if (key_under_prefix(k, prefix)) under.push_back(k);
            }
            if (under.empty()) continue;
            ChangeSet cs(std::move(under));
            detail::dispatch_node(node, static_cast<const void*>(&cs), prefix, &err_handler);
        }
    }

    return result;
}

// ------------------- introspection definitions -------------------
// Each takes write_mtx_ and does ONE snapshot read. load_current() under
// write_mtx_ is safe: write_mtx_ -> current_mtx_ is the same order used inside
// declare()/applyRaw(), so no new lock inversion is introduced.
inline std::vector<Registry::ParamView> Registry::list() const {
    std::vector<ParamView> out;
    std::lock_guard<std::mutex> g(write_mtx_);
    auto snap = load_current();
    out.reserve(params_.size());
    for (const auto& m : params_) {
        const void* v = snap->slot(m.index);
        out.push_back(ParamView{m.name, v ? m.to_string(v) : std::string(), m.description, m.unit});
    }
    return out;
}

inline std::unordered_map<std::string, std::string> Registry::snapshotValues() const {
    std::unordered_map<std::string, std::string> out;
    std::lock_guard<std::mutex> g(write_mtx_);
    auto snap = load_current();
    out.reserve(params_.size());
    for (const auto& m : params_) {
        const void* v = snap->slot(m.index);
        out.emplace(m.name, v ? m.to_string(v) : std::string());
    }
    return out;
}

inline bool Registry::contains(const std::string& name) const {
    std::lock_guard<std::mutex> g(write_mtx_);
    return by_name_.find(name) != by_name_.end();
}

inline std::optional<std::string> Registry::valueOf(const std::string& name) const {
    std::lock_guard<std::mutex> g(write_mtx_);
    const auto it = by_name_.find(name);
    if (it == by_name_.end()) return std::nullopt;
    auto snap = load_current();
    const void* v = snap->slot(it->second);
    return v ? std::optional<std::string>(params_[it->second].to_string(v))
             : std::optional<std::string>(std::string());
}

// Deferred Parameter<T> / Group members (need the full Registry definition).
template <class T>
const T& Parameter<T>::get() const {
    const detail::Snapshot& snap = registry_->current_snapshot();
    return *static_cast<const T*>(snap.slot(index_));
}

template <class T>
Subscription Parameter<T>::subscribe(std::function<void(const T& newValue)> cb) const {
    return registry_->template subscribe_param<T>(index_, std::move(cb));
}

template <class T>
Parameter<T> Group::declare(std::string name, T default_value, Validator<T> validator) {
    return registry_->declare<T>(qualify(name), std::move(default_value), std::move(validator));
}

template <class T>
Parameter<T> Group::declare(std::string name, T default_value, ParamOptions<T> opts) {
    return registry_->declare<T>(qualify(name), std::move(default_value), std::move(opts));
}

inline Group Group::group(std::string prefix) {
    return Group(registry_, qualify(prefix));
}

inline Subscription Group::subscribeGroup(std::string prefix, GroupCallback cb) {
    return registry_->subscribeGroup(qualify(prefix), std::move(cb));
}

} // namespace paramreg

#endif // PARAMREG_REGISTRY_HPP
