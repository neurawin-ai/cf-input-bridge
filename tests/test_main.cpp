// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "test_harness.h"

#include <iostream>

int main() {
    int passed = 0;
    int failed_tests = 0;

    for (const auto& tc : cf_test::registry()) {
        const int before = cf_test::failure_count();
        tc.fn();
        if (cf_test::failure_count() == before) {
            ++passed;
            std::cout << "[PASS] " << tc.name << "\n";
        } else {
            ++failed_tests;
            std::cout << "[FAIL] " << tc.name << "\n";
        }
    }

    std::cout << "\nSummary: " << passed << " passed, " << failed_tests << " failed.\n";
    return failed_tests == 0 ? 0 : 1;
}
