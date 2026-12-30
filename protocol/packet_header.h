/*
 * Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Wire-header encoder/decoder. This file is platform-neutral C++17 and can
 * be compiled into the OBS plugin or used by protocol tests.
 */
#pragma once

#include "packet_types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace mobile_usb_camera::protocol {

struct PacketHeader {
    std::uint32_t payload_size = 0;
    PacketType type = PacketType::Telemetry;
    std::uint64_t timestamp_us = 0;
};

// Encodes the fixed 13-byte header in network byte order (big-endian).
std::array<std::uint8_t, kHeaderSize> encode_header(const PacketHeader& header);

// Decodes exactly 13 bytes. Returns nullopt for unknown packet types or
// payloads larger than max_payload_size. Payload bytes are read separately.
std::optional<PacketHeader> decode_header(
    const std::uint8_t* bytes,
    std::size_t size,
    std::uint32_t max_payload_size = kDefaultMaxPayloadSize) noexcept;

} // namespace mobile_usb_camera::protocol
