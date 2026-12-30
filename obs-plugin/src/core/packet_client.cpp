// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
#include "packet_client.hpp"

#include "socket.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace muc {

PacketClient::~PacketClient() { stop(); }

void PacketClient::start(const Options& options, PacketHandler on_packet, StateHandler on_state)
{
    stop();
    options_ = options;
    on_packet_ = std::move(on_packet);
    on_state_ = std::move(on_state);
    stopping_ = false;
    last_state_ = LinkState::Stopped;
    last_detail_.clear();
    thread_ = std::thread([this] { run(); });
}

void PacketClient::stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    streaming_ = false;
}

bool PacketClient::send_control(const std::string& json)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!streaming_ || controls_.size() >= 32) return false;
    controls_.push_back(json);
    return true;
}

void PacketClient::report(LinkState state, const std::string& detail)
{
    if (state == last_state_ && detail == last_detail_) return;
    last_state_ = state;
    last_detail_ = detail;
    if (on_state_) on_state_(state, detail);
}

void PacketClient::pause(int milliseconds)
{
    std::unique_lock<std::mutex> lock(mutex_);
    wake_.wait_for(lock, std::chrono::milliseconds(milliseconds), [this] { return stopping_.load(); });
}

void PacketClient::run()
{
    Socket socket;
    int backoff_ms = 250;
    while (!stopping_) {
        if (last_state_ == LinkState::Stopped)
            report(LinkState::Connecting, "Connecting to " + options_.host + ":" + std::to_string(options_.port));
        if (!socket.connect_to(options_.host, options_.port, options_.host == "127.0.0.1" ? 500 : 2000)) {
            report(LinkState::Connecting, "Cannot reach " + options_.host + " port " + std::to_string(options_.port) +
                                              (options_.host == "127.0.0.1" ? ". Open \"Connect phone to OBS\"."
                                                                            : ". Check the phone's IP and Wi-Fi."));
        } else {
            session(socket);
            // adb and iproxy accept the PC connection even when the phone app is
            // closed, so only real media resets the backoff.
            if (streaming_) backoff_ms = 250;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            streaming_ = false;
            controls_.clear();
        }
        socket.close();
        pause(backoff_ms);
        backoff_ms = std::min(backoff_ms * 2, 2000);
    }
    report(LinkState::Stopped, "Stopped");
}

void PacketClient::session(Socket& socket)
{
    std::uint8_t header_bytes[protocol::kHeaderSize];
    if (!options_.pin.empty()) {
        std::lock_guard<std::mutex> lock(mutex_);
        controls_.push_front("{\"command\":\"auth\",\"pin\":\"" + options_.pin + "\"}");
    }
    while (!stopping_) {
        if (!read_exact(socket, header_bytes, sizeof(header_bytes))) break;

        const auto header = protocol::decode_header(header_bytes, sizeof(header_bytes));
        if (!header || header->type == protocol::PacketType::Control) {
            // There is no resync marker, so a bad header ends the connection.
            report(LinkState::ProtocolError, "Invalid packet header from the phone; reconnecting");
            return;
        }
        Packet packet{header->type, header->timestamp_us, std::vector<std::uint8_t>(header->payload_size)};
        if (!read_exact(socket, packet.payload.data(), packet.payload.size())) break;

        streaming_ = true;
        report(LinkState::Streaming, "Phone connected");
        on_packet_(std::move(packet));
    }
    if (!stopping_) report(LinkState::WaitingForPhone, options_.host == "127.0.0.1" ? "Waiting for the phone app to stream"
                                                                       : "Waiting for the phone. Check the PIN and tap Start.");
}

bool PacketClient::read_exact(Socket& socket, std::uint8_t* out, std::size_t size)
{
    using Clock = std::chrono::steady_clock;
    auto last_data = Clock::now();
    std::size_t received = 0;
    while (received < size) {
        if (stopping_ || !flush_controls(socket)) return false;
        const int count = socket.receive(out + received, size - received, 50);
        if (count < 0) return false;
        if (count > 0) {
            received += static_cast<std::size_t>(count);
            last_data = Clock::now();
        } else if (Clock::now() - last_data > std::chrono::milliseconds(options_.idle_timeout_ms)) {
            return false;
        }
    }
    return true;
}

bool PacketClient::flush_controls(Socket& socket)
{
    std::deque<std::string> pending;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending.swap(controls_);
    }
    for (const auto& json : pending) {
        const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
        const auto header = protocol::encode_header({static_cast<std::uint32_t>(json.size()),
                                                     protocol::PacketType::Control,
                                                     static_cast<std::uint64_t>(now)});
        std::vector<std::uint8_t> bytes(header.begin(), header.end());
        bytes.insert(bytes.end(), json.begin(), json.end());
        if (!socket.send_all(bytes.data(), bytes.size(), 500)) return false;
    }
    return true;
}

} // namespace muc
