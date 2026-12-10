// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// 3x3 affine calibration matrix (libinput-style 6-parameter specification) applied
// to normalized [0, 1] touch coordinates.

#pragma once

#include <string>
#include <utility>

namespace cf_input {

struct CalibrationMatrix {
    // x' = a*x + b*y + c
    // y' = d*x + e*y + f
    float a = 1.0f;
    float b = 0.0f;
    float c = 0.0f;
    float d = 0.0f;
    float e = 1.0f;
    float f = 0.0f;

    static CalibrationMatrix identity() { return CalibrationMatrix{}; }

    // Applies the affine transform and clamps output to [0.0f, 1.0f].
    std::pair<float, float> apply(float x, float y) const;
};

// Parses 6 whitespace-separated floats: "a b c d e f".
bool parse_calibration(const std::string& spec, CalibrationMatrix& out, std::string* err = nullptr);

}  // namespace cf_input
