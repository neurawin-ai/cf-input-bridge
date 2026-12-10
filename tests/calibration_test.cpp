// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "calibration.h"
#include "test_harness.h"

using namespace cf_input;

CF_TEST(calibration_identity) {
    CalibrationMatrix m;
    CF_EXPECT_TRUE(parse_calibration("1 0 0 0 1 0", m));
    auto [x, y] = m.apply(0.25f, 0.75f);
    CF_EXPECT_NEAR(x, 0.25f, 1e-5);
    CF_EXPECT_NEAR(y, 0.75f, 1e-5);
}

CF_TEST(calibration_rotate_90_cw) {
    // 90 deg CW: x' = y, y' = 1 - x  => "0 1 0 -1 0 1"
    CalibrationMatrix m;
    CF_EXPECT_TRUE(parse_calibration("0 1 0 -1 0 1", m));
    auto [x, y] = m.apply(0.2f, 0.8f);
    CF_EXPECT_NEAR(x, 0.8f, 1e-5);
    CF_EXPECT_NEAR(y, 0.8f, 1e-5);

    auto [x2, y2] = m.apply(1.0f, 0.0f);
    CF_EXPECT_NEAR(x2, 0.0f, 1e-5);
    CF_EXPECT_NEAR(y2, 0.0f, 1e-5);
}

CF_TEST(calibration_flip_horizontal) {
    // Horizontal flip: x' = 1 - x, y' = y => "-1 0 1 0 1 0"
    CalibrationMatrix m;
    CF_EXPECT_TRUE(parse_calibration("-1 0 1 0 1 0", m));
    auto [x, y] = m.apply(0.15f, 0.6f);
    CF_EXPECT_NEAR(x, 0.85f, 1e-5);
    CF_EXPECT_NEAR(y, 0.6f, 1e-5);
}

CF_TEST(calibration_crop_window_and_clamp) {
    // Guest window occupies horizontal [0.25, 0.75] of host screen => x' = 2*x - 0.5
    CalibrationMatrix m;
    CF_EXPECT_TRUE(parse_calibration("2 0 -0.5 0 1 0", m));

    auto [x_mid, y_mid] = m.apply(0.5f, 0.4f);
    CF_EXPECT_NEAR(x_mid, 0.5f, 1e-5);
    CF_EXPECT_NEAR(y_mid, 0.4f, 1e-5);

    // Outside left/right window edges clamp cleanly to [0, 1]
    auto [x_left, _1] = m.apply(0.1f, 0.5f);
    auto [x_right, _2] = m.apply(0.9f, 0.5f);
    (void)_1;
    (void)_2;
    CF_EXPECT_NEAR(x_left, 0.0f, 1e-5);
    CF_EXPECT_NEAR(x_right, 1.0f, 1e-5);
}

CF_TEST(calibration_invalid_strings_rejected) {
    CalibrationMatrix m;
    std::string err;
    CF_EXPECT_FALSE(parse_calibration("1 0 0 0 1", m, &err));
    CF_EXPECT_FALSE(parse_calibration("1 0 0 0 1 0 9", m, &err));
    CF_EXPECT_FALSE(parse_calibration("a b c d e f", m, &err));
}
