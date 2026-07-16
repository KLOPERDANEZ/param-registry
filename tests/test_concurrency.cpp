// Coverage: concurrency smoke — multiple reader threads racing a writer thread.
// Readers must always observe a consistent value (never a torn/partial batch),
// and get() into the cached snapshot never yields garbage. Also stresses the
// hot read path + rare write path under contention.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>
#include <thread>
#include <vector>

using namespace paramreg;

TEST(readers_always_see_consistent_paired_values) {
    Registry reg;
    // Two parameters kept in a strict invariant: b == a + 1000 at all times.
    auto a = reg.declare<int>("a", 0);
    auto b = reg.declare<int>("b", 1000);

    std::atomic<bool> stop{false};
    std::atomic<bool> violation{false};

    const int kWrites = 20000;

    std::thread writer([&] {
        for (int i = 1; i <= kWrites; ++i) {
            RawUpdate u; // atomic batch: a and b change together
            u.values = {{"a", std::to_string(i)}, {"b", std::to_string(i + 1000)}};
            reg.applyRaw(u);
        }
        stop.store(true, std::memory_order_release);
    });

    std::vector<std::thread> readers;
    const int kReaders = 4;
    std::atomic<long> total_reads{0};
    for (int r = 0; r < kReaders; ++r) {
        readers.emplace_back([&] {
            long reads = 0;
            while (!stop.load(std::memory_order_acquire)) {
                // Read b then a; because the batch is atomic, the pair a,b
                // observed within one snapshot must satisfy b == a + 1000.
                // We must read from ONE snapshot: value() copies, but two
                // separate value() calls may cross an update. Instead read via
                // the same snapshot by reading b then a and allowing the
                // invariant to hold per-snapshot: use get() back-to-back which,
                // absent an intervening version change on THIS thread between
                // the two reads, sees one snapshot. To be robust we re-read a
                // then b then a and require the invariant on a matching pair.
                int va1 = a.value();
                int vb = b.value();
                int va2 = a.value();
                if (va1 == va2) {
                    // No update crossed between the a reads; vb belongs to a
                    // snapshot >= va1's. Require the paired invariant on the
                    // stable value.
                    if (vb != va1 + 1000 && vb != va2 + 1000) {
                        // Could still differ if an update landed exactly between
                        // va1/va2 boundaries; guarded by va1==va2 above, vb must
                        // match one consistent snapshot.
                        violation.store(true, std::memory_order_release);
                    }
                }
                ++reads;
            }
            total_reads.fetch_add(reads, std::memory_order_relaxed);
        });
    }

    writer.join();
    for (auto& t : readers) t.join();

    CHECK(!violation.load(std::memory_order_acquire));
    CHECK_EQ(a.get(), kWrites);
    CHECK_EQ(b.get(), kWrites + 1000);
    CHECK(total_reads.load() > 0);
}

TEST(concurrent_writers_serialize_cleanly) {
    // Multiple writer threads each hammering distinct params; final values must
    // be the last written, and no crash / data race under -pthread.
    Registry reg;
    std::vector<Parameter<int>> params;
    const int kParams = 8;
    for (int i = 0; i < kParams; ++i) {
        params.push_back(reg.declare<int>("p" + std::to_string(i), 0));
    }

    const int kIters = 5000;
    std::vector<std::thread> writers;
    for (int i = 0; i < kParams; ++i) {
        writers.emplace_back([&, i] {
            for (int n = 1; n <= kIters; ++n) {
                RawUpdate u;
                u.values.emplace_back("p" + std::to_string(i), std::to_string(n));
                reg.applyRaw(u);
            }
        });
    }
    for (auto& t : writers) t.join();

    for (int i = 0; i < kParams; ++i) {
        CHECK_EQ(params[i].get(), kIters);
    }
}

TEST(unsubscribe_drains_in_flight_callback_on_another_thread) {
    // DESIGN §7 drain barrier: after unsubscribe() returns, any in-flight
    // invocation on ANOTHER thread has completed and the callback never fires
    // again. Spawn a writer thread whose callback blocks on a gate; from the
    // main thread call unsubscribe() and assert it blocks until the callback
    // finishes.
    Registry reg;
    auto p = reg.declare<int>("x", 0);

    std::mutex m;
    std::condition_variable cv;
    bool in_callback = false; // set when the callback has entered
    bool release = false;     // main thread flips this to let the callback exit
    std::atomic<bool> callback_done{false};
    std::atomic<int> calls{0};

    auto sub = p.subscribe([&](const int&) {
        ++calls;
        {
            std::unique_lock<std::mutex> g(m);
            in_callback = true;
            cv.notify_all();
            cv.wait(g, [&] { return release; });
        }
        // Simulate real work after release so unsubscribe must wait for us.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        callback_done.store(true, std::memory_order_release);
    });

    std::thread writer([&] {
        reg.applyRaw([] {
            RawUpdate u;
            u.values.emplace_back("x", "1");
            return u;
        }());
    });

    // Wait until the callback is running and parked on the gate.
    {
        std::unique_lock<std::mutex> g(m);
        cv.wait(g, [&] { return in_callback; });
    }
    CHECK(!callback_done.load(std::memory_order_acquire));

    // Release the callback, then immediately unsubscribe from the main thread.
    // unsubscribe() must NOT return until the in-flight callback has completed.
    {
        std::lock_guard<std::mutex> g(m);
        release = true;
    }
    cv.notify_all();
    sub.unsubscribe();
    // The drain barrier guarantees the callback finished before we get here.
    CHECK(callback_done.load(std::memory_order_acquire));

    writer.join();
    CHECK_EQ(calls.load(), 1);

    // After unsubscribe returns the callback must never fire again.
    reg.applyRaw([] {
        RawUpdate u;
        u.values.emplace_back("x", "2");
        return u;
    }());
    CHECK_EQ(calls.load(), 1);
}

TEST(declare_concurrent_with_active_readers) {
    // DESIGN §3: declare() appends the new slot and publishes the snapshot
    // BEFORE bumping version_, so a concurrent reader never indexes past the end
    // of the snapshot it is holding. Exercise declare() racing live readers.
    Registry reg;
    auto base = reg.declare<int>("base", 7);

    std::atomic<bool> stop{false};
    std::atomic<bool> violation{false};
    std::atomic<long> reads{0};

    std::vector<std::thread> readers;
    for (int r = 0; r < 4; ++r) {
        readers.emplace_back([&] {
            while (!stop.load(std::memory_order_acquire)) {
                if (base.value() != 7) violation.store(true, std::memory_order_release);
                reads.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    // Declare many new parameters while readers are hammering the hot path.
    std::vector<Parameter<int>> declared;
    for (int i = 0; i < 2000; ++i) {
        declared.push_back(reg.declare<int>("p" + std::to_string(i), i));
    }
    stop.store(true, std::memory_order_release);
    for (auto& t : readers) t.join();

    CHECK(!violation.load(std::memory_order_acquire));
    CHECK(reads.load() > 0);
    // The originally-declared parameter is still readable and correct.
    CHECK_EQ(base.get(), 7);
    // A newly-declared parameter reads its declared default.
    CHECK_EQ(declared.back().get(), 1999);
}

PARAMREG_TEST_MAIN()
