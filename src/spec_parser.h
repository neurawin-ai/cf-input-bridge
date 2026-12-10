// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Zero-dependency parser for Cuttlefish touchscreen_spec_N JSON files and
// the single-line JSON hello sent by cf-input-attach.

#pragma once

#include "touch_model.h"

#include <string>

namespace cf_input {

struct AttachHello {
    std::string device_config;
    std::string kind = "touchscreen";
    int index = 0;
};

// Parses a Cuttlefish touchscreen_spec_N JSON string into TouchscreenSpec.
bool parse_touchscreen_spec_json(const std::string& json,
                                 TouchscreenSpec& out,
                                 std::string* err = nullptr);

// Reads and parses a touchscreen_spec_N file from disk.
bool parse_touchscreen_spec_file(const std::string& path,
                                 TouchscreenSpec& out,
                                 std::string* err = nullptr);

// Serializes/parses the single-line JSON hello (without trailing newline in parse).
std::string format_attach_hello(const AttachHello& hello);
bool parse_attach_hello(const std::string& line, AttachHello& out, std::string* err = nullptr);

}  // namespace cf_input
