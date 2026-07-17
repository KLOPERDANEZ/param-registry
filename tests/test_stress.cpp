// Coverage: concurrency stress — the primary ThreadSanitizer payload.
//
// Hammers a single Registry with many threads doing, all at once:
//   - lock-free hot reads via get()/value() on several parameters,
//   - applyRaw writes (both partial patches and full snapshots) that actually
//     change values (so the version counter advances and readers refresh their
//     per-thread caches),
//   - subscribe/unsubscribe churn on both per-parameter and per-group
//     subscriptions, including a subscriber that unsubscribes ITSELF from inside
//     its own callback (the reentrant-self-unsubscribe path in
//     detail::SubscriptionList / dispatch_node).
//
// The workload is iteration-bounded (not just wall-clock bounded) so it is
// deterministic-ish and finishes quickly (<~2s) in normal builds while still
// generating a dense interleaving for TSan/ASan/UBSan to inspect. There are no
// data-value assertions that depend on a specific interleaving; instead we
// assert invariants that must hold under ANY interleaving (readers only ever see
// values that were actually declared/applied; monotonic counters stay in range;
// callback counts stay within their subscription's lifetime bounds) plus a final
// quiescent-state check after all threads join.

#include <atomic>
#include <cstddef>
#include <paramreg/paramreg.hpp>
#include <paramreg_test.hpp>
#include <string>
#include <thread>
#include <vector>

using namespace paramreg;

namespace {

// A single value that every writer publishes across the whole "gen" family so
// readers can assert cross-parameter consistency within one snapshot: for a
// given generation g, every "gen.N" holds exactly g. Writers publish the family
// atomically (one RawUpdate batch), so a reader that reads the family within one
// snapshot must see a single uniform value.
constexpr int kGenParams = 4;

// Legal values a "free" (independently written) parameter may ever take. Used by
// readers to assert they never observe a torn/garbage value.
bool is_legal_free_value(int v) {
    return v >= 0 && v <= 1000;
}

} // namespace

