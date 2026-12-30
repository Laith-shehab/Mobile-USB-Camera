// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Maps phone timestamps onto the PC clock. Audio and video share one offset
// when the phone stamps both from the same clock, which preserves their exact
// relationship. Some phones use different clock bases for camera and
// microphone; those streams are then aligned by arrival time instead.
#pragma once

#include <cstdint>
#include <cstdlib>

namespace muc {

class ClockMapper {
public:
    enum Stream { Video = 0, Audio = 1 };

    std::uint64_t map(Stream stream, std::uint64_t phone_us, std::uint64_t host_ns)
    {
        const auto phone_ns = static_cast<std::int64_t>(phone_us) * 1000;
        const auto now = static_cast<std::int64_t>(host_ns);
        State& own = state_[stream];
        const State& other = state_[1 - stream];

        const std::int64_t age = now - (phone_ns + own.offset);
        if (!own.valid || age > kMaxLateNs || age < -kMaxEarlyNs) {
            const std::int64_t candidate = now - phone_ns;
            const bool same_clock = other.valid && std::llabs(candidate - other.offset) < kSameClockNs;
            if (other.valid) separate_clocks_ = !same_clock;
            if (own.valid) ++resyncs_;
            own.offset = same_clock ? other.offset : candidate;
            own.valid = true;
        }
        return static_cast<std::uint64_t>(phone_ns + own.offset);
    }

    void reset()
    {
        state_[0] = State{};
        state_[1] = State{};
        separate_clocks_ = false;
    }
    bool separate_clocks() const { return separate_clocks_; }
    unsigned resyncs() const { return resyncs_; }

private:
    static constexpr std::int64_t kSameClockNs = 500'000'000;
    static constexpr std::int64_t kMaxLateNs = 1'000'000'000;
    static constexpr std::int64_t kMaxEarlyNs = 500'000'000;
    struct State {
        bool valid = false;
        std::int64_t offset = 0;
    };
    State state_[2];
    bool separate_clocks_ = false;
    unsigned resyncs_ = 0;
};

} // namespace muc
