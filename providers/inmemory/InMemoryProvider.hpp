#ifndef PARAMREG_PROVIDERS_INMEMORY_HPP
#define PARAMREG_PROVIDERS_INMEMORY_HPP

#include <map>
#include <mutex>
#include <paramreg/provider.hpp>
#include <paramreg/update.hpp>
#include <string>
#include <utility>
#include <vector>

namespace paramreg {

// A simple thread-safe, in-memory provider for tests and examples.
//
// Maintains a key->value store. set()/erase() mutate the store; on each
// mutation (and on publishSnapshot()) it pushes a RawUpdate to the sink:
//   - set()/erase()  -> a partial update (full=false) containing the change.
//   - publishSnapshot() -> a full update (full=true) of the entire store, so
//     the registry resets any parameter not present to its declared default.
class InMemoryProvider : public IProvider {
public:
    void start(UpdateSink sink) override {
        std::lock_guard<std::mutex> g(mtx_);
        sink_ = std::move(sink);
        started_ = true;
    }

    void stop() noexcept override {
        std::lock_guard<std::mutex> g(mtx_);
        started_ = false;
        sink_ = nullptr;
    }

    // If started, pushes a partial update for this single key.
    void set(const std::string& key, const std::string& value) {
        UpdateSink sink;
        {
            std::lock_guard<std::mutex> g(mtx_);
            store_[key] = value;
            if (!started_) return;
            sink = sink_;
        }
        if (sink) {
            RawUpdate u;
            u.full = false;
            u.values.emplace_back(key, value);
            sink(u);
        }
    }

    // If started, pushes a full snapshot so the removed key's parameter
    // reverts to its declared default.
    void erase(const std::string& key) {
        UpdateSink sink;
        RawUpdate u;
        {
            std::lock_guard<std::mutex> g(mtx_);
            store_.erase(key);
            if (!started_) return;
            sink = sink_;
            u = build_snapshot_locked();
        }
        if (sink) sink(u);
    }

    // Push the entire current store as a full snapshot.
    void publishSnapshot() {
        UpdateSink sink;
        RawUpdate u;
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!started_) return;
            sink = sink_;
            u = build_snapshot_locked();
        }
        if (sink) sink(u);
    }

private:
    RawUpdate build_snapshot_locked() const {
        RawUpdate u;
        u.full = true;
        u.values.reserve(store_.size());
        for (const auto& kv : store_) {
            u.values.emplace_back(kv.first, kv.second);
        }
        return u;
    }

    mutable std::mutex mtx_;
    std::map<std::string, std::string> store_;
    UpdateSink sink_;
    bool started_ = false;
};

} // namespace paramreg

#endif // PARAMREG_PROVIDERS_INMEMORY_HPP
