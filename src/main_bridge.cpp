// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// cf-input-bridge: standalone host daemon bridging physical multitouch sources
// (Linux evdev) into Cuttlefish virtio-input streams (or Linux uinput for testing).

#include "calibration.h"
#include "mt_encoder.h"
#include "sink_cf_stream.h"
#ifdef __linux__
#include "sink_uinput.h"
#include "source_evdev.h"
#endif
#include "spec_parser.h"
#include "touch_model.h"

#include <poll.h>
#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

std::atomic<bool> g_stop{false};

void handle_signal(int) {
    g_stop.store(true, std::memory_order_relaxed);
}

std::string default_bridge_dir() {
    if (const char* env = std::getenv("CF_INPUT_BRIDGE_DIR"); env && *env) {
        return env;
    }
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && *xdg) {
        return std::string(xdg) + "/cf-input-bridge";
    }
    return "/tmp/cf-input-bridge-" + std::to_string(static_cast<unsigned long>(::getuid()));
}

void print_usage(const char* prog) {
    std::cerr
        << "Usage: " << prog << " [options]\n"
        << "  --source evdev:<path|auto>     Touch input source (default: evdev:auto)\n"
        << "  --no-grab                      Do not EVIOCGRAB the evdev device\n"
        << "  --sink cf-stream[:index=N]     Output sink (default: cf-stream:index=0)\n"
        << "  --sink cf-stream:<sock_path>   Output sink at explicit Unix socket path\n"
        << "  --sink uinput                  Virtual /dev/uinput touchscreen (Linux test harness)\n"
        << "  --spec <touchscreen_spec_N>    Initial guest touchscreen spec JSON (optional)\n"
        << "  --width <px> --height <px>     Fallback guest size before hello (default: 1920x720)\n"
        << "  --calibration \"a b c d e f\"    3x3 affine calibration matrix\n"
        << "  --verbose                      Log emitted touch frames\n"
        << "  --help                         Show this help\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string source_arg = "evdev:auto";
    std::string sink_arg = "cf-stream:index=0";
    std::string spec_path;
    std::string cal_arg;
    bool grab = true;
    bool verbose = false;
    int32_t fallback_w = 1920;
    int32_t fallback_h = 720;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto need_val = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << name << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--source") {
            source_arg = need_val("--source");
        } else if (arg == "--no-grab") {
            grab = false;
        } else if (arg == "--sink") {
            sink_arg = need_val("--sink");
        } else if (arg == "--spec") {
            spec_path = need_val("--spec");
        } else if (arg == "--width") {
            fallback_w = std::stoi(need_val("--width"));
        } else if (arg == "--height") {
            fallback_h = std::stoi(need_val("--height"));
        } else if (arg == "--calibration") {
            cal_arg = need_val("--calibration");
        } else if (arg == "--verbose") {
            verbose = true;
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    ::signal(SIGPIPE, SIG_IGN);
    ::signal(SIGINT, handle_signal);
    ::signal(SIGTERM, handle_signal);

    cf_input::CalibrationMatrix cal = cf_input::CalibrationMatrix::identity();
    if (!cal_arg.empty()) {
        std::string err;
        if (!cf_input::parse_calibration(cal_arg, cal, &err)) {
            std::cerr << "Invalid --calibration: " << err << "\n";
            return 2;
        }
    }

    cf_input::TouchscreenSpec spec;
    spec.x = {0, fallback_w};
    spec.y = {0, fallback_h};
    spec.max_slot = 10;
    if (!spec_path.empty()) {
        std::string err;
        if (!cf_input::parse_touchscreen_spec_file(spec_path, spec, &err)) {
            std::cerr << "Failed to parse --spec: " << err << "\n";
            return 2;
        }
    }

    // Build source
    std::unique_ptr<cf_input::TouchSource> source;
#ifdef __linux__
    if (source_arg == "auto" || source_arg == "evdev" || source_arg == "evdev:auto") {
        source = std::make_unique<cf_input::EvdevTouchSource>("auto", grab);
    } else if (source_arg.rfind("evdev:", 0) == 0) {
        source = std::make_unique<cf_input::EvdevTouchSource>(source_arg.substr(6), grab);
    } else {
        std::cerr << "Unsupported --source: " << source_arg << "\n";
        return 2;
    }
#else
    (void)grab;
    std::cerr << "cf-input-bridge runtime source '" << source_arg
              << "' requires Linux evdev (build & run cf-input-tests on macOS).\n";
    return 1;
#endif

    if (!source->open()) {
        return 1;
    }

    cf_input::MtEncoder encoder(spec, cal);

    // Build sink
    std::unique_ptr<cf_input::CfStreamSink> cf_sink;
    std::unique_ptr<cf_input::TouchSink> generic_sink;
    cf_input::TouchSink* sink = nullptr;

    if (sink_arg == "cf-stream" || sink_arg.rfind("cf-stream:", 0) == 0) {
        std::string sock_path;
        if (sink_arg == "cf-stream") {
            sock_path = default_bridge_dir() + "/touch_0.sock";
        } else {
            const std::string rest = sink_arg.substr(10);
            if (rest.rfind("index=", 0) == 0) {
                sock_path = default_bridge_dir() + "/touch_" + rest.substr(6) + ".sock";
            } else {
                sock_path = rest;
            }
        }
        cf_sink = std::make_unique<cf_input::CfStreamSink>(
            sock_path,
            [&](const cf_input::TouchscreenSpec& new_spec) {
                encoder.reconfigure(new_spec);
            },
            [&]() {
                (void)encoder.release_all();
            });
        if (!cf_sink->listen()) {
            return 1;
        }
        cf_sink->configure(spec);
        sink = cf_sink.get();
    } else if (sink_arg == "uinput") {
#ifdef __linux__
        auto u = std::make_unique<cf_input::UinputTouchSink>();
        if (!u->configure(spec)) {
            return 1;
        }
        sink = u.get();
        generic_sink = std::move(u);
#else
        std::cerr << "--sink uinput is only supported on Linux\n";
        return 2;
#endif
    } else {
        std::cerr << "Unsupported --sink: " << sink_arg << "\n";
        return 2;
    }

    std::cerr << "[bridge] running: " << source->description()
              << " -> " << sink->description() << "\n";

    std::vector<cf_input::TouchFrame> frames;
    while (!g_stop.load(std::memory_order_relaxed)) {
        std::vector<struct pollfd> pfds;
        pfds.push_back(pollfd{source->poll_fd(), POLLIN, 0});
        const int listen_idx = cf_sink ? static_cast<int>(pfds.size()) : -1;
        if (cf_sink) {
            pfds.push_back(pollfd{cf_sink->listen_fd(), POLLIN, 0});
        }
        const int client_idx = (cf_sink && cf_sink->has_client()) ? static_cast<int>(pfds.size()) : -1;
        if (client_idx >= 0) {
            pfds.push_back(pollfd{cf_sink->client_fd(), POLLIN, 0});
        }

        const int rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 250);
        if (rc < 0) {
            if (errno == EINTR) continue;
            std::cerr << "[bridge] poll() error: " << std::strerror(errno) << "\n";
            break;
        }
        if (rc == 0) continue;

        if (listen_idx >= 0 && (pfds[static_cast<size_t>(listen_idx)].revents & POLLIN)) {
            cf_sink->accept_client();
        }
        if (client_idx >= 0 &&
            (pfds[static_cast<size_t>(client_idx)].revents & (POLLIN | POLLHUP | POLLERR))) {
            cf_sink->handle_client_readable();
        }

        if (pfds[0].revents & (POLLERR | POLLHUP)) {
            std::cerr << "[bridge] input source disconnected\n";
            break;
        }
        if (pfds[0].revents & POLLIN) {
            frames.clear();
            if (!source->read(frames)) {
                break;
            }
            for (const auto& f : frames) {
                const auto events = encoder.encode(f);
                if (!events.empty()) {
                    if (verbose) {
                        std::cerr << "[bridge] frame contacts=" << f.contacts.size()
                                  << " events=" << events.size() << "\n";
                    }
                    sink->write(events);
                }
            }
        }
    }

    // Release any held fingers cleanly before shutdown.
    const auto lift = encoder.release_all();
    if (!lift.empty()) {
        sink->write(lift);
    }

    if (cf_sink) cf_sink->close();
    source->close();
    std::cerr << "[bridge] stopped cleanly\n";
    return 0;
}
