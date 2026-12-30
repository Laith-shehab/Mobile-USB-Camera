// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Minimal TCP client. Every call is bounded by a timeout so that the
// receiver thread can always notice a stop request.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace muc {

class Socket {
public:
    Socket();
    ~Socket();
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    // Connects to a numeric IPv4 address: 127.0.0.1 for USB, the phone for Wi-Fi.
    bool connect_to(const std::string& host, std::uint16_t port, int timeout_ms);
    // >0 bytes read, 0 nothing arrived within the timeout, -1 closed or failed.
    int receive(std::uint8_t* out, std::size_t capacity, int timeout_ms);
    bool send_all(const std::uint8_t* data, std::size_t size, int timeout_ms);
    void close();

private:
    bool wait(bool for_write, int timeout_ms);
    std::intptr_t handle_ = -1;
};

} // namespace muc
