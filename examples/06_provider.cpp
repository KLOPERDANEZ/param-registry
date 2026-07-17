// 06_provider.cpp
//
// Implement a tiny custom IProvider and attach it. This "PollingProvider" runs
// a background thread that, a few times, pushes a partial RawUpdate into the
// registry sink -- simulating a config source that polls an external system.
//
// Shows: implementing start()/stop(), pushing RawUpdates from another thread,
// and the registry destructor stopping the provider cleanly.
//
// Build (CMake target: example_06_provider), or standalone:
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude examples/06_provider.cpp -o ex06
//   ./ex06

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <memory>
#include <mutex>
#include <paramreg/paramreg.hpp>
#include <string>
#include <thread>
#include <vector>

// A minimal provider that emits a scripted sequence of updates from a
// background thread, one every few milliseconds, then goes idle. Real providers
// would poll a file, an HTTP endpoint, etcd, etc., and translate the result
// into raw string key/value pairs.
class PollingProvider : public paramreg::IProvider {
public:
    explicit PollingProvider(std::vector<std::pair<std::string, std::string>> script)
        : script_(std::move(script)) {}

    ~PollingProvider() override { stop(); }

    void start(paramreg::UpdateSink sink) override {
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (running_) return;
            sink_ = std::move(sink);
            running_ = true;
        }
        worker_ = std::thread([this] { run(); });
    }

    void stop() noexcept override {
        {
            std::lock_guard<std::mutex> g(mtx_);
            if (!running_) {
                // Even if never started, make sure any joinable thread is joined.
            }
            running_ = false;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        std::lock_guard<std::mutex> g(mtx_);
        sink_ = nullptr;
    }

    // Wait until the scripted sequence has been fully delivered (for the demo).
    void wait_done() {
        std::unique_lock<std::mutex> g(mtx_);
        cv_.wait(g, [this] { return done_ || !running_; });
    }

private:
    void run() {
        for (const auto& kv : script_) {
            paramreg::UpdateSink sink;
            {
                std::unique_lock<std::mutex> g(mtx_);
                cv_.wait_for(g, std::chrono::milliseconds(5), [this] { return !running_; });
                if (!running_) return;
                sink = sink_;
            }
            if (sink) {
                paramreg::RawUpdate u;
                u.full = false;
                u.values.emplace_back(kv.first, kv.second);
                sink(u); // push into Registry::applyRaw
            }
        }
        std::lock_guard<std::mutex> g(mtx_);
        done_ = true;
        cv_.notify_all();
    }

    std::vector<std::pair<std::string, std::string>> script_;
    std::mutex mtx_;
    std::condition_variable cv_;
    paramreg::UpdateSink sink_;
    std::thread worker_;
    bool running_ = false;
    bool done_ = false;
};

int main() {
    paramreg::Registry reg;

    auto rate = reg.declare<int>("feed.rate", 10);
    auto label = reg.declare<std::string>("feed.label", "idle");

    std::cout << "before: rate=" << rate.get() << " label=" << label.get() << "\n";

    // Attach a custom provider with a scripted sequence of updates. attach()
    // calls provider->start(sink), wiring the sink to Registry::applyRaw.
    auto provider =
        std::make_shared<PollingProvider>(std::vector<std::pair<std::string, std::string>>{
            {"feed.rate", "50"},
            {"feed.label", "warming"},
            {"feed.rate", "200"},
            {"feed.label", "streaming"},
        });
    reg.attach(provider);

    // Let the scripted updates land.
    provider->wait_done();

    std::cout << "after:  rate=" << rate.get() << " label=" << label.get() << "\n";

    if (rate.get() != 200) return 1;
    if (label.get() != "streaming") return 1;

    // The Registry destructor stops every attached provider before teardown, so
    // no sink fires into a destroyed registry. We also call stop() explicitly
    // here to demonstrate it is safe and idempotent.
    provider->stop();

    std::cout << "06_provider: OK\n";
    return 0;
}
