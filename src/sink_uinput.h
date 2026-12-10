// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Linux /dev/uinput virtual multitouch touchscreen sink for local evtest verification
// (and generic VMMs such as QEMU input-linux).

#pragma once

#include "touch_model.h"

#include <string>

namespace cf_input {

class UinputTouchSink : public TouchSink {
public:
    explicit UinputTouchSink(std::string device_name = "cf-input-bridge Virtual Touchscreen");
    ~UinputTouchSink() override;

    bool configure(const TouchscreenSpec& spec) override;
    bool write(const std::vector<VirtioInputEvent>& frame) override;
    std::string description() const override;

    void close();

private:
    std::string device_name_;
    int fd_ = -1;
};

}  // namespace cf_input
