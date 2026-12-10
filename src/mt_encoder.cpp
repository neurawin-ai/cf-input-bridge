// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "mt_encoder.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cf_input {

MtEncoder::MtEncoder(const TouchscreenSpec& spec, const CalibrationMatrix& calibration)
    : spec_(spec), calibration_(calibration) {
    reconfigure(spec);
}

void MtEncoder::reconfigure(const TouchscreenSpec& spec) {
    spec_ = spec;
    const size_t num_slots = static_cast<size_t>(std::max<int32_t>(1, spec_.max_slot + 1));
    slot_in_use_.assign(num_slots, false);
    id_to_slot_.clear();
}

void MtEncoder::set_calibration(const CalibrationMatrix& calibration) {
    calibration_ = calibration;
}

int32_t MtEncoder::acquire_slot(uint32_t contact_id) {
    for (size_t i = 0; i < slot_in_use_.size(); ++i) {
        if (!slot_in_use_[i]) {
            slot_in_use_[i] = true;
            id_to_slot_[contact_id] = static_cast<int32_t>(i);
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

int32_t MtEncoder::next_tracking_id() {
    int32_t id = next_tracking_id_;
    if (next_tracking_id_ == std::numeric_limits<int32_t>::max()) {
        next_tracking_id_ = 1;
    } else {
        ++next_tracking_id_;
    }
    return id;
}

int32_t MtEncoder::scale_axis(float norm, const AxisRange& range) const {
    const float clamped = std::clamp(norm, 0.0f, 1.0f);
    const double scaled = static_cast<double>(range.min) +
                          static_cast<double>(clamped) * static_cast<double>(range.span());
    const long long rounded = std::llround(scaled);
    return static_cast<int32_t>(
        std::clamp<long long>(rounded, range.min, range.max));
}

std::vector<VirtioInputEvent> MtEncoder::encode(const TouchFrame& frame) {
    std::vector<VirtioInputEvent> out;
    if (frame.contacts.empty()) {
        return out;
    }

    const bool had_contacts_before = !id_to_slot_.empty();
    bool btn_touch_down_emitted = false;
    out.reserve(frame.contacts.size() * 4 + 2);

    for (const Contact& c : frame.contacts) {
        auto it = id_to_slot_.find(c.id);
        if (c.state == ContactState::Up) {
            if (it == id_to_slot_.end()) {
                continue;  // Ignore spurious Up for an untracked/dropped contact
            }
            const int32_t slot = it->second;
            out.push_back(make_event(ev::kAbs, ev::kAbsMtSlot, slot));
            out.push_back(make_event(ev::kAbs, ev::kAbsMtTrackingId, -1));
            slot_in_use_[static_cast<size_t>(slot)] = false;
            id_to_slot_.erase(it);
            continue;
        }

        // Down or Move
        bool is_new = (it == id_to_slot_.end());
        int32_t slot = -1;
        if (is_new) {
            slot = acquire_slot(c.id);
            if (slot < 0) {
                continue;  // Slot exhaustion: safely drop excess contact
            }
            // BTN_TOUCH 1 must precede the first contact in a touch series.
            if (!had_contacts_before && !btn_touch_down_emitted) {
                out.push_back(make_event(ev::kKey, ev::kBtnTouch, 1));
                btn_touch_down_emitted = true;
            }
        } else {
            slot = it->second;
        }

        const auto [cx, cy] = calibration_.apply(c.x, c.y);
        const int32_t px = scale_axis(cx, spec_.x);
        const int32_t py = scale_axis(cy, spec_.y);

        out.push_back(make_event(ev::kAbs, ev::kAbsMtSlot, slot));
        if (is_new) {
            out.push_back(make_event(ev::kAbs, ev::kAbsMtTrackingId, next_tracking_id()));
        }
        out.push_back(make_event(ev::kAbs, ev::kAbsMtPositionX, px));
        out.push_back(make_event(ev::kAbs, ev::kAbsMtPositionY, py));
    }

    if (out.empty()) {
        return out;
    }

    if ((had_contacts_before || btn_touch_down_emitted) && id_to_slot_.empty()) {
        out.push_back(make_event(ev::kKey, ev::kBtnTouch, 0));
    }

    out.push_back(make_syn_report());
    return out;
}

std::vector<VirtioInputEvent> MtEncoder::release_all() {
    std::vector<VirtioInputEvent> out;
    if (id_to_slot_.empty()) {
        return out;
    }

    // Release in deterministic ascending slot order.
    for (size_t i = 0; i < slot_in_use_.size(); ++i) {
        if (slot_in_use_[i]) {
            out.push_back(make_event(ev::kAbs, ev::kAbsMtSlot, static_cast<int32_t>(i)));
            out.push_back(make_event(ev::kAbs, ev::kAbsMtTrackingId, -1));
            slot_in_use_[i] = false;
        }
    }
    id_to_slot_.clear();
    out.push_back(make_event(ev::kKey, ev::kBtnTouch, 0));
    out.push_back(make_syn_report());
    return out;
}

}  // namespace cf_input
