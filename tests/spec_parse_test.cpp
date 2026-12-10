// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "spec_parser.h"
#include "test_harness.h"

using namespace cf_input;

// Verbatim touchscreen_spec_0 captured from Raspberry Pi 5 Cuttlefish 1.57.15.
static const char* kRealPiSpec1920 = R"({
  "name": "Cuttlefish Vhost User Multitouch Touchscreen 0",
  "serial_name": "virtio-touchscreen-0",
  "properties": {
    "INPUT_PROP_DIRECT": 1
  },
  "events": [
    {
      "event_type": "EV_KEY",
      "event_type_code": 1,
      "supported_events": {
        "BTN_TOUCH": 330
      }
    },
    {
      "event_type": "EV_ABS",
      "event_type_code": 3,
      "supported_events": {
        "ABS_X": 0,
        "ABS_Y": 1,
        "ABS_MT_SLOT": 47,
        "ABS_MT_POSITION_X": 53,
        "ABS_MT_POSITION_Y": 54,
        "ABS_MT_TRACKING_ID": 57
      }
    }
  ],
  "axis_info": [
    {
      "axis": "ABS_X",
      "axis_code": 0,
      "min": 0,
      "max": 1920
    },
    {
      "axis": "ABS_Y",
      "axis_code": 1,
      "min": 0,
      "max": 720
    },
    {
      "axis": "ABS_MT_POSITION_X",
      "axis_code": 53,
      "min": 0,
      "max": 1920
    },
    {
      "axis": "ABS_MT_POSITION_Y",
      "axis_code": 54,
      "min": 0,
      "max": 720
    },
    {
      "axis": "ABS_MT_SLOT",
      "axis_code": 47,
      "min": 0,
      "max": 10
    },
    {
      "axis": "ABS_MT_TRACKING_ID",
      "axis_code": 57,
      "min": 0,
      "max": 10
    }
  ]
})";

CF_TEST(spec_parse_real_cuttlefish_json) {
    TouchscreenSpec spec;
    std::string err;
    CF_EXPECT_TRUE(parse_touchscreen_spec_json(kRealPiSpec1920, spec, &err));
    CF_EXPECT_EQ(spec.name, std::string("Cuttlefish Vhost User Multitouch Touchscreen 0"));
    CF_EXPECT_EQ(spec.x.min, 0);
    CF_EXPECT_EQ(spec.x.max, 1920);
    CF_EXPECT_EQ(spec.y.min, 0);
    CF_EXPECT_EQ(spec.y.max, 720);
    CF_EXPECT_EQ(spec.max_slot, 10);
    CF_EXPECT_EQ(spec.max_tracking_id, 10);
}

CF_TEST(spec_parse_hello_roundtrip) {
    AttachHello h;
    h.device_config = "/home/neura/cf-fenrir/cuttlefish/instances/cvd-1/internal/touchscreen_spec_0";
    h.kind = "touchscreen";
    h.index = 0;

    const std::string wire = format_attach_hello(h);
    CF_EXPECT_FALSE(wire.empty());
    CF_EXPECT_EQ(wire.back(), '\n');

    AttachHello parsed;
    std::string err;
    CF_EXPECT_TRUE(parse_attach_hello(wire.substr(0, wire.size() - 1), parsed, &err));
    CF_EXPECT_EQ(parsed.device_config, h.device_config);
    CF_EXPECT_EQ(parsed.kind, h.kind);
    CF_EXPECT_EQ(parsed.index, h.index);
}

CF_TEST(spec_parse_rejects_missing_axes) {
    TouchscreenSpec spec;
    std::string err;
    CF_EXPECT_FALSE(parse_touchscreen_spec_json("{\"name\":\"broken\"}", spec, &err));
    CF_EXPECT_FALSE(parse_touchscreen_spec_json("{\"axis_info\":[]}", spec, &err));
}
