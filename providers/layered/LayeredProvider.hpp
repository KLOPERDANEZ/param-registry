#ifndef PARAMREG_PROVIDERS_LAYERED_HPP
#define PARAMREG_PROVIDERS_LAYERED_HPP

// =====================================================================
// LayeredProvider — composes N child IProviders with precedence (later index
// overrides earlier) and presents ONE IProvider. It materializes each layer's
// last-known state and, on any child update, rebuilds a deterministic merged
// view (low->high precedence) that it pushes as a FULL snapshot to the sink.
//
// Why full snapshots: emitting a full merged snapshot leverages the registry's
// existing full-vs-partial semantics for correct key removal, and using an
// ordered std::map makes the output deterministic regardless of which layer
// fired or how updates interleave.
//
// Lifetime invariant for the per-layer sink lambdas capturing `this`+index:
//   (a) all child providers are stopped/joined in stop() (called by the dtor)
//       BEFORE LayeredProvider's members are destroyed, and
//   (b) on_layer_update() no-ops once started_ == false.
// Together these guarantee no callback ever touches a destroyed LayeredProvider.
//
// Concurrency: on_layer_update() folds an update into per-layer state and
// rebuilds the merged snapshot under a single mutex, so concurrent updates from
// different layers serialize and each snapshot is self-consistent. As always,
// the sink is invoked OUTSIDE the mutex (Registry::applyRaw runs subscriber
// callbacks), and children are started/stopped OUTSIDE the mutex because a
// child (Env/FileProvider) may push synchronously inside start()/stop(), which
// re-enters on_layer_update() and reacquires the lock.
// =====================================================================

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <paramreg/provider.hpp>
#include <paramreg/update.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace paramreg {

class LayeredProvider final : public IProvider {
public:
    // Layers in precedence order: layers[0] = lowest priority,
    // layers[back] = highest (overrides).
    explicit LayeredProvider(std::vector<std::shared_ptr<IProvider>> layers)
        : layers_(std::move(layers)) {}

    // Cold path, before start(). Throws if already started.
    void add_layer(std::shared_ptr<IProvider> layer) {
        std::lock_guard<std::mutex> g(mtx_);
        if (started_) {
            throw std::logic_error("LayeredProvider::add_layer after start()");
        }
        layers_.push_back(std::move(layer));
    }

    // Fan out start() to children with per-layer sinks, then push one merged
    // full snapshot. No-op if already started or the sink is null.
    void start(UpdateSink sink) override {
        std::vector<std::shared_ptr<IProvider>> layers_copy;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (started_ || !sink) return;
            sink_ = std::move(sink);
            started_ = true;
            layer_state_.assign(layers_.size(), {});
            layers_copy = layers_;
        }

        // Start children OUTSIDE mtx_ — a child may push synchronously inside
        // its start(), which re-enters on_layer_update() and relocks. The sinks
        // are wired here so those synchronous pushes are captured.
        for (std::size_t i = 0; i < layers_copy.size(); ++i) {
            auto& child = layers_copy[i];
            if (!child) continue;
            child->start([this, i](const RawUpdate& u) { this->on_layer_update(i, u); });
        }

        // Push one merged full snapshot covering layers whose start() did not
        // push (e.g. an empty FileProvider), giving a deterministic baseline.
        RawUpdate merged;
        UpdateSink local_sink;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!started_) return;
            merged = build_merged_locked();
            local_sink = sink_;
        }
        if (local_sink) local_sink(merged);
    }

    // Fan out stop() to children (reverse order) and clear. Idempotent.
    void stop() noexcept override {
        std::vector<std::shared_ptr<IProvider>> layers_copy;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!started_) {
                // Still allow a second stop() to be a clean no-op.
                sink_ = nullptr;
                return;
            }
            started_ = false;
            sink_ = nullptr;
            layers_copy = layers_;
        }
        // Stop children OUTSIDE mtx_: a child's stop() may join a thread that
        // calls on_layer_update() -> relocks -> deadlock. started_==false makes
        // any in-flight on_layer_update() a no-op.
        for (std::size_t i = layers_copy.size(); i-- > 0;) {
            if (layers_copy[i]) layers_copy[i]->stop();
        }
    }

    ~LayeredProvider() override { stop(); }

private:
    // Apply an update into layer_state_[layer_index] then push a merged full
    // snapshot. No-op after stop(). The sink runs OUTSIDE the mutex.
    void on_layer_update(std::size_t layer_index, const RawUpdate& u) {
        RawUpdate merged;
        UpdateSink local_sink;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!started_) return;
            if (layer_index >= layer_state_.size()) return;
            auto& state = layer_state_[layer_index];
            if (u.full) {
                state.clear();
            }
            for (const auto& kv : u.values) {
                state[kv.first] = kv.second;
            }
            merged = build_merged_locked();
            local_sink = sink_;
        }
        if (local_sink) local_sink(merged);
    }

    // Deterministic low->high precedence merge. Higher index wins by later
    // assignment; std::map yields sorted, interleaving-independent output.
    RawUpdate build_merged_locked() const {
        std::map<std::string, std::string> result;
        for (const auto& state : layer_state_) {
            for (const auto& kv : state) {
                result[kv.first] = kv.second;
            }
        }
        RawUpdate u;
        u.full = true;
        u.values.reserve(result.size());
        for (const auto& kv : result) {
            u.values.emplace_back(kv.first, kv.second);
        }
        return u;
    }

    std::vector<std::shared_ptr<IProvider>> layers_;
    // Per-layer materialized key/value state (ordered for determinism).
    std::vector<std::map<std::string, std::string>> layer_state_;
    std::mutex mtx_; // guards layers_, layer_state_, sink_, started_
    UpdateSink sink_;
    bool started_ = false;
};

} // namespace paramreg

#endif // PARAMREG_PROVIDERS_LAYERED_HPP
