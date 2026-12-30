// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Validated view of the phone's "stream_configuration" telemetry. Phone input
// is untrusted: every number is range checked before use.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace muc {

struct AudioFormat {
    bool enabled = false;
    std::uint32_t sample_rate = 0;
    int channels = 0;
};

struct PhoneControls {
    bool bitrate = false;
    bool video_mode = false;
    bool microphone = false;
    bool zoom = false;
    bool torch = false;
    bool camera = false;
};

struct StreamConfig {
    std::string platform;
    std::string video_codec = "h264";
    bool video_enabled = true; // False when the phone is used as a microphone only.
    AudioFormat audio;
    std::string audio_problem; // Why an announced audio format was rejected.
    PhoneControls controls;
};

// Returns false when the payload is not a stream_configuration message.
bool parse_stream_config(const std::uint8_t* data, std::size_t size, StreamConfig& out);

} // namespace muc
