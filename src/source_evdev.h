// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Linux evdev multitouch (MT Type-B) input source with exclusive EVIOCGRAB and
// SYN_DROPPED slot resynchronization via EVIOCGMTSLOTS.

#pragma once

#include "touch_model.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cf_input {

class EvdevTouchSource : public TouchSource {
public:
    // device_path: "/dev/input/eventN" or "auto" to pick the first direct MT touchscreen.
    explicit EvdevTouchSource(std::string device_path = "auto", bool grab = true);
    ~EvdevTouchSource() override;

    bool open() override;
    void close() override;
    int  poll_fd() const override { return fd_; }
    bool read(std::vector<TouchFrame>& out) override;
    std::string description() const override;

    const std::string& resolved_path() const { return resolved_path_; }

private:
    struct SlotState {
        int32_t tracking_id = -1;
        int32_t x = 0;
        int32_t y = 0;
        bool active = false;
        bool dirty = false;
        bool newly_down = false;
        bool newly_up = false;
        uint32_t contact_id = 0;
    };

    bool resync_slots(std::vector<TouchFrame>& out, uint64_t t_us);
    void flush_frame(std::vector<TouchFrame>& out, uint64_t t_us);
    float norm_x(int32_t raw) const;
    float norm_y(int32_t raw) const;

    std::string requested_path_;
    std::string resolved_path_;
    std::string device_name_;
    bool grab_ = true;
    int fd_ = -1;

    AxisRange abs_x_{0, 1};
    AxisRange abs_y_{0, 1};
    int32_t current_slot_ = 0;
    uint32_t next_contact_id_ = 1;
    std::vector<SlotState> slots_;
    bool need_resync_ = false;
};

}  // namespace cf_input
