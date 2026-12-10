// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "source_evdev.h"

#ifdef __linux__

#include <linux/input.h>
#include <sys/ioctl.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>

namespace cf_input {

namespace {

inline bool test_bit(const uint8_t* bits, size_t bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

bool is_direct_mt_touchscreen(int fd) {
    uint8_t prop_bits[(INPUT_PROP_MAX + 7) / 8] = {};
    if (ioctl(fd, EVIOCGPROP(sizeof(prop_bits)), prop_bits) < 0) {
        return false;
    }
    if (!test_bit(prop_bits, INPUT_PROP_DIRECT)) {
        return false;
    }

    uint8_t ev_bits[(EV_MAX + 7) / 8] = {};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0) {
        return false;
    }
    if (!test_bit(ev_bits, EV_ABS)) {
        return false;
    }

    uint8_t abs_bits[(ABS_MAX + 7) / 8] = {};
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) < 0) {
        return false;
    }
    return test_bit(abs_bits, ABS_MT_POSITION_X) &&
           test_bit(abs_bits, ABS_MT_POSITION_Y) &&
           test_bit(abs_bits, ABS_MT_TRACKING_ID);
}

std::string find_auto_touch_device() {
    DIR* dir = opendir("/dev/input");
    if (!dir) return {};

    std::vector<std::string> candidates;
    while (struct dirent* ent = readdir(dir)) {
        if (std::strncmp(ent->d_name, "event", 5) == 0) {
            candidates.emplace_back(std::string("/dev/input/") + ent->d_name);
        }
    }
    closedir(dir);

    std::sort(candidates.begin(), candidates.end());
    for (const auto& path : candidates) {
        int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        const bool match = is_direct_mt_touchscreen(fd);
        ::close(fd);
        if (match) return path;
    }
    return {};
}

uint64_t timeval_to_us(const struct timeval& tv) {
    return static_cast<uint64_t>(tv.tv_sec) * 1000000ULL +
           static_cast<uint64_t>(tv.tv_usec);
}

}  // namespace

EvdevTouchSource::EvdevTouchSource(std::string device_path, bool grab)
    : requested_path_(std::move(device_path)), grab_(grab) {}

EvdevTouchSource::~EvdevTouchSource() {
    close();
}

bool EvdevTouchSource::open() {
    close();

    if (requested_path_.empty() || requested_path_ == "auto") {
        resolved_path_ = find_auto_touch_device();
        if (resolved_path_.empty()) {
            std::cerr << "[evdev] no direct multitouch touchscreen found under /dev/input/event*\n";
            return false;
        }
    } else {
        resolved_path_ = requested_path_;
    }

    fd_ = ::open(resolved_path_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd_ < 0) {
        std::cerr << "[evdev] failed to open " << resolved_path_ << ": "
                  << std::strerror(errno) << "\n";
        return false;
    }

    char name_buf[256] = {};
    if (ioctl(fd_, EVIOCGNAME(sizeof(name_buf) - 1), name_buf) >= 0) {
        device_name_ = name_buf;
    } else {
        device_name_ = resolved_path_;
    }

    struct input_absinfo ai_x{}, ai_y{}, ai_slot{};
    if (ioctl(fd_, EVIOCGABS(ABS_MT_POSITION_X), &ai_x) < 0 ||
        ioctl(fd_, EVIOCGABS(ABS_MT_POSITION_Y), &ai_y) < 0) {
        std::cerr << "[evdev] device " << resolved_path_
                  << " lacks ABS_MT_POSITION_X/Y axes\n";
        close();
        return false;
    }
    abs_x_ = {ai_x.minimum, ai_x.maximum};
    abs_y_ = {ai_y.minimum, ai_y.maximum};
    if (!abs_x_.valid() || !abs_y_.valid()) {
        std::cerr << "[evdev] invalid axis range on " << resolved_path_ << "\n";
        close();
        return false;
    }

    int32_t num_slots = 10;
    if (ioctl(fd_, EVIOCGABS(ABS_MT_SLOT), &ai_slot) >= 0 && ai_slot.maximum >= 0) {
        num_slots = ai_slot.maximum + 1;
        current_slot_ = std::clamp(ai_slot.value, 0, ai_slot.maximum);
    } else {
        current_slot_ = 0;
    }
    slots_.assign(static_cast<size_t>(std::max<int32_t>(1, num_slots)), SlotState{});

    if (grab_) {
        if (ioctl(fd_, EVIOCGRAB, 1) < 0) {
            std::cerr << "[evdev] EVIOCGRAB failed on " << resolved_path_ << ": "
                      << std::strerror(errno) << "\n";
            close();
            return false;
        }
    }

    std::cerr << "[evdev] opened " << resolved_path_ << " (\"" << device_name_
              << "\") x=" << abs_x_.min << ".." << abs_x_.max
              << " y=" << abs_y_.min << ".." << abs_y_.max
              << " slots=" << slots_.size()
              << (grab_ ? " [EVIOCGRAB]" : " [no-grab]") << "\n";
    return true;
}

