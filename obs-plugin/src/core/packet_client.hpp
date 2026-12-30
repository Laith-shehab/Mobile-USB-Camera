// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Owns the connection to the forwarded phone port. One thread connects, reads
// framed packets, sends queued control messages and reconnects. The socket is
// touched only by that thread, so it needs no locking.
#pragma once

#include "packet_header.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace muc {

namespace protocol = mobile_usb_camera::protocol;

struct Packet {
    protocol::PacketType type;
    std::uint64_t timestamp_us;
    std::vector<std::uint8_t> payload;
};

enum class LinkState { Connecting, WaitingForPhone, Streaming, ProtocolError, Stopped };

class PacketClient {
public:
    struct Options {
        std::string host = "127.0.0.1"; // The phone's IPv4 address when using Wi-Fi.
        std::string pin;                // Required by the phone for Wi-Fi only.
        std::uint16_t port = 8554;
        int idle_timeout_ms = 5000; // Silence this long means the link is dead.
    };
    // Both callbacks run on the receiver thread.
    using PacketHandler = std::function<void(Packet&&)>;
    using StateHandler = std::function<void(LinkState, const std::string&)>;

    PacketClient() = default;
    ~PacketClient();
    PacketClient(const PacketClient&) = delete;
    PacketClient& operator=(const PacketClient&) = delete;

    void start(const Options& options, PacketHandler on_packet, StateHandler on_state);
    void stop();
    // Queues a JSON command. Returns false when no phone is streaming, so stale
    // commands are never replayed after a reconnect.
    bool send_control(const std::string& json);

private:
    void run();
    void session(class Socket& socket);
    bool read_exact(class Socket& socket, std::uint8_t* out, std::size_t size);
    bool flush_controls(class Socket& socket);
    void report(LinkState state, const std::string& detail);
    void pause(int milliseconds);

    Options options_;
    PacketHandler on_packet_;
    StateHandler on_state_;
    std::thread thread_;
    std::atomic<bool> stopping_{false};
    std::atomic<bool> streaming_{false};
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::string> controls_;
    LinkState last_state_ = LinkState::Stopped;
    std::string last_detail_;
};

} // namespace muc
