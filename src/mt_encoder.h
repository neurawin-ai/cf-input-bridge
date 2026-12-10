// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Encodes normalized TouchFrame contacts into Cuttlefish virtio-input multitouch
// type-B event sequences matching webRTC TouchDevice::SendMultiTouchEvent.

#pragma once

#include "calibration.h"
#include "touch_model.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace cf_input {

class MtEncoder {
public:
    explicit MtEncoder(const TouchscreenSpec& spec = TouchscreenSpec{},
                       const CalibrationMatrix& calibration = CalibrationMatrix::identity());

    void reconfigure(const TouchscreenSpec& spec);
    void set_calibration(const CalibrationMatrix& calibration);

    // Encodes a single TouchFrame into a complete virtio-input sequence ending with SYN_REPORT.
    // Returns an empty vector if no events needed to be emitted.
    std::vector<VirtioInputEvent> encode(const TouchFrame& frame);

    // Releases all currently active contacts cleanly (ABS_MT_TRACKING_ID=-1 + BTN_TOUCH=0 + SYN_REPORT).
    // Returns an empty vector if no contacts are currently active.
    std::vector<VirtioInputEvent> release_all();

    size_t active_contact_count() const { return id_to_slot_.size(); }
    int32_t max_slots() const { return static_cast<int32_t>(slot_in_use_.size()); }

    // Exposed for deterministic wraparound testing.
    void set_next_tracking_id_for_test(int32_t next_id) { next_tracking_id_ = next_id; }

private:
    int32_t acquire_slot(uint32_t contact_id);
    int32_t next_tracking_id();
    int32_t scale_axis(float norm, const AxisRange& range) const;

    TouchscreenSpec spec_;
    CalibrationMatrix calibration_;
    std::vector<bool> slot_in_use_;
    std::unordered_map<uint32_t, int32_t> id_to_slot_;
    int32_t next_tracking_id_ = 1;
};

}  // namespace cf_input
