// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0

#include "sink_cf_stream.h"

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iostream>

namespace cf_input {

namespace {

bool ensure_parent_dir(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) {
        return true;
    }
    const std::string dir = path.substr(0, slash);
    size_t pos = 1;
    while (pos <= dir.size()) {
        size_t next = dir.find('/', pos);
        const std::string sub = (next == std::string::npos) ? dir : dir.substr(0, next);
        if (!sub.empty()) {
            if (mkdir(sub.c_str(), 0755) < 0 && errno != EEXIST) {
                return false;
            }
        }
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    return true;
}

bool set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

}  // namespace

CfStreamSink::CfStreamSink(std::string socket_path,
                           SpecCallback on_spec,
                           DisconnectCallback on_disconnect)
    : socket_path_(std::move(socket_path)),
      on_spec_(std::move(on_spec)),
      on_disconnect_(std::move(on_disconnect)) {}

CfStreamSink::~CfStreamSink() {
    close();
}

bool CfStreamSink::listen() {
    close();

    if (!ensure_parent_dir(socket_path_)) {
        std::cerr << "[cf-stream] failed creating parent directory for " << socket_path_
                  << ": " << std::strerror(errno) << "\n";
        return false;
    }

    ::unlink(socket_path_.c_str());

    listen_fd_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (listen_fd_ < 0) {
        std::cerr << "[cf-stream] socket() failed: " << std::strerror(errno) << "\n";
        return false;
    }
    (void)fcntl(listen_fd_, F_SETFD, FD_CLOEXEC);
    (void)set_nonblocking(listen_fd_);

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (socket_path_.size() >= sizeof(addr.sun_path)) {
        std::cerr << "[cf-stream] socket path too long: " << socket_path_ << "\n";
        close();
        return false;
    }
    std::strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);

    if (::bind(listen_fd_, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "[cf-stream] bind(" << socket_path_ << ") failed: "
                  << std::strerror(errno) << "\n";
        close();
        return false;
    }
    (void)::chmod(socket_path_.c_str(), 0666);

    if (::listen(listen_fd_, 4) < 0) {
        std::cerr << "[cf-stream] listen() failed: " << std::strerror(errno) << "\n";
        close();
        return false;
    }

    std::cerr << "[cf-stream] listening on " << socket_path_ << "\n";
    return true;
}

void CfStreamSink::close() {
    drop_client();
    if (listen_fd_ >= 0) {
        ::close(listen_fd_);
        listen_fd_ = -1;
        ::unlink(socket_path_.c_str());
    }
}

void CfStreamSink::accept_client() {
    while (true) {
        int fd = ::accept(listen_fd_, nullptr, nullptr);
        if (fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            if (errno == EINTR) continue;
            std::cerr << "[cf-stream] accept() error: " << std::strerror(errno) << "\n";
            return;
        }
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
        (void)set_nonblocking(fd);
#ifdef SO_NOSIGPIPE
        int one = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif

        if (client_fd_ >= 0) {
            std::cerr << "[cf-stream] replacing existing relay client\n";
            drop_client();
        }

        client_fd_ = fd;
        hello_received_ = false;
        hello_buf_.clear();
        std::cerr << "[cf-stream] relay connected\n";
    }
}

void CfStreamSink::handle_client_readable() {
    if (client_fd_ < 0) return;

    char buf[512];
    while (true) {
        const ssize_t n = ::read(client_fd_, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            if (errno == EINTR) continue;
            drop_client();
            return;
        }
        if (n == 0) {
            std::cerr << "[cf-stream] relay disconnected\n";
            drop_client();
            return;
        }

        if (!hello_received_) {
            hello_buf_.append(buf, static_cast<size_t>(n));
            const size_t nl = hello_buf_.find('\n');
            if (nl != std::string::npos) {
                const std::string line = hello_buf_.substr(0, nl);
                hello_buf_.clear();
                hello_received_ = true;

                AttachHello hello;
                std::string err;
                if (parse_attach_hello(line, hello, &err)) {
                    std::cerr << "[cf-stream] hello: kind=" << hello.kind
                              << " index=" << hello.index
                              << " config=" << hello.device_config << "\n";
                    TouchscreenSpec parsed;
                    if (parse_touchscreen_spec_file(hello.device_config, parsed, &err)) {
                        spec_ = parsed;
                        std::cerr << "[cf-stream] configured guest axes: "
                                  << spec_.x.min << ".." << spec_.x.max << " x "
                                  << spec_.y.min << ".." << spec_.y.max
                                  << " (max_slot=" << spec_.max_slot << ")\n";
                        if (on_spec_) {
                            on_spec_(spec_);
                        }
                    } else {
                        std::cerr << "[cf-stream] warning: could not parse spec ("
                                  << err << "); keeping current axes\n";
                    }
                } else {
                    std::cerr << "[cf-stream] warning: invalid hello (" << err << ")\n";
                }
            } else if (hello_buf_.size() > 4096) {
                std::cerr << "[cf-stream] hello line too long; dropping client\n";
                drop_client();
                return;
            }
        }
    }
}

void CfStreamSink::drop_client() {
    if (client_fd_ >= 0) {
        ::close(client_fd_);
        client_fd_ = -1;
        hello_received_ = false;
        hello_buf_.clear();
        if (on_disconnect_) {
            on_disconnect_();
        }
    }
}

bool CfStreamSink::configure(const TouchscreenSpec& spec) {
    spec_ = spec;
    return true;
}

bool CfStreamSink::write(const std::vector<VirtioInputEvent>& frame) {
    if (client_fd_ < 0 || frame.empty()) {
        return true;  // No relay attached yet; silently drop until relay connects
    }

    std::vector<uint8_t> wire(frame.size() * sizeof(VirtioInputEvent));
    for (size_t i = 0; i < frame.size(); ++i) {
        encode_event_le(frame[i], wire.data() + i * sizeof(VirtioInputEvent));
    }

    size_t sent = 0;
    while (sent < wire.size()) {
#ifdef MSG_NOSIGNAL
        const ssize_t n = ::send(client_fd_, wire.data() + sent, wire.size() - sent, MSG_NOSIGNAL);
#else
        const ssize_t n = ::send(client_fd_, wire.data() + sent, wire.size() - sent, 0);
#endif
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // Socket buffer full — drop client so relay cleanly lifts all contacts & reconnects
                std::cerr << "[cf-stream] relay backpressured; dropping client\n";
                drop_client();
                return false;
            }
            std::cerr << "[cf-stream] send error: " << std::strerror(errno) << "\n";
            drop_client();
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

std::string CfStreamSink::description() const {
    return "cf-stream:" + socket_path_;
}

}  // namespace cf_input
