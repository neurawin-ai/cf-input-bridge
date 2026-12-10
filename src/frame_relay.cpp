// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "frame_relay.h"

namespace cf_input {

FrameRelayBuffer::FrameRelayBuffer(FrameCallback on_frame)
    : on_frame_(std::move(on_frame)) {}

void FrameRelayBuffer::feed_bytes(const uint8_t* data, size_t len) {
    if (!data || len == 0) {
        return;
    }

    partial_bytes_.insert(partial_bytes_.end(), data, data + len);

    size_t offset = 0;
    while (partial_bytes_.size() - offset >= sizeof(VirtioInputEvent)) {
        const VirtioInputEvent ev = decode_event_le(partial_bytes_.data() + offset);
        offset += sizeof(VirtioInputEvent);

        pending_frame_.push_back(ev);
        if (is_syn_report(ev)) {
            if (on_frame_) {
                on_frame_(pending_frame_);
            }
            track_forwarded_frame(pending_frame_);
            pending_frame_.clear();
        }
    }

    if (offset > 0) {
        partial_bytes_.erase(partial_bytes_.begin(),
                             partial_bytes_.begin() + static_cast<ptrdiff_t>(offset));
    }
}

void FrameRelayBuffer::track_forwarded_frame(const std::vector<VirtioInputEvent>& frame) {
    for (const auto& ev : frame) {
        if (ev.type == ev::kAbs) {
            if (ev.code == ev::kAbsMtSlot) {
                current_slot_ = ev.value;
            } else if (ev.code == ev::kAbsMtTrackingId) {
                if (ev.value >= 0) {
                    active_slots_.insert(current_slot_);
                } else {
                    active_slots_.erase(current_slot_);
                }
            }
        } else if (ev.type == ev::kKey && ev.code == ev::kBtnTouch) {
            btn_touch_down_ = (ev.value != 0);
        }
    }
}

void FrameRelayBuffer::on_disconnect() {
    partial_bytes_.clear();
    pending_frame_.clear();

    if (active_slots_.empty() && !btn_touch_down_) {
        return;
    }

    std::vector<VirtioInputEvent> lift;
    lift.reserve(active_slots_.size() * 2 + 2);
    for (int32_t slot : active_slots_) {
        lift.push_back(make_event(ev::kAbs, ev::kAbsMtSlot, slot));
        lift.push_back(make_event(ev::kAbs, ev::kAbsMtTrackingId, -1));
    }
    active_slots_.clear();
    lift.push_back(make_event(ev::kKey, ev::kBtnTouch, 0));
    btn_touch_down_ = false;
    lift.push_back(make_syn_report());

    if (on_frame_) {
        on_frame_(lift);
    }
}

}  // namespace cf_input
