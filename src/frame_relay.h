// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Whole-frame accumulator and active-slot tracker for cf-input-attach.
// Guarantees cf_vhost_user_input never receives partial frames and always receives
// a clean lift-all frame if the bridge disconnects mid-gesture.

#pragma once

#include "virtio_input.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <vector>

namespace cf_input {

class FrameRelayBuffer {
public:
    using FrameCallback = std::function<void(const std::vector<VirtioInputEvent>&)>;

    explicit FrameRelayBuffer(FrameCallback on_frame);

    // Feeds arbitrary raw bytes from the bridge socket. Emits zero or more complete
    // SYN_REPORT-terminated frames to on_frame.
    void feed_bytes(const uint8_t* data, size_t len);

    // Discards any incomplete bytes/events and, if any MT slots are still down from
    // previously forwarded frames, emits a clean lift-all frame.
    void on_disconnect();

    size_t pending_byte_count() const { return partial_bytes_.size(); }
    size_t pending_event_count() const { return pending_frame_.size(); }
    size_t active_slot_count() const { return active_slots_.size(); }

private:
    void track_forwarded_frame(const std::vector<VirtioInputEvent>& frame);

    FrameCallback on_frame_;
    std::vector<uint8_t> partial_bytes_;
    std::vector<VirtioInputEvent> pending_frame_;

    // Tracked state across already-forwarded frames (for safe lift-all on disconnect).
    int32_t current_slot_ = 0;
    std::set<int32_t> active_slots_;
    bool btn_touch_down_ = false;
};

}  // namespace cf_input
