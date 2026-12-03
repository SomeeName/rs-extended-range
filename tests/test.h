#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sal.h>
#include <string>
#include <type_traits>
#include <vector>

namespace rsxrtest {
struct Case {
    const char* name;
    void (*fn)();
    const char* expectedFailure;
    int attempts;  // TIMING_TEST: retries only an explicitly refused setup, never a failed CHECK or exception
};

inline std::vector<Case>& Cases() {
    static std::vector<Case> c;

    return c;
}

inline int& Failures() {
    static int f = 0;

    return f;
}

struct Reg {
    Reg(const char* n, void (*f)(), const char* why = nullptr, int attempts = 1) {
        Cases().push_back({n, f, why, attempts});
    }
};

// CHECKs evaluated so far: a test that ran none (and did not Skip) fails, so a setup that returns early or a loop
// over an empty set cannot pass silently.
inline int& Checks() {
    static int c = 0;

    return c;
}

// Set by Skip for the running test: the environment lacks a device or asset files. Counted and reported.
inline bool& Skipped() {
    static bool s = false;

    return s;
}

inline void Fail(const char* file, int line, const char* expr) {
    std::printf("  FAIL %s:%d: %s\n", file, line, expr);
    ++Failures();
}

// Types CHECK_EQ can print. Any other type prints only the expression.
template <class U>
constexpr bool kPrintable = std::is_arithmetic_v<U> || std::is_enum_v<U> || std::is_pointer_v<U> ||
                            std::is_null_pointer_v<U> || std::is_same_v<U, std::string>;

// Writes a printable form of one side of a failed CHECK_EQ into out. Returns false for a type it cannot print. A C
// string prints at most 60 characters, so a pointer into a buffer without a terminator cannot read past it.
template <class T>
bool Describe(char* out, size_t size, const T& v) {
    using U = std::decay_t<T>;

    if constexpr (!kPrintable<U>) {
        return false;
    } else {
        if constexpr (std::is_same_v<U, bool>) {
            std::snprintf(out, size, "%s", v ? "true" : "false");
        } else if constexpr (std::is_same_v<U, char*> || std::is_same_v<U, const char*>) {
            const char* s = v;

            if (s) {
                std::snprintf(out, size, "\"%.60s\"", s);
            } else {
                std::snprintf(out, size, "null");
            }
        } else if constexpr (std::is_same_v<U, std::string>) {
            std::snprintf(out, size, "\"%.60s\"", v.c_str());
        } else if constexpr (std::is_floating_point_v<U>) {
            std::snprintf(out, size, "%.9g", static_cast<double>(v));
        } else if constexpr (std::is_enum_v<U> || std::is_signed_v<U>) {
            std::snprintf(out, size, "%lld", static_cast<long long>(v));
        } else if constexpr (std::is_integral_v<U>) {
            std::snprintf(out, size, "%llu (0x%llX)", static_cast<unsigned long long>(v),
                          static_cast<unsigned long long>(v));
        } else if constexpr (std::is_null_pointer_v<U>) {
            std::snprintf(out, size, "nullptr");
        } else {
            std::snprintf(out, size, "0x%08llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(v)));
        }

        return true;
    }
}

// A failed CHECK_EQ: prints both values when their types can be printed, otherwise only the expression.
template <class A, class B>
void FailEq(const char* file, int line, const char* expr, const A& a, const B& b) {
    char left[128], right[128];

    if (!Describe(left, sizeof left, a) || !Describe(right, sizeof right, b)) {
        Fail(file, line, expr);
        return;
    }

    std::printf("  FAIL %s:%d: %s (left %s, right %s)\n", file, line, expr, left, right);
    ++Failures();
}

// A failed CHECK_NEAR: prints both values and the allowed difference.
inline void FailNear(const char* file, int line, const char* expr, double a, double b, double eps) {
    std::printf("  FAIL %s:%d: %s (left %.9g, right %.9g, difference %.9g, allowed %.9g)\n", file, line, expr, a, b,
                std::fabs(a - b), eps);
    ++Failures();
}

inline void Skip(const char* why) {
    std::printf("  SKIP %s\n", why);
    Skipped() = true;
}

inline const char*& SetupRetry() {
    static const char* reason = nullptr;

    return reason;
}

// Only before the operation under test: return from the test when the environment is not ready.
inline bool Ready(bool ready, const char* why) {
    if (!ready) {
        SetupRetry() = why;
    }

    return ready;
}

// A resource a test cannot run without (VirtualAlloc, CreateThread, a locked level's bits): stops the run with a
// message instead of crashing on the null pointer later, and tells /analyze the result is non-null.
template <class T>
_Ret_notnull_ T* Must(T* p, const char* what) {
    if (!p) {
        std::printf("  FATAL: %s failed\n", what);
        std::abort();
    }

    return p;
}
}  // namespace rsxrtest

#define TEST(name)                                                                                                     \
    static void name();                                                                                                \
    static rsxrtest::Reg reg_##name(#name, name);                                                                      \
    static void name()
// A test whose inline asm uses EBX, which AddressSanitizer needs as its frame pointer (C5073): not instrumented
// in the -Asan build (build.ps1); a plain TEST everywhere else.
#ifdef __SANITIZE_ADDRESS__
#define RSXR_NO_ASAN __declspec(no_sanitize_address)
#else
#define RSXR_NO_ASAN
#endif
#define TEST_NO_ASAN(name)                                                                                             \
    static void name();                                                                                                \
    static rsxrtest::Reg reg_##name(#name, name);                                                                      \
    RSXR_NO_ASAN static void name()
// Up to three attempts when Ready refuses setup before the operation under test. CHECKs and exceptions never retry.
#define TIMING_TEST(name)                                                                                              \
    static void name();                                                                                                \
    static rsxrtest::Reg reg_##name(#name, name, nullptr, 3);                                                          \
    static void name()
// Strict expected failure: an unexpected pass fails the run so the marker cannot silently go stale.
#define XFAIL_TEST(name, why)                                                                                          \
    static void name();                                                                                                \
    static rsxrtest::Reg reg_##name(#name, name, why);                                                                 \
    static void name()
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        ++rsxrtest::Checks();                                                                                          \
        if (!(x))                                                                                                      \
            rsxrtest::Fail(__FILE__, __LINE__, #x);                                                                    \
    } while (0)
#define CHECK_EQ(a, b)                                                                                                 \
    do {                                                                                                               \
        ++rsxrtest::Checks();                                                                                          \
        const auto& rsxrLeft = (a);                                                                                    \
        const auto& rsxrRight = (b);                                                                                   \
        if (!(rsxrLeft == rsxrRight))                                                                                  \
            rsxrtest::FailEq(__FILE__, __LINE__, #a " == " #b, rsxrLeft, rsxrRight);                                   \
    } while (0)
// Passes when two floating-point values differ by at most eps. A NaN on either side fails.
#define CHECK_NEAR(a, b, eps)                                                                                          \
    do {                                                                                                               \
        ++rsxrtest::Checks();                                                                                          \
        const double rsxrLeft = static_cast<double>(a);                                                                \
        const double rsxrRight = static_cast<double>(b);                                                               \
        const double rsxrEps = static_cast<double>(eps);                                                               \
        if (!(std::fabs(rsxrLeft - rsxrRight) <= rsxrEps))                                                             \
            rsxrtest::FailNear(__FILE__, __LINE__, #a " near " #b, rsxrLeft, rsxrRight, rsxrEps);                      \
    } while (0)
