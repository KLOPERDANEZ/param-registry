#ifndef PARAMREG_TEST_HPP
#define PARAMREG_TEST_HPP

// =====================================================================
// paramreg_test.hpp — a tiny, header-only, zero-dependency test harness.
//
// Provides test registration plus REQUIRE / CHECK / CHECK_EQ / CHECK_NE /
// CHECK_THROWS assertion macros and a runner that prints results and returns
// a non-zero exit code on any failure.
//
// Usage:
//     #include <paramreg_test.hpp>
//     TEST(my_case) {
//         CHECK_EQ(1 + 1, 2);
//         REQUIRE(ptr != nullptr);   // aborts THIS test on failure
//         CHECK_THROWS(may_throw());
//     }
//     // Exactly one translation unit must define the entry point:
//     PARAMREG_TEST_MAIN()
//
// -------------------- Optional GoogleTest backend --------------------
// The default backend is this built-in harness with zero external deps.
// To run the same test files under GoogleTest instead, compile with
//     -DPARAMREG_TEST_USE_GTEST
// and link against gtest / gtest_main. In that mode TEST(name) forwards to
// GoogleTest's TEST(paramreg, name), the CHECK_* macros map onto EXPECT_*,
// REQUIRE maps onto ASSERT_TRUE, CHECK_THROWS maps onto EXPECT_ANY_THROW, and
// PARAMREG_TEST_MAIN() expands to nothing (link gtest_main for the entry point).
// No test source needs to change to switch backends.
// =====================================================================

#if defined(PARAMREG_TEST_USE_GTEST)

#include <gtest/gtest.h>

#define TEST_CASE_NAME(name) name
#define TEST(name) TEST(paramreg, name)

#define CHECK(cond) EXPECT_TRUE(cond)
#define REQUIRE(cond) ASSERT_TRUE(cond)
#define CHECK_EQ(a, b) EXPECT_EQ((a), (b))
#define CHECK_NE(a, b) EXPECT_NE((a), (b))
#define CHECK_THROWS(expr) EXPECT_ANY_THROW((void)(expr))
#define CHECK_NOTHROW(expr) EXPECT_NO_THROW((void)(expr))
#define PARAMREG_TEST_MAIN()

#else // ---------------- built-in backend ----------------

#include <cstdio>
#include <exception>
#include <string>
#include <vector>

namespace paramreg_test {

// Signalled by REQUIRE failure to abort the current test (only) without
// tearing down the whole process.
struct RequireFailure {};

// Per-run counters, one instance per running test.
struct Context {
    const char* test_name = nullptr;
    int checks = 0;
    int failures = 0;
};

using TestFn = void (*)(Context&);

struct TestCase {
    const char* name;
    TestFn fn;
};

// Function-local static registry so this stays header-only (no ODR issues).
inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

struct Registrar {
    Registrar(const char* name, TestFn fn) { registry().push_back(TestCase{name, fn}); }
};

// Record a check result; print on failure.
inline void report(Context& ctx, bool ok, const char* expr, const char* file, int line) {
    ++ctx.checks;
    if (!ok) {
        ++ctx.failures;
        std::fprintf(stderr, "  [FAIL] %s:%d: %s\n", file, line, expr);
    }
}

inline int run_all() {
    int total_tests = 0;
    int failed_tests = 0;
    long total_checks = 0;

    for (const auto& tc : registry()) {
        ++total_tests;
        Context ctx;
        ctx.test_name = tc.name;
        bool crashed = false;
        const char* crash_what = nullptr;

        std::fprintf(stderr, "[ RUN  ] %s\n", tc.name);
        try {
            tc.fn(ctx);
        } catch (const RequireFailure&) {
            // REQUIRE already recorded a failure and printed the location.
        } catch (const std::exception& e) {
            crashed = true;
            crash_what = e.what();
            ++ctx.failures;
        } catch (...) {
            crashed = true;
            ++ctx.failures;
        }

        total_checks += ctx.checks;
        if (ctx.failures == 0) {
            std::fprintf(stderr, "[  OK  ] %s (%d checks)\n", tc.name, ctx.checks);
        } else {
            ++failed_tests;
            if (crashed) {
                std::fprintf(stderr, "  [FAIL] uncaught exception: %s\n",
                             crash_what ? crash_what : "(non-std exception)");
            }
            std::fprintf(stderr, "[ FAIL ] %s (%d/%d checks failed)\n", tc.name, ctx.failures,
                         ctx.checks);
        }
    }

    std::fprintf(stderr, "\n==================================================\n");
    std::fprintf(stderr, "Tests:  %d run, %d passed, %d failed\n", total_tests,
                 total_tests - failed_tests, failed_tests);
    std::fprintf(stderr, "Checks: %ld total\n", total_checks);
    std::fprintf(stderr, "==================================================\n");

    return failed_tests == 0 ? 0 : 1;
}

} // namespace paramreg_test

// -------------------- registration --------------------
// TEST(name) { ... } defines a test body with an implicit `paramreg_test::Context& _prtest_ctx`.
#define TEST(name)                                                                  \
    static void prtest_##name(paramreg_test::Context& _prtest_ctx);                 \
    static const paramreg_test::Registrar prtest_reg_##name(#name, &prtest_##name); \
    static void prtest_##name(paramreg_test::Context& _prtest_ctx)

// -------------------- assertions --------------------
// CHECK: record failure but keep running the rest of the test.
#define CHECK(cond) \
    ::paramreg_test::report(_prtest_ctx, static_cast<bool>(cond), #cond, __FILE__, __LINE__)

// REQUIRE: like CHECK, but abort the CURRENT test on failure.
#define REQUIRE(cond)                                                                \
    do {                                                                             \
        bool _prtest_ok = static_cast<bool>(cond);                                   \
        ::paramreg_test::report(_prtest_ctx, _prtest_ok, #cond, __FILE__, __LINE__); \
        if (!_prtest_ok) throw ::paramreg_test::RequireFailure{};                    \
    } while (0)

#define CHECK_EQ(a, b) \
    ::paramreg_test::report(_prtest_ctx, ((a) == (b)), #a " == " #b, __FILE__, __LINE__)

#define CHECK_NE(a, b) \
    ::paramreg_test::report(_prtest_ctx, ((a) != (b)), #a " != " #b, __FILE__, __LINE__)

// CHECK_THROWS: passes iff evaluating expr throws.
#define CHECK_THROWS(expr)                                                                         \
    do {                                                                                           \
        bool _prtest_threw = false;                                                                \
        try {                                                                                      \
            (void)(expr);                                                                          \
        } catch (...) {                                                                            \
            _prtest_threw = true;                                                                  \
        }                                                                                          \
        ::paramreg_test::report(_prtest_ctx, _prtest_threw, "throws: " #expr, __FILE__, __LINE__); \
    } while (0)

// CHECK_NOTHROW: passes iff evaluating expr does NOT throw.
#define CHECK_NOTHROW(expr)                                                               \
    do {                                                                                  \
        bool _prtest_threw = false;                                                       \
        try {                                                                             \
            (void)(expr);                                                                 \
        } catch (...) {                                                                   \
            _prtest_threw = true;                                                         \
        }                                                                                 \
        ::paramreg_test::report(_prtest_ctx, !_prtest_threw, "nothrow: " #expr, __FILE__, \
                                __LINE__);                                                \
    } while (0)

// -------------------- entry point --------------------
#define PARAMREG_TEST_MAIN()               \
    int main() {                           \
        return ::paramreg_test::run_all(); \
    }

#endif // PARAMREG_TEST_USE_GTEST

#endif // PARAMREG_TEST_HPP
