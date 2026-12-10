// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Minimal zero-dependency test harness for cf-input-tests.

#pragma once

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace cf_test {

struct TestCase {
    std::string name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}

inline int& failure_count() {
    static int f = 0;
    return f;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) {
        registry().push_back(TestCase{name, fn});
    }
};

#define CF_TEST(name)                                      \
    static void cf_test_fn_##name();                       \
    static ::cf_test::Registrar cf_test_reg_##name(        \
        #name, &cf_test_fn_##name);                        \
    static void cf_test_fn_##name()

#define CF_EXPECT_TRUE(cond)                                                          \
    do {                                                                              \
        if (!(cond)) {                                                                \
            ++::cf_test::failure_count();                                             \
            std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__                     \
                      << ": expected true: " #cond "\n";                              \
        }                                                                             \
    } while (0)

#define CF_EXPECT_FALSE(cond) CF_EXPECT_TRUE(!(cond))

#define CF_EXPECT_EQ(a, b)                                                            \
    do {                                                                              \
        const auto _a = (a);                                                          \
        const auto _b = (b);                                                          \
        if (!(_a == _b)) {                                                            \
            ++::cf_test::failure_count();                                             \
            std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__                     \
                      << ": expected " #a " == " #b " (got " << _a << " vs " << _b    \
                      << ")\n";                                                       \
        }                                                                             \
    } while (0)

#define CF_EXPECT_NEAR(a, b, eps)                                                     \
    do {                                                                              \
        const double _a = static_cast<double>(a);                                     \
        const double _b = static_cast<double>(b);                                     \
        if (std::fabs(_a - _b) > (eps)) {                                             \
            ++::cf_test::failure_count();                                             \
            std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__                     \
                      << ": expected |" #a " - " #b "| <= " << (eps)                  \
                      << " (got " << _a << " vs " << _b << ")\n";                     \
        }                                                                             \
    } while (0)

}  // namespace cf_test
