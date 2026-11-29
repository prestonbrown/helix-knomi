// SPDX-License-Identifier: GPL-3.0-or-later
//
// A minimal test harness: TEST registers a case, CHECK records a failure and carries on.
#pragma once

#include <cstdio>
#include <functional>
#include <vector>

namespace knomi_test {

struct Case { const char* name; std::function<void()> fn; };
std::vector<Case>& registry();
extern int failures;

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

}  // namespace knomi_test

#define KT_CAT2(a, b) a##b
#define KT_CAT(a, b) KT_CAT2(a, b)
#define TEST(name)                                                                     \
    static void KT_CAT(test_fn_, __LINE__)();                                          \
    static knomi_test::Registrar KT_CAT(test_reg_, __LINE__)(name, KT_CAT(test_fn_, __LINE__)); \
    static void KT_CAT(test_fn_, __LINE__)()
#define CHECK(expr)                                                                    \
    do {                                                                               \
        if (!(expr)) {                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
            ++knomi_test::failures;                                                    \
        }                                                                              \
    } while (0)