void EvdevTouchSource::close() {
    if (fd_ >= 0) {
        if (grab_) {
            (void)ioctl(fd_, EVIOCGRAB, 0);
        }
        ::close(fd_);
        fd_ = -1;
    }
    slots_.clear();
}

std::string EvdevTouchSource::description() const {
    return "evdev:" + (resolved_path_.empty() ? requested_path_ : resolved_path_);
}

float EvdevTouchSource::norm_x(int32_t raw) const {
    return std::clamp(
        static_cast<float>(raw - abs_x_.min) / static_cast<float>(abs_x_.span()),
        0.0f, 1.0f);
}

float EvdevTouchSource::norm_y(int32_t raw) const {
    return std::clamp(
        static_cast<float>(raw - abs_y_.min) / static_cast<float>(abs_y_.span()),
        0.0f, 1.0f);
}

bool EvdevTouchSource::resync_slots(std::vector<TouchFrame>& out, uint64_t t_us) {
    const size_t n = slots_.size();
    std::vector<int32_t> req_tid(n + 1, 0);
    std::vector<int32_t> req_x(n + 1, 0);
    std::vector<int32_t> req_y(n + 1, 0);
    req_tid[0] = ABS_MT_TRACKING_ID;
    req_x[0] = ABS_MT_POSITION_X;
    req_y[0] = ABS_MT_POSITION_Y;

    const size_t bytes = (n + 1) * sizeof(int32_t);
    if (ioctl(fd_, EVIOCGMTSLOTS(bytes), req_tid.data()) < 0 ||
        ioctl(fd_, EVIOCGMTSLOTS(bytes), req_x.data()) < 0 ||
        ioctl(fd_, EVIOCGMTSLOTS(bytes), req_y.data()) < 0) {
        return false;
    }

    struct input_absinfo ai_slot{};
    if (ioctl(fd_, EVIOCGABS(ABS_MT_SLOT), &ai_slot) >= 0) {
        current_slot_ = std::clamp<int32_t>(ai_slot.value, 0, static_cast<int32_t>(n - 1));
    }

    TouchFrame frame;
    frame.t_us = t_us;
    for (size_t i = 0; i < n; ++i) {
        SlotState& st = slots_[i];
        const int32_t tid = req_tid[i + 1];
        const int32_t x = req_x[i + 1];
        const int32_t y = req_y[i + 1];

        st.dirty = false;
        st.newly_down = false;
        st.newly_up = false;

        if (tid < 0) {
            if (st.active) {
                frame.contacts.push_back(Contact{st.contact_id, norm_x(st.x), norm_y(st.y), ContactState::Up});
                st.active = false;
                st.tracking_id = -1;
            }
        } else {
            if (!st.active || st.tracking_id != tid) {
                if (st.active) {
                    frame.contacts.push_back(Contact{st.contact_id, norm_x(st.x), norm_y(st.y), ContactState::Up});
                }
                st.active = true;
                st.tracking_id = tid;
                st.contact_id = next_contact_id_++;
                st.x = x;
                st.y = y;
                frame.contacts.push_back(Contact{st.contact_id, norm_x(x), norm_y(y), ContactState::Down});
            } else if (st.x != x || st.y != y) {
                st.x = x;
                st.y = y;
                frame.contacts.push_back(Contact{st.contact_id, norm_x(x), norm_y(y), ContactState::Move});
            }
        }
    }

    if (!frame.contacts.empty()) {
        out.push_back(std::move(frame));
    }
    return true;
}