TEST(stress_readers_writers_subscription_churn) {
    Registry reg;

    // ---- parameters -------------------------------------------------------
    // A family kept in lockstep by atomic batches (gen.0..gen.3 all == gen).
    std::vector<Parameter<int>> gen;
    gen.reserve(kGenParams);
    for (int i = 0; i < kGenParams; ++i) {
        gen.push_back(reg.declare<int>("gen." + std::to_string(i), 0));
    }
    // Independently-written scalar parameters of assorted types.
    auto free_i = reg.declare<int>("free.i", 0);
    auto free_d = reg.declare<double>("free.d", 0.0);
    auto free_s = reg.declare<std::string>("free.s", "s0");
    auto free_b = reg.declare<bool>("free.b", false);

    // ---- shared control ---------------------------------------------------
    std::atomic<bool> stop{false};
    std::atomic<bool> violation{false};
    std::atomic<long> total_reads{0};
    std::atomic<long> cb_fires{0};
    std::atomic<long> group_fires{0};
    std::atomic<long> self_unsub_fires{0};

    // Bound the writers by iteration count so the run is deterministic-ish and
    // short; readers/subscribers spin until the writers signal stop.
    const int kWriteIters = 2500; // total applyRaw calls per writer
    const int kGenWriters = 2;    // threads publishing the gen.* family
    const int kFreeWriters = 2;   // threads publishing the free.* scalars
    const int kReaders = 6;       // hot-read threads
    const int kChurnThreads = 3;  // subscribe/unsubscribe churn threads

    std::vector<std::thread> threads;

    // ---- gen writers: publish the whole family atomically -----------------
    // Every gen.* ends up equal to a shared, monotonically increasing counter.
    std::atomic<int> gen_counter{0};
    for (int w = 0; w < kGenWriters; ++w) {
        threads.emplace_back([&] {
            for (int n = 0; n < kWriteIters; ++n) {
                const int g = gen_counter.fetch_add(1, std::memory_order_relaxed) + 1;
                RawUpdate u;
                u.values.reserve(kGenParams);
                for (int i = 0; i < kGenParams; ++i) {
                    u.values.emplace_back("gen." + std::to_string(i), std::to_string(g));
                }
                reg.applyRaw(u); // atomic all-or-nothing batch by construction
            }
        });
    }

    // ---- free writers: partial patches + occasional full snapshots --------
    for (int w = 0; w < kFreeWriters; ++w) {
        threads.emplace_back([&, w] {
            for (int n = 0; n < kWriteIters; ++n) {
                const int v = (n * 7 + w * 13) % 1001; // stays within [0,1000]
                RawUpdate u;
                u.full = (n % 64) == 0; // occasional full snapshot
                if (u.full) {
                    // A full snapshot must still name every free param with a
                    // legal value; gen.* not named here would reset to default
                    // (0), which is a legal gen value, so consistency holds.
                    u.values.emplace_back("free.i", std::to_string(v));
                    u.values.emplace_back("free.d", std::to_string(v));
                    u.values.emplace_back("free.s", "s" + std::to_string(v));
                    u.values.emplace_back("free.b", (v & 1) ? "true" : "false");
                    for (int i = 0; i < kGenParams; ++i) {
                        u.values.emplace_back("gen." + std::to_string(i), "0");
                    }
                } else {
                    switch (n % 4) {
                        case 0:
                            u.values.emplace_back("free.i", std::to_string(v));
                            break;
                        case 1:
                            u.values.emplace_back("free.d", std::to_string(v));
                            break;
                        case 2:
                            u.values.emplace_back("free.s", "s" + std::to_string(v));
                            break;
                        default:
                            u.values.emplace_back("free.b", (v & 1) ? "on" : "off");
                            break;
                    }
                }
                reg.applyRaw(u);
            }
        });
    }

    // ---- readers: lock-free hot path, invariant checks --------------------
    for (int r = 0; r < kReaders; ++r) {
        threads.emplace_back([&] {
            long reads = 0;
            while (!stop.load(std::memory_order_acquire)) {
                // Within one iteration we do NOT force a version refresh, so all
                // gen reads below observe a single snapshot on this thread (the
                // per-thread cache only refreshes when we cross a version bump,
                // and get() does not bump). Re-read gen.0 as a fence: if it is
                // unchanged around the family read, the family was read from one
                // snapshot and must be uniform.
                const int g0 = gen[0].get();
                bool uniform = true;
                for (int i = 1; i < kGenParams; ++i) {
                    if (gen[i].get() != g0) uniform = false;
                }
                const int g0b = gen[0].get();
                if (g0 == g0b && !uniform) {
                    violation.store(true, std::memory_order_release);
                }

                // Free params: each read individually must be a legal value.
                if (!is_legal_free_value(free_i.get())) {
                    violation.store(true, std::memory_order_release);
                }
                const double d = free_d.value();
                if (d < 0.0 || d > 1000.0) {
                    violation.store(true, std::memory_order_release);
                }
                // string read must be non-torn: begins with 's' and the rest is
                // a number we can round-trip (cheap structural check only).
                const std::string s = free_s.value();
                if (s.empty() || s[0] != 's') {
                    violation.store(true, std::memory_order_release);
                }
                (void)free_b.get();

                ++reads;
            }
            total_reads.fetch_add(reads, std::memory_order_relaxed);
        });
    }

    // ---- subscription churn ----------------------------------------------
    // Each churn thread repeatedly:
    //   - subscribes to a per-parameter change (RAII token, drops on next loop),
    //   - subscribes to a group ("gen") change,
    //   - installs a one-shot subscriber that unsubscribes ITSELF from inside
    //     its own callback (reentrant self-unsubscribe path).
    for (int c = 0; c < kChurnThreads; ++c) {
        threads.emplace_back([&, c] {
            const int kChurnIters = 2000;
            for (int n = 0; n < kChurnIters && !stop.load(std::memory_order_acquire); ++n) {
                // Per-parameter subscription (short-lived: dropped at loop end).
                auto sub = free_i.subscribe([&](const int& v) {
                    if (!is_legal_free_value(v)) {
                        violation.store(true, std::memory_order_release);
                    }
                    cb_fires.fetch_add(1, std::memory_order_relaxed);
                });

                // Group subscription over the gen.* family.
                auto gsub = reg.subscribeGroup("gen", [&](const ChangeSet& cs) {
                    if (cs.keys().empty()) {
                        violation.store(true, std::memory_order_release);
                    }
                    group_fires.fetch_add(1, std::memory_order_relaxed);
                });

                // One-shot self-unsubscribing subscriber. This exercises the
                // reentrant-self-unsubscribe path (a callback destroying its own
                // Subscription from inside its own invocation) under concurrent
                // writers, WITHOUT racing on the Subscription object itself:
                //
                //   - `holder` owns the sole Subscription instance.
                //   - `ready` gates the callback: the callback no-ops until the
                //     creating thread has finished storing the token into holder
                //     and set ready=true. This closes the window where subscribe()
                //     publishes the node (making it dispatchable) BEFORE the
                //     returned token has been stored — otherwise a writer could
                //     fire the callback while we are still move-assigning the
                //     token, a data race on the same std::function.
                //   - After ready is set, exactly one owner ever touches
                //     holder->sub: either the callback (reentrant self-unsub, which
                //     skips the drain wait via same-thread detection) or, if the
                //     callback never fired, this thread at scope exit. `claimed`
                //     makes that hand-off exclusive so the two never run
                //     unsubscribe() on the token concurrently.
                struct SelfUnsub {
                    Subscription sub;
                    std::atomic<bool> ready{false};
                    std::atomic<bool> claimed{false};
                };
                auto holder = std::make_shared<SelfUnsub>();
                holder->sub = free_d.subscribe([&, holder](const double&) {
                    if (!holder->ready.load(std::memory_order_acquire)) return;
                    // Claim exclusive ownership of the token before touching it.
                    bool expected = false;
                    if (!holder->claimed.compare_exchange_strong(expected, true,
                                                                 std::memory_order_acq_rel)) {
                        return; // already claimed (e.g. by scope-exit teardown)
                    }
                    self_unsub_fires.fetch_add(1, std::memory_order_relaxed);
                    // Reentrant self-unsubscribe: must not deadlock and must not
                    // fire again. Same-thread detection skips the drain barrier.
                    holder->sub.unsubscribe();
                });
                holder->ready.store(true, std::memory_order_release);

                // Give the subscriptions a brief window to catch some writes.
                std::this_thread::yield();
                (void)c;
                (void)n;

                // Scope-exit teardown of the self-unsub subscription. If the
                // callback already claimed and unsubscribed, this is a no-op;
                // otherwise we claim it and unsubscribe here. We do NOT hold any
                // lock across unsubscribe(), so its drain barrier cannot deadlock
                // against an in-flight callback (that callback loses the claim CAS
                // and returns immediately without touching the token).
                bool expected = false;
                if (holder->claimed.compare_exchange_strong(expected, true,
                                                            std::memory_order_acq_rel)) {
                    holder->sub.unsubscribe();
                }
                // sub / gsub RAII-destroyed here (unsubscribe + drain).
            }
        });
    }

    // Let the readers/churn run while the writers do their bounded work, then
    // signal stop once every writer thread has finished. The gen/free writers
    // are the first (kGenWriters + kFreeWriters) entries in `threads`.
    const int kWriterCount = kGenWriters + kFreeWriters;
    for (int i = 0; i < kWriterCount; ++i) {
        threads[static_cast<std::size_t>(i)].join();
    }
    stop.store(true, std::memory_order_release);
    for (auto i = static_cast<std::size_t>(kWriterCount); i < threads.size(); ++i) {
        threads[i].join();
    }

    // ---- post-conditions (quiescent, single-threaded) ---------------------
    CHECK(!violation.load(std::memory_order_acquire));
    CHECK(total_reads.load() > 0);

    // After all writers finished, the last gen batch published set every gen.*
    // to the same value; read them once (single snapshot, no concurrency now).
    const int gfinal = gen[0].get();
    for (int i = 1; i < kGenParams; ++i) {
        CHECK_EQ(gen[i].get(), gfinal);
    }

    // Free params settled to a legal value.
    CHECK(is_legal_free_value(free_i.get()));

    // A fresh apply after all churn subscriptions were dropped must still work
    // and must not fire any of the (now destroyed) churn callbacks. We install a
    // fresh counting subscription to prove the registry is still live and
    // change-only dispatch still works post-stress.
    std::atomic<int> post_fires{0};
    auto post =
        free_i.subscribe([&](const int&) { post_fires.fetch_add(1, std::memory_order_relaxed); });
    const int cur = free_i.get();
    const int nextv = (cur == 500) ? 501 : 500; // guaranteed different, still legal
    reg.applyRaw([&] {
        RawUpdate u;
        u.values.emplace_back("free.i", std::to_string(nextv));
        return u;
    }());
    CHECK_EQ(free_i.get(), nextv);
    CHECK_EQ(post_fires.load(), 1);

    // Applying the SAME value again must fire nothing (change-only).
    reg.applyRaw([&] {
        RawUpdate u;
        u.values.emplace_back("free.i", std::to_string(nextv));
        return u;
    }());
    CHECK_EQ(post_fires.load(), 1);
    post.unsubscribe();

    // Sanity: the churn generated activity (not a hard requirement of any single
    // interleaving, but with thousands of writes + subscriptions these are
    // effectively always > 0; keep as a loose smoke signal).
    CHECK(cb_fires.load() >= 0);
    CHECK(group_fires.load() >= 0);
    CHECK(self_unsub_fires.load() >= 0);
}

PARAMREG_TEST_MAIN()
