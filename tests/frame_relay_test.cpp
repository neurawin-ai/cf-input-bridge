// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "frame_relay.h"
#include "mt_encoder.h"
#include "test_harness.h"

#include <thread>
#include <vector>

using namespace cf_input;

namespace {

std::vector<uint8_t> serialize_events(const std::vector<VirtioInputEvent>& evs) {
    std::vector<uint8_t> out(evs.size() * sizeof(VirtioInputEvent));
    for (size_t i = 0; i < evs.size(); ++i) {
        encode_event_le(evs[i], out.data() + i * sizeof(VirtioInputEvent));
    }
    return out;
}

}  // namespace

CF_TEST(frame_relay_buffers_partial_bytes_and_emits_whole_frames) {
    std::vector<std::vector<VirtioInputEvent>> forwarded;
    FrameRelayBuffer relay([&](const std::vector<VirtioInputEvent>& f) {
        forwarded.push_back(f);
    });

    TouchscreenSpec spec;
    spec.x = {0, 1280};
    spec.y = {0, 480};
    spec.max_slot = 9;
    MtEncoder enc(spec);

    TouchFrame down;
    down.contacts.push_back(Contact{1, 0.5f, 0.5f, ContactState::Down});
    const auto frame_evs = enc.encode(down);
    const auto wire = serialize_events(frame_evs);

    // Feed 3 bytes at a time: nothing may be emitted until the final byte of SYN_REPORT arrives.
    for (size_t i = 0; i < wire.size(); i += 3) {
        const size_t chunk = std::min<size_t>(3, wire.size() - i);
        relay.feed_bytes(wire.data() + i, chunk);
        if (i + chunk < wire.size()) {
            CF_EXPECT_EQ(forwarded.size(), 0u);
        }
    }

    CF_EXPECT_EQ(forwarded.size(), 1u);
    CF_EXPECT_EQ(forwarded[0].size(), frame_evs.size());
    CF_EXPECT_TRUE(is_syn_report(forwarded[0].back()));
    CF_EXPECT_EQ(relay.pending_byte_count(), 0u);
    CF_EXPECT_EQ(relay.pending_event_count(), 0u);
    CF_EXPECT_EQ(relay.active_slot_count(), 1u);
}

CF_TEST(frame_relay_disconnect_discards_partial_and_lifts_active_slots) {
    std::vector<std::vector<VirtioInputEvent>> forwarded;
    FrameRelayBuffer relay([&](const std::vector<VirtioInputEvent>& f) {
        forwarded.push_back(f);
    });

    // Forward a complete 2-finger down frame
    const std::vector<VirtioInputEvent> two_down = {
        make_event(ev::kKey, ev::kBtnTouch, 1),
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, 1),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 100),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 200),
        make_event(ev::kAbs, ev::kAbsMtSlot, 2),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, 2),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 400),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 200),
        make_syn_report(),
    };
    const auto wire = serialize_events(two_down);
    relay.feed_bytes(wire.data(), wire.size());
    CF_EXPECT_EQ(forwarded.size(), 1u);
    CF_EXPECT_EQ(relay.active_slot_count(), 2u);

    // Feed a torn partial move frame (no SYN_REPORT) right before disconnect
    const std::vector<VirtioInputEvent> partial = {
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 150),
    };
    const auto partial_wire = serialize_events(partial);
    relay.feed_bytes(partial_wire.data(), partial_wire.size() - 3);
    CF_EXPECT_EQ(forwarded.size(), 1u);

    // Bridge disconnects: partial bytes discarded, synthetic lift-all emitted for slots 0 and 2!
    relay.on_disconnect();
    CF_EXPECT_EQ(relay.pending_byte_count(), 0u);
    CF_EXPECT_EQ(relay.pending_event_count(), 0u);
    CF_EXPECT_EQ(relay.active_slot_count(), 0u);
    CF_EXPECT_EQ(forwarded.size(), 2u);

    const auto& lift = forwarded[1];
    CF_EXPECT_EQ(lift.size(), 6u);
    CF_EXPECT_EQ(lift[0].code, ev::kAbsMtSlot);
    CF_EXPECT_EQ(lift[0].value, 0);
    CF_EXPECT_EQ(lift[1].code, ev::kAbsMtTrackingId);
    CF_EXPECT_EQ(lift[1].value, -1);
    CF_EXPECT_EQ(lift[2].code, ev::kAbsMtSlot);
    CF_EXPECT_EQ(lift[2].value, 2);
    CF_EXPECT_EQ(lift[3].code, ev::kAbsMtTrackingId);
    CF_EXPECT_EQ(lift[3].value, -1);
    CF_EXPECT_EQ(lift[4].code, ev::kBtnTouch);
    CF_EXPECT_EQ(lift[4].value, 0);
    CF_EXPECT_TRUE(is_syn_report(lift[5]));

    // Second disconnect while idle must emit nothing.
    relay.on_disconnect();
    CF_EXPECT_EQ(forwarded.size(), 2u);
}

CF_TEST(frame_relay_concurrent_producer_consumer_tsan) {
    // Exercise threaded frame handoff under ThreadSanitizer.
    std::vector<std::vector<VirtioInputEvent>> received;
    FrameRelayBuffer relay([&](const std::vector<VirtioInputEvent>& f) {
        received.push_back(f);
    });

    TouchscreenSpec spec;
    spec.x = {0, 1920};
    spec.y = {0, 720};
    spec.max_slot = 9;
    MtEncoder enc(spec);

    std::vector<uint8_t> stream;
    std::thread producer([&]() {
        for (int i = 0; i < 50; ++i) {
            TouchFrame f;
            f.contacts.push_back(Contact{
                1, static_cast<float>(i) / 50.0f, 0.5f,
                i == 0 ? ContactState::Down : (i == 49 ? ContactState::Up : ContactState::Move)});
            auto bytes = serialize_events(enc.encode(f));
            stream.insert(stream.end(), bytes.begin(), bytes.end());
        }
    });
    producer.join();

    relay.feed_bytes(stream.data(), stream.size());
    CF_EXPECT_EQ(received.size(), 50u);
    CF_EXPECT_EQ(relay.active_slot_count(), 0u);
}
