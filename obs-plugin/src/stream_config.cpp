// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
#include "stream_config.hpp"

#include <obs-data.h>

#include <cstring>

namespace muc {

bool parse_stream_config(const std::uint8_t* data, std::size_t size, StreamConfig& out)
{
    if (size == 0 || size > 64 * 1024) return false;
    const std::string text(reinterpret_cast<const char*>(data), size);
    obs_data_t* root = obs_data_create_from_json(text.c_str());
    if (!root) return false;
    if (std::strcmp(obs_data_get_string(root, "event"), "stream_configuration") != 0) {
        obs_data_release(root);
        return false;
    }

    StreamConfig config;
    config.platform = obs_data_get_string(root, "platform");

    if (obs_data_t* video = obs_data_get_obj(root, "video")) {
        const char* codec = obs_data_get_string(video, "codec");
        if (*codec) config.video_codec = codec;
        if (obs_data_has_user_value(video, "enabled"))
            config.video_enabled = obs_data_get_bool(video, "enabled");
        obs_data_release(video);
    }

    if (obs_data_t* audio = obs_data_get_obj(root, "audio")) {
        const bool enabled = obs_data_get_bool(audio, "enabled");
        const std::string codec = obs_data_get_string(audio, "codec");
        const long long rate = obs_data_get_int(audio, "sample_rate");
        const long long channels = obs_data_get_int(audio, "channels");
        if (enabled) {
            if (codec != "pcm_s16le")
                config.audio_problem = "Phone announced unsupported audio codec \"" + codec + "\"";
            else if (rate < 8000 || rate > 192000 || channels < 1 || channels > 2)
                config.audio_problem = "Phone announced an invalid audio format";
            else
                config.audio = {true, static_cast<std::uint32_t>(rate), static_cast<int>(channels)};
        }
        obs_data_release(audio);
    }

    if (obs_data_t* controls = obs_data_get_obj(root, "controls")) {
        config.controls.bitrate = obs_data_get_bool(controls, "bitrate");
        config.controls.video_mode = obs_data_get_bool(controls, "video_mode");
        config.controls.microphone = obs_data_get_bool(controls, "microphone");
        config.controls.zoom = obs_data_get_bool(controls, "zoom");
        config.controls.torch = obs_data_get_bool(controls, "torch");
        config.controls.camera = obs_data_get_bool(controls, "camera");
        obs_data_release(controls);
    } else if (config.platform == "ios") {
        // The Section 2 app predates the "controls" field and handles these two.
        config.controls.bitrate = true;
        config.controls.microphone = true;
    }

    obs_data_release(root);
    out = config;
    return true;
}

} // namespace muc
