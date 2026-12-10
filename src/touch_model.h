// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Normalized, OS-independent touch contact model and pluggable Source/Sink interfaces.

#pragma once

#include "virtio_input.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cf_input {

struct AxisRange {
    int32_t min = 0;
    int32_t max = 0;

    bool valid() const { return max > min; }
    int32_t span() const { return max - min; }
};

struct TouchscreenSpec {
    std::string name;
    AxisRange x{0, 1920};
    AxisRange y{0, 720};
    int32_t max_slot = 10;          // inclusive upper bound of ABS_MT_SLOT
    int32_t max_tracking_id = 10;   // inclusive upper bound of ABS_MT_TRACKING_ID (0..max)
};

enum class ContactState : uint8_t {
    Down,
    Move,
    Up,
};

struct Contact {
    uint32_t     id = 0;    // Source-assigned stable contact identifier (e.g. evdev tracking_id)
    float        x  = 0.0f; // Normalized [0.0, 1.0]
    float        y  = 0.0f; // Normalized [0.0, 1.0]
    ContactState state = ContactState::Down;
};

struct TouchFrame {
    std::vector<Contact> contacts;
    uint64_t t_us = 0;
};

// Pluggable input source (implemented: Linux evdev; documented adapters: Wayland wl_touch,
// X11 XInput2, Windows WM_POINTER, macOS NSTouch).
class TouchSource {
public:
    virtual ~TouchSource() = default;
    virtual bool open() = 0;
    virtual void close() = 0;
    virtual int  poll_fd() const = 0;
    virtual bool read(std::vector<TouchFrame>& out) = 0;
    virtual std::string description() const = 0;
};

// Pluggable output sink (implemented: Cuttlefish virtio-input stream, Linux uinput test sink;
// documented adapters: Cuttlefish --server_fd, crosvm --input socket).
class TouchSink {
public:
    virtual ~TouchSink() = default;
    virtual bool configure(const TouchscreenSpec& spec) = 0;
    virtual bool write(const std::vector<VirtioInputEvent>& frame) = 0;
    virtual std::string description() const = 0;
};

}  // namespace cf_input
