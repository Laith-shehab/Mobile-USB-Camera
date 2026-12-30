/*
 * Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Shared packet type definitions for Mobile USB Camera.
 * Keep these numeric values identical in the Swift and Kotlin implementations.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace mobile_usb_camera::protocol {

enum class PacketType : std::uint8_t {
    Video       = 0x01, // H.264 Annex-B access unit (or negotiated video codec).
    Audio       = 0x02, // Audio payload; format is described by stream configuration.
    Control     = 0x03, // JSON command sent from the Windows receiver to the phone.
    Telemetry   = 0x04  // JSON status sent from the phone to the Windows receiver.
};

constexpr std::size_t kHeaderSize = 13;
constexpr std::uint32_t kDefaultMaxPayloadSize = 16U * 1024U * 1024U;

constexpr bool is_valid_packet_type(std::uint8_t value) noexcept
{
    return value >= static_cast<std::uint8_t>(PacketType::Video) &&
           value <= static_cast<std::uint8_t>(PacketType::Telemetry);
}

} // namespace mobile_usb_camera::protocol
