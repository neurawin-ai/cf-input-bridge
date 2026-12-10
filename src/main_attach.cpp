// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// cf-input-attach: lightweight relay exec'd by the cf_vhost_user_input wrapper hook.
//
// Keeps the exact PID expected by run_cvd (parent execv's cf_vhost_user_input.real),
// owns the device's stdin/stdout across bridge restarts, reconnects to cf-input-bridge
// with a JSON spec hello, forwards whole SYN_REPORT-terminated frames only, and quietly
// drains the original webRTC stdin fd so webRTC never blocks or hits EPIPE.

#include "frame_relay.h"
#include "spec_parser.h"
#include "virtio_input.h"

#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool write_all(int fd, const void* data, size_t len) {
    const auto* ptr = static_cast<const uint8_t*>(data);
    size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::write(fd, ptr + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool send_frame_to_device(int dev_fd, const std::vector<cf_input::VirtioInputEvent>& frame) {
    if (frame.empty()) return true;
    std::vector<uint8_t> wire(frame.size() * sizeof(cf_input::VirtioInputEvent));
    for (size_t i = 0; i < frame.size(); ++i) {
        cf_input::encode_event_le(frame[i], wire.data() + i * sizeof(cf_input::VirtioInputEvent));
    }
    return write_all(dev_fd, wire.data(), wire.size());
}

int connect_bridge(const std::string& sock_path, const std::string& hello_msg) {
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return -1;
    }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return -1;
    }

    if (!write_all(fd, hello_msg.data(), hello_msg.size())) {
        ::close(fd);
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    return fd;
}

int run_relay(int relay_end,
              int webrtc_in,
              int webrtc_out,
              const std::string& bridge_sock,
              const std::string& device_config,
              int index) {
    ::signal(SIGPIPE, SIG_IGN);

    // Make webrtc_in nonblocking so draining never blocks the relay loop.
    if (webrtc_in >= 0) {
        int fl = fcntl(webrtc_in, F_GETFL, 0);
        if (fl >= 0) (void)fcntl(webrtc_in, F_SETFL, fl | O_NONBLOCK);
    }

    cf_input::AttachHello hello;
    hello.device_config = device_config;
    hello.kind = "touchscreen";
    hello.index = index;
    const std::string hello_msg = cf_input::format_attach_hello(hello);

    bool device_dead = false;
    cf_input::FrameRelayBuffer relay_buf(
        [&](const std::vector<cf_input::VirtioInputEvent>& frame) {
            if (!send_frame_to_device(relay_end, frame)) {
                device_dead = true;
            }
        });

    int bridge_fd = -1;
    auto last_connect_try = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    bool webrtc_in_open = (webrtc_in >= 0);

    while (!device_dead) {
        if (bridge_fd < 0) {
            const auto now = std::chrono::steady_clock::now();
            if (now - last_connect_try >= std::chrono::milliseconds(500)) {
                last_connect_try = now;
                bridge_fd = connect_bridge(bridge_sock, hello_msg);
                if (bridge_fd >= 0) {
                    std::cerr << "[cf-input-attach] connected to " << bridge_sock << "\n";
                }
            }
        }

        std::vector<struct pollfd> pfds;
        pfds.push_back(pollfd{relay_end, POLLIN, 0});
        const int bridge_idx = (bridge_fd >= 0) ? static_cast<int>(pfds.size()) : -1;
        if (bridge_idx >= 0) {
            pfds.push_back(pollfd{bridge_fd, POLLIN, 0});
        }
        const int webrtc_idx = webrtc_in_open ? static_cast<int>(pfds.size()) : -1;
        if (webrtc_idx >= 0) {
            pfds.push_back(pollfd{webrtc_in, POLLIN, 0});
        }

        const int timeout_ms = (bridge_fd < 0) ? 200 : 500;
        const int rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), timeout_ms);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (rc == 0) continue;

        // 1. Device stdout -> forward status feedback to webRTC stdout, detect device exit.
        if (pfds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            uint8_t buf[256];
            const ssize_t n = ::read(relay_end, buf, sizeof(buf));
            if (n <= 0) {
                break;  // cf_vhost_user_input.real exited
            }
            if (webrtc_out >= 0) {
                (void)write_all(webrtc_out, buf, static_cast<size_t>(n));
            }
        }

        // 2. Bridge socket -> whole-frame accumulator -> device stdin.
        if (bridge_idx >= 0 &&
            (pfds[static_cast<size_t>(bridge_idx)].revents & (POLLIN | POLLHUP | POLLERR))) {
            uint8_t buf[1024];
            while (true) {
                const ssize_t n = ::read(bridge_fd, buf, sizeof(buf));
                if (n > 0) {
                    relay_buf.feed_bytes(buf, static_cast<size_t>(n));
                } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                    break;
                } else if (n < 0 && errno == EINTR) {
                    continue;
                } else {
                    std::cerr << "[cf-input-attach] bridge disconnected; releasing contacts\n";
                    ::close(bridge_fd);
                    bridge_fd = -1;
                    relay_buf.on_disconnect();
                    break;
                }
            }
        }

        // 3. Original webRTC stdin -> drain quietly in v1 so webRTC never blocks/EPIPEs.
        if (webrtc_idx >= 0 &&
            (pfds[static_cast<size_t>(webrtc_idx)].revents & (POLLIN | POLLHUP | POLLERR))) {
            uint8_t drain[512];
            while (true) {
                const ssize_t n = ::read(webrtc_in, drain, sizeof(drain));
                if (n > 0) continue;
                if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
                if (n < 0 && errno == EINTR) continue;
                webrtc_in_open = false;
                break;
            }
        }
    }

    if (bridge_fd >= 0) ::close(bridge_fd);
    if (webrtc_in >= 0) ::close(webrtc_in);
    if (webrtc_out >= 0) ::close(webrtc_out);
    ::close(relay_end);
    return 0;
}