void EvdevTouchSource::flush_frame(std::vector<TouchFrame>& out, uint64_t t_us) {
    TouchFrame frame;
    frame.t_us = t_us;

    for (SlotState& st : slots_) {
        if (!st.dirty) continue;
        if (st.newly_up) {
            frame.contacts.push_back(
                Contact{st.contact_id, norm_x(st.x), norm_y(st.y), ContactState::Up});
            st.active = false;
            st.tracking_id = -1;
        } else if (st.newly_down) {
            frame.contacts.push_back(
                Contact{st.contact_id, norm_x(st.x), norm_y(st.y), ContactState::Down});
        } else if (st.active) {
            frame.contacts.push_back(
                Contact{st.contact_id, norm_x(st.x), norm_y(st.y), ContactState::Move});
        }
        st.dirty = false;
        st.newly_down = false;
        st.newly_up = false;
    }

    if (!frame.contacts.empty()) {
        out.push_back(std::move(frame));
    }
}

bool EvdevTouchSource::read(std::vector<TouchFrame>& out) {
    if (fd_ < 0) return false;

    struct input_event events[64];
    while (true) {
        const ssize_t nbytes = ::read(fd_, events, sizeof(events));
        if (nbytes < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return true;
            }
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "[evdev] read error on " << resolved_path_ << ": "
                      << std::strerror(errno) << "\n";
            return false;
        }
        if (nbytes == 0) {
            return false;
        }

        const size_t count = static_cast<size_t>(nbytes) / sizeof(struct input_event);
        for (size_t i = 0; i < count; ++i) {
            const struct input_event& e = events[i];
            if (e.type == EV_SYN) {
                if (e.code == SYN_DROPPED) {
                    need_resync_ = true;
                    continue;
                }
                if (e.code == SYN_REPORT) {
                    const uint64_t t_us = timeval_to_us(e.time);
                    if (need_resync_) {
                        need_resync_ = false;
                        resync_slots(out, t_us);
                    } else {
                        flush_frame(out, t_us);
                    }
                }
                continue;
            }

            if (need_resync_) {
                continue;  // Wait for SYN_REPORT after SYN_DROPPED
            }

            if (e.type != EV_ABS) {
                continue;
            }

            if (e.code == ABS_MT_SLOT) {
                if (e.value >= 0 && static_cast<size_t>(e.value) < slots_.size()) {
                    current_slot_ = e.value;
                }
                continue;
            }

            if (current_slot_ < 0 || static_cast<size_t>(current_slot_) >= slots_.size()) {
                continue;
            }
            SlotState& st = slots_[static_cast<size_t>(current_slot_)];

            if (e.code == ABS_MT_TRACKING_ID) {
                if (e.value >= 0) {
                    st.tracking_id = e.value;
                    st.active = true;
                    st.contact_id = next_contact_id_++;
                    st.newly_down = true;
                    st.newly_up = false;
                    st.dirty = true;
                } else if (st.active) {
                    st.newly_up = true;
                    st.newly_down = false;
                    st.dirty = true;
                }
            } else if (e.code == ABS_MT_POSITION_X) {
                st.x = e.value;
                if (st.active) st.dirty = true;
            } else if (e.code == ABS_MT_POSITION_Y) {
                st.y = e.value;
                if (st.active) st.dirty = true;
            }
        }
    }
}

}  // namespace cf_input

#endif  // __linux__
