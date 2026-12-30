// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Bounded hand-off from the receiver thread to the decode thread. H.264 frames
// depend on each other, so overload drops all queued video and resumes at the
// next keyframe instead of dropping arbitrary frames.
#pragma once

#include "packet_client.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>

namespace muc {

struct QueueItem {
    Packet packet;
    std::uint64_t arrival_ns = 0;
    bool discontinuity = false; // Decoder state must be discarded before this item.
    bool end_of_session = false; // Marker without media: the link dropped here.
};

class MediaQueue {
public:
    static constexpr std::size_t kMaxVideo = 6;
    static constexpr std::size_t kMaxItems = 120;

    void push(Packet&& packet, std::uint64_t arrival_ns)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const bool video = packet.type == protocol::PacketType::Video;
            const auto is_video = [](const QueueItem& item) {
                return item.packet.type == protocol::PacketType::Video;
            };
            if (video && std::count_if(items_.begin(), items_.end(), is_video) >= static_cast<long>(kMaxVideo)) {
                const auto first = std::remove_if(items_.begin(), items_.end(), is_video);
                dropped_ += static_cast<unsigned>(items_.end() - first);
                items_.erase(first, items_.end());
                discontinuity_ = true;
            }
            if (items_.size() >= kMaxItems) {
                // Never discard the stream configuration or a session marker.
                const auto oldest = std::find_if(items_.begin(), items_.end(), [](const QueueItem& item) {
                    return item.packet.type == protocol::PacketType::Audio || item.packet.type == protocol::PacketType::Video;
                });
                items_.erase(oldest != items_.end() ? oldest : items_.begin());
            }
            items_.push_back({std::move(packet), arrival_ns, video && discontinuity_});
            if (video) discontinuity_ = false;
        }
        ready_.notify_one();
    }

    std::optional<QueueItem> pop(int timeout_ms)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this] { return !items_.empty(); });
        if (items_.empty()) return std::nullopt;
        QueueItem item = std::move(items_.front());
        items_.pop_front();
        return item;
    }

    // Called when the link drops. Stale media is discarded and a marker is
    // queued, so the consumer resets before it sees the next session's data.
    void end_session()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            items_.clear();
            QueueItem marker{{protocol::PacketType::Telemetry, 0, {}}};
            marker.end_of_session = true;
            items_.push_back(std::move(marker));
            discontinuity_ = true;
        }
        ready_.notify_one();
    }

    unsigned dropped() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return dropped_;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<QueueItem> items_;
    bool discontinuity_ = true;
    unsigned dropped_ = 0;
};

} // namespace muc