void print_usage(const char* prog) {
    std::cerr
        << "Usage: " << prog << " --real <path> --bridge <sock> --device-config <cfg> "
        << "[--index N] -- <real_argv...>\n";
}

}  // namespace

int main(int argc, char** argv) {
    std::string real_bin;
    std::string bridge_sock;
    std::string device_config;
    int index = 0;
    int sep = -1;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--") {
            sep = i;
            break;
        }
        auto need_val = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << name << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--real") {
            real_bin = need_val("--real");
        } else if (arg == "--bridge") {
            bridge_sock = need_val("--bridge");
        } else if (arg == "--device-config") {
            device_config = need_val("--device-config");
        } else if (arg == "--index") {
            index = std::stoi(need_val("--index"));
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 2;
        }
    }

    if (real_bin.empty() || bridge_sock.empty() || sep < 0) {
        print_usage(argv[0]);
        return 2;
    }

    // Save original webRTC stdin/stdout with FD_CLOEXEC so parent execv does not leak them.
    int webrtc_in = ::dup(STDIN_FILENO);
    int webrtc_out = ::dup(STDOUT_FILENO);
    if (webrtc_in >= 0) (void)fcntl(webrtc_in, F_SETFD, FD_CLOEXEC);
    if (webrtc_out >= 0) (void)fcntl(webrtc_out, F_SETFD, FD_CLOEXEC);

    int sv[2] = {-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) {
        std::cerr << "[cf-input-attach] socketpair() failed: " << std::strerror(errno) << "\n";
        return 1;
    }
    const int dev_end = sv[0];
    const int relay_end = sv[1];

    const pid_t pid = ::fork();
    if (pid < 0) {
        std::cerr << "[cf-input-attach] fork() failed: " << std::strerror(errno) << "\n";
        return 1;
    }

    if (pid == 0) {
        // Child: relay process. Clear FD_CLOEXEC isn't needed since we don't exec.
        ::close(dev_end);
        // Close inherited stdin/stdout (we hold duplicated webrtc_in/webrtc_out).
        ::close(STDIN_FILENO);
        ::close(STDOUT_FILENO);
        const int rc = run_relay(relay_end, webrtc_in, webrtc_out, bridge_sock, device_config, index);
        std::_Exit(rc);
    }

    // Parent: keep exact PID for run_cvd and execv cf_vhost_user_input.real.
    ::close(relay_end);
    if (::dup2(dev_end, STDIN_FILENO) < 0 || ::dup2(dev_end, STDOUT_FILENO) < 0) {
        std::cerr << "[cf-input-attach] dup2() failed: " << std::strerror(errno) << "\n";
        return 1;
    }
    ::close(dev_end);

    std::vector<char*> child_argv;
    child_argv.push_back(const_cast<char*>(real_bin.c_str()));
    for (int i = sep + 1; i < argc; ++i) {
        child_argv.push_back(argv[i]);
    }
    child_argv.push_back(nullptr);

    ::execv(real_bin.c_str(), child_argv.data());
    std::cerr << "[cf-input-attach] execv(" << real_bin << ") failed: "
              << std::strerror(errno) << "\n";
    return 127;
}
