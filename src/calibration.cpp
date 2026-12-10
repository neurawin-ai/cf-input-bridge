// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "calibration.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace cf_input {

std::pair<float, float> CalibrationMatrix::apply(float x, float y) const {
    float nx = a * x + b * y + c;
    float ny = d * x + e * y + f;
    nx = std::clamp(nx, 0.0f, 1.0f);
    ny = std::clamp(ny, 0.0f, 1.0f);
    return {nx, ny};
}

bool parse_calibration(const std::string& spec, CalibrationMatrix& out, std::string* err) {
    std::istringstream iss(spec);
    CalibrationMatrix m;
    if (!(iss >> m.a >> m.b >> m.c >> m.d >> m.e >> m.f)) {
        if (err) {
            *err = "calibration requires 6 whitespace-separated floats: \"a b c d e f\"";
        }
        return false;
    }
    std::string trailing;
    if (iss >> trailing) {
        if (err) {
            *err = "unexpected trailing token in calibration: " + trailing;
        }
        return false;
    }
    const float vals[6] = {m.a, m.b, m.c, m.d, m.e, m.f};
    for (float v : vals) {
        if (!std::isfinite(v)) {
            if (err) {
                *err = "calibration values must be finite numbers";
            }
            return false;
        }
    }
    out = m;
    return true;
}

}  // namespace cf_input
