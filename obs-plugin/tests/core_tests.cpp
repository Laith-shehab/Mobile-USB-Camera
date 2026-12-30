// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for framing, NAL scanning, timestamp mapping and overload handling.
#include "core/clock_mapper.hpp"
#include "core/h264_decoder.hpp"
#include "core/media_queue.hpp"

#include <cstdio>

static int failures = 0;
#define CHECK(x) \
    do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main()
{
    using namespace muc;
    constexpr std::uint64_t ms = 1'000'000;

    const auto bytes = protocol::encode_header({0x01020304 & 0xFFFFFF, protocol::PacketType::Audio, 0x0102030405060708ULL});
    CHECK(bytes[1] == 2 && bytes[4] == 2 && bytes[5] == 1 && bytes[12] == 8);
    const auto header = protocol::decode_header(bytes.data(), bytes.size());
    CHECK(header && header->payload_size == 0x020304 && header->timestamp_us == 0x0102030405060708ULL);
    auto bad = bytes;
    bad[4] = 9;
    CHECK(!protocol::decode_header(bad.data(), bad.size()));
    bad = bytes;
    bad[0] = 0x7F;
    CHECK(!protocol::decode_header(bad.data(), bad.size()));

    const std::uint8_t stream[] = {0, 0, 0, 1, 0x67, 1, 0, 0, 1, 0x68, 1, 0, 0, 1, 0x65, 1};
    const auto nal = scan_annexb(stream, sizeof(stream));
    CHECK(nal.sps && nal.pps && nal.idr && nal.slice);

    ClockMapper shared;
    const auto v = shared.map(ClockMapper::Video, 5'000'000, 100'000 * ms);
    const auto a = shared.map(ClockMapper::Audio, 5'010'000, 100'080 * ms);
    CHECK(a - v == 10 * ms && !shared.separate_clocks());

    ClockMapper split;
    split.map(ClockMapper::Video, 5'000'000, 100'000 * ms);
    const auto late = split.map(ClockMapper::Audio, 900'000'000, 100'020 * ms);
    CHECK(late == 100'020 * ms && split.separate_clocks());
    CHECK(split.map(ClockMapper::Video, 5'033'000, 103'000 * ms) == 103'000 * ms && split.resyncs() == 1);

    MediaQueue queue;
    for (std::size_t i = 0; i < MediaQueue::kMaxVideo; ++i) queue.push({protocol::PacketType::Video, i, {}}, 0);
    queue.push({protocol::PacketType::Audio, 50, {}}, 0);
    queue.push({protocol::PacketType::Video, 99, {}}, 0);
    auto first = queue.pop(0);
    auto second = queue.pop(0);
    CHECK(first && first->packet.type == protocol::PacketType::Audio);
    CHECK(second && second->packet.timestamp_us == 99 && second->discontinuity);
    CHECK(queue.dropped() == MediaQueue::kMaxVideo);

    // A dropped link must be seen before the next session's configuration.
    queue.end_session();
    queue.push({protocol::PacketType::Telemetry, 1, {}}, 0);
    auto marker = queue.pop(0);
    auto config = queue.pop(0);
    CHECK(marker && marker->end_of_session);
    CHECK(config && !config->end_of_session && config->packet.timestamp_us == 1);

    std::printf(failures ? "%d check(s) failed\n" : "all core checks passed\n", failures);
    return failures != 0;
}
