// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "mt_encoder.h"
#include "test_harness.h"

#include <limits>
#include <vector>

using namespace cf_input;

namespace {

TouchscreenSpec make_spec(int32_t w = 1920, int32_t h = 720, int32_t max_slot = 9) {
    TouchscreenSpec s;
    s.x = {0, w};
    s.y = {0, h};
    s.max_slot = max_slot;
    return s;
}

void expect_events_eq(const std::vector<VirtioInputEvent>& got,
                      const std::vector<VirtioInputEvent>& want) {
    CF_EXPECT_EQ(got.size(), want.size());
    const size_t n = std::min(got.size(), want.size());
    for (size_t i = 0; i < n; ++i) {
        CF_EXPECT_EQ(got[i].type, want[i].type);
        CF_EXPECT_EQ(got[i].code, want[i].code);
        CF_EXPECT_EQ(got[i].value, want[i].value);
    }
}

}  // namespace

CF_TEST(mt_encoder_tap_and_drag) {
    MtEncoder enc(make_spec(1920, 720, 9));

    // Tap down at center
    TouchFrame down;
    down.contacts.push_back(Contact{100, 0.5f, 0.5f, ContactState::Down});
    auto ev_down = enc.encode(down);
    expect_events_eq(ev_down, {
        make_event(ev::kKey, ev::kBtnTouch, 1),
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, 1),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 960),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 360),
        make_syn_report(),
    });
    CF_EXPECT_EQ(enc.active_contact_count(), 1u);

    // Drag to bottom-right corner
    TouchFrame move;
    move.contacts.push_back(Contact{100, 1.0f, 1.0f, ContactState::Move});
    auto ev_move = enc.encode(move);
    expect_events_eq(ev_move, {
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 1920),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 720),
        make_syn_report(),
    });

    // Lift
    TouchFrame up;
    up.contacts.push_back(Contact{100, 1.0f, 1.0f, ContactState::Up});
    auto ev_up = enc.encode(up);
    expect_events_eq(ev_up, {
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, -1),
        make_event(ev::kKey, ev::kBtnTouch, 0),
        make_syn_report(),
    });
    CF_EXPECT_EQ(enc.active_contact_count(), 0u);
}

CF_TEST(mt_encoder_two_finger_pinch_and_out_of_order_lift) {
    MtEncoder enc(make_spec(1000, 500, 9));

    // Finger A down
    TouchFrame f1;
    f1.contacts.push_back(Contact{10, 0.2f, 0.5f, ContactState::Down});
    auto e1 = enc.encode(f1);
    expect_events_eq(e1, {
        make_event(ev::kKey, ev::kBtnTouch, 1),
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, 1),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 200),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 250),
        make_syn_report(),
    });

    // Finger B down while A moves (must NOT re-emit BTN_TOUCH 1)
    TouchFrame f2;
    f2.contacts.push_back(Contact{10, 0.3f, 0.5f, ContactState::Move});
    f2.contacts.push_back(Contact{20, 0.8f, 0.5f, ContactState::Down});
    auto e2 = enc.encode(f2);
    expect_events_eq(e2, {
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 300),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 250),
        make_event(ev::kAbs, ev::kAbsMtSlot, 1),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, 2),
        make_event(ev::kAbs, ev::kAbsMtPositionX, 800),
        make_event(ev::kAbs, ev::kAbsMtPositionY, 250),
        make_syn_report(),
    });
    CF_EXPECT_EQ(enc.active_contact_count(), 2u);

    // Out-of-order lift: Finger A lifts first; BTN_TOUCH must stay down!
    TouchFrame f3;
    f3.contacts.push_back(Contact{10, 0.3f, 0.5f, ContactState::Up});
    auto e3 = enc.encode(f3);
    expect_events_eq(e3, {
        make_event(ev::kAbs, ev::kAbsMtSlot, 0),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, -1),
        make_syn_report(),
    });
    CF_EXPECT_EQ(enc.active_contact_count(), 1u);

    // Finger B lifts last; BTN_TOUCH 0 emitted now.
    TouchFrame f4;
    f4.contacts.push_back(Contact{20, 0.8f, 0.5f, ContactState::Up});
    auto e4 = enc.encode(f4);
    expect_events_eq(e4, {
        make_event(ev::kAbs, ev::kAbsMtSlot, 1),
        make_event(ev::kAbs, ev::kAbsMtTrackingId, -1),
        make_event(ev::kKey, ev::kBtnTouch, 0),
        make_syn_report(),
    });
    CF_EXPECT_EQ(enc.active_contact_count(), 0u);
}

CF_TEST(mt_encoder_slot_exhaustion_drops_11th_finger) {
    // max_slot = 9 => 10 slots (0..9)
    MtEncoder enc(make_spec(1920, 720, 9));
    CF_EXPECT_EQ(enc.max_slots(), 10);

    TouchFrame f;
    for (uint32_t i = 0; i < 11; ++i) {
        f.contacts.push_back(Contact{i + 1, 0.1f, 0.1f, ContactState::Down});
    }
    auto ev = enc.encode(f);
    CF_EXPECT_EQ(enc.active_contact_count(), 10u);
    // 1 BTN_TOUCH + 10 * 4 per-contact events + 1 SYN_REPORT = 42 events
    CF_EXPECT_EQ(ev.size(), 42u);

    // Lifting the dropped 11th finger emits nothing.
    TouchFrame up11;
    up11.contacts.push_back(Contact{11, 0.1f, 0.1f, ContactState::Up});
    CF_EXPECT_TRUE(enc.encode(up11).empty());
    CF_EXPECT_EQ(enc.active_contact_count(), 10u);

    // release_all frees all 10 slots cleanly.
    auto rel = enc.release_all();
    CF_EXPECT_EQ(enc.active_contact_count(), 0u);
    CF_EXPECT_EQ(rel.size(), 10u * 2u + 2u);
    CF_EXPECT_TRUE(is_syn_report(rel.back()));
}

CF_TEST(mt_encoder_tracking_id_wrap) {
    MtEncoder enc(make_spec(100, 100, 5));
    enc.set_next_tracking_id_for_test(std::numeric_limits<int32_t>::max());

    TouchFrame f1;
    f1.contacts.push_back(Contact{1, 0.0f, 0.0f, ContactState::Down});
    auto e1 = enc.encode(f1);
    CF_EXPECT_EQ(e1[2].code, ev::kAbsMtTrackingId);
    CF_EXPECT_EQ(e1[2].value, std::numeric_limits<int32_t>::max());

    TouchFrame f2;
    f2.contacts.push_back(Contact{2, 0.5f, 0.5f, ContactState::Down});
    auto e2 = enc.encode(f2);
    CF_EXPECT_EQ(e2[1].code, ev::kAbsMtTrackingId);
    CF_EXPECT_EQ(e2[1].value, 1);  // Wrapped cleanly to 1 (never negative / 0)
}
