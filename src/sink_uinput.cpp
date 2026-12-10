// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "sink_uinput.h"

#ifdef __linux__

#include <linux/uinput.h>
#include <sys/ioctl.h>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

namespace cf_input {

namespace {

bool setup_abs(int fd, uint16_t code, int32_t min_v, int32_t max_v) {
    if (ioctl(fd, UI_SET_ABSBIT, code) < 0) return false;
    struct uinput_abs_setup abs_setup{};
    abs_setup.code = code;
    abs_setup.absinfo.minimum = min_v;
    abs_setup.absinfo.maximum = max_v;
    return ioctl(fd, UI_ABS_SETUP, &abs_setup) == 0;
}

}  // namespace

UinputTouchSink::UinputTouchSink(std::string device_name)
    : device_name_(std::move(device_name)) {}

UinputTouchSink::~UinputTouchSink() {
    close();
}

void UinputTouchSink::close() {
    if (fd_ >= 0) {
        (void)ioctl(fd_, UI_DEV_DESTROY);
        ::close(fd_);
        fd_ = -1;
    }
}

bool UinputTouchSink::configure(const TouchscreenSpec& spec) {
    close();

    fd_ = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        std::cerr << "[uinput] failed to open /dev/uinput: " << std::strerror(errno)
                  << " (check permissions / uinput module)\n";
        return false;
    }

    bool ok = true;
    ok = ok && ioctl(fd_, UI_SET_EVBIT, EV_KEY) == 0;
    ok = ok && ioctl(fd_, UI_SET_KEYBIT, BTN_TOUCH) == 0;
    ok = ok && ioctl(fd_, UI_SET_EVBIT, EV_ABS) == 0;
    ok = ok && ioctl(fd_, UI_SET_PROPBIT, INPUT_PROP_DIRECT) == 0;
    ok = ok && setup_abs(fd_, ABS_MT_SLOT, 0, spec.max_slot);
    ok = ok && setup_abs(fd_, ABS_MT_TRACKING_ID, 0, 65535);
    ok = ok && setup_abs(fd_, ABS_MT_POSITION_X, spec.x.min, spec.x.max);
    ok = ok && setup_abs(fd_, ABS_MT_POSITION_Y, spec.y.min, spec.y.max);
    ok = ok && setup_abs(fd_, ABS_X, spec.x.min, spec.x.max);
    ok = ok && setup_abs(fd_, ABS_Y, spec.y.min, spec.y.max);

    struct uinput_setup usetup{};
    usetup.id.bustype = BUS_VIRTUAL;
    usetup.id.vendor = 0x1af4;
    usetup.id.product = 0x1052;
    usetup.id.version = 1;
    std::strncpy(usetup.name, device_name_.c_str(), UINPUT_MAX_NAME_SIZE - 1);

    ok = ok && ioctl(fd_, UI_DEV_SETUP, &usetup) == 0;
    ok = ok && ioctl(fd_, UI_DEV_CREATE) == 0;

    if (!ok) {
        std::cerr << "[uinput] device setup failed: " << std::strerror(errno) << "\n";
        close();
        return false;
    }

    std::cerr << "[uinput] created \"" << device_name_ << "\" ("
              << spec.x.min << ".." << spec.x.max << " x "
              << spec.y.min << ".." << spec.y.max
              << ", slots=0.." << spec.max_slot << ")\n";
    return true;
}

bool UinputTouchSink::write(const std::vector<VirtioInputEvent>& frame) {
    if (fd_ < 0 || frame.empty()) return false;

    std::vector<struct input_event> out(frame.size());
    for (size_t i = 0; i < frame.size(); ++i) {
        out[i] = {};
        out[i].type = frame[i].type;
        out[i].code = frame[i].code;
        out[i].value = frame[i].value;
    }

    const size_t total = out.size() * sizeof(struct input_event);
    const ssize_t n = ::write(fd_, out.data(), total);
    if (n != static_cast<ssize_t>(total)) {
        std::cerr << "[uinput] short write (" << n << "/" << total << "): "
                  << std::strerror(errno) << "\n";
        return false;
    }
    return true;
}

std::string UinputTouchSink::description() const {
    return "uinput:" + device_name_;
}

}  // namespace cf_input

#endif  // __linux__
