// Copyright 2026 NeuraWin Tech AB
// Licensed under the Apache License, Version 2.0
//
// Cuttlefish virtio-input stream sink: Unix SOCK_STREAM server accepting cf-input-attach,
// parsing its JSON hello + touchscreen_spec_N, and streaming 8-byte virtio_input_event frames.

#pragma once

#include "spec_parser.h"
#include "touch_model.h"

#include <functional>
#include <string>
#include <vector>

namespace cf_input {

class CfStreamSink : public TouchSink {
public:
    using SpecCallback = std::function<void(const TouchscreenSpec&)>;
    using DisconnectCallback = std::function<void()>;

    explicit CfStreamSink(std::string socket_path,
                          SpecCallback on_spec = {},
                          DisconnectCallback on_disconnect = {});
    ~CfStreamSink() override;

    bool listen();
    void close();

    int listen_fd() const { return listen_fd_; }
    int client_fd() const { return client_fd_; }
    bool has_client() const { return client_fd_ >= 0; }

    // Called by the event loop when listen_fd() is readable.
    void accept_client();
    // Called by the event loop when client_fd() is readable (hello or disconnect).
    void handle_client_readable();

    bool configure(const TouchscreenSpec& spec) override;
    bool write(const std::vector<VirtioInputEvent>& frame) override;
    std::string description() const override;

    const std::string& socket_path() const { return socket_path_; }

private:
    void drop_client();

    std::string socket_path_;
    SpecCallback on_spec_;
    DisconnectCallback on_disconnect_;

    int listen_fd_ = -1;
    int client_fd_ = -1;
    bool hello_received_ = false;
    std::string hello_buf_;
    TouchscreenSpec spec_;
};

}  // namespace cf_input
