/*
 * Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Big-endian packet header serialization.
 */
#include "packet_header.h"

#include <stdexcept>

namespace mobile_usb_camera::protocol {

std::array<std::uint8_t, kHeaderSize> encode_header(const PacketHeader& header)
{
    std::array<std::uint8_t, kHeaderSize> out{};

    // Bytes 0..3: unsigned payload length, most significant byte first.
    out[0] = static_cast<std::uint8_t>((header.payload_size >> 24) & 0xFF);
    out[1] = static_cast<std::uint8_t>((header.payload_size >> 16) & 0xFF);
    out[2] = static_cast<std::uint8_t>((header.payload_size >> 8) & 0xFF);
    out[3] = static_cast<std::uint8_t>(header.payload_size & 0xFF);

    // Byte 4: packet type.
    out[4] = static_cast<std::uint8_t>(header.type);

    // Bytes 5..12: unsigned 64-bit presentation timestamp in microseconds.
    for (std::size_t i = 0; i < 8; ++i) {
        const auto shift = static_cast<unsigned>((7 - i) * 8);
        out[5 + i] = static_cast<std::uint8_t>((header.timestamp_us >> shift) & 0xFF);
    }

    return out;
}

std::optional<PacketHeader> decode_header(
    const std::uint8_t* bytes,
    std::size_t size,
    std::uint32_t max_payload_size) noexcept
{
    if (bytes == nullptr || size != kHeaderSize) {
        return std::nullopt;
    }

    const std::uint32_t payload_size =
        (static_cast<std::uint32_t>(bytes[0]) << 24) |
        (static_cast<std::uint32_t>(bytes[1]) << 16) |
        (static_cast<std::uint32_t>(bytes[2]) << 8)  |
        static_cast<std::uint32_t>(bytes[3]);

    if (payload_size > max_payload_size || !is_valid_packet_type(bytes[4])) {
        return std::nullopt;
    }

    std::uint64_t timestamp_us = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        timestamp_us = (timestamp_us << 8) | bytes[5 + i];
    }

    return PacketHeader{
        payload_size,
        static_cast<PacketType>(bytes[4]),
        timestamp_us
    };
}

} // namespace mobile_usb_camera::protocol
