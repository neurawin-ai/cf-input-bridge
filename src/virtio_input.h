// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Wire-compatible Cuttlefish virtio-input event format matching
// AOSP Cuttlefish cf_vhost_user_input (vio_input.rs / event_buffer.cpp).

#pragma once

#include <cstdint>
#include <cstring>

namespace cf_input {

// Linux input event type constants (defined locally so core builds on macOS/Windows too).
namespace ev {
constexpr uint16_t kSyn = 0x00;
constexpr uint16_t kKey = 0x01;
constexpr uint16_t kAbs = 0x03;

constexpr uint16_t kSynReport  = 0x00;
constexpr uint16_t kSynDropped = 0x03;

constexpr uint16_t kBtnTouch = 0x14a;  // 330

constexpr uint16_t kAbsX            = 0x00;  // 0
constexpr uint16_t kAbsY            = 0x01;  // 1
constexpr uint16_t kAbsMtSlot       = 0x2f;  // 47
constexpr uint16_t kAbsMtPositionX  = 0x35;  // 53
constexpr uint16_t kAbsMtPositionY  = 0x36;  // 54
constexpr uint16_t kAbsMtTrackingId = 0x39;  // 57
}  // namespace ev

// Exact 8-byte little-endian virtio_input_event struct read by cf_vhost_user_input.
#pragma pack(push, 1)
struct VirtioInputEvent {
    uint16_t type;
    uint16_t code;
    int32_t  value;
};
#pragma pack(pop)

static_assert(sizeof(VirtioInputEvent) == 8, "VirtioInputEvent must be 8 bytes");

inline VirtioInputEvent make_event(uint16_t type, uint16_t code, int32_t value) {
    return VirtioInputEvent{type, code, value};
}

inline VirtioInputEvent make_syn_report() {
    return VirtioInputEvent{ev::kSyn, ev::kSynReport, 0};
}

inline bool is_syn_report(const VirtioInputEvent& e) {
    return e.type == ev::kSyn && e.code == ev::kSynReport;
}

inline bool operator==(const VirtioInputEvent& a, const VirtioInputEvent& b) {
    return a.type == b.type && a.code == b.code && a.value == b.value;
}

inline bool operator!=(const VirtioInputEvent& a, const VirtioInputEvent& b) {
    return !(a == b);
}

// Explicit little-endian serialization helpers (host-endian independent).
inline void encode_event_le(const VirtioInputEvent& e, uint8_t out[8]) {
    const uint32_t v = static_cast<uint32_t>(e.value);
    out[0] = static_cast<uint8_t>(e.type & 0xffu);
    out[1] = static_cast<uint8_t>((e.type >> 8) & 0xffu);
    out[2] = static_cast<uint8_t>(e.code & 0xffu);
    out[3] = static_cast<uint8_t>((e.code >> 8) & 0xffu);
    out[4] = static_cast<uint8_t>(v & 0xffu);
    out[5] = static_cast<uint8_t>((v >> 8) & 0xffu);
    out[6] = static_cast<uint8_t>((v >> 8 >> 8) & 0xffu);
    out[7] = static_cast<uint8_t>((v >> 24) & 0xffu);
}

inline VirtioInputEvent decode_event_le(const uint8_t in[8]) {
    const uint16_t type = static_cast<uint16_t>(in[0]) | (static_cast<uint16_t>(in[1]) << 8);
    const uint16_t code = static_cast<uint16_t>(in[2]) | (static_cast<uint16_t>(in[3]) << 8);
    const uint32_t v = static_cast<uint32_t>(in[4]) |
                       (static_cast<uint32_t>(in[5]) << 8) |
                       (static_cast<uint32_t>(in[6]) << 16) |
                       (static_cast<uint32_t>(in[7]) << 24);
    return VirtioInputEvent{type, code, static_cast<int32_t>(v)};
}

}  // namespace cf_input
