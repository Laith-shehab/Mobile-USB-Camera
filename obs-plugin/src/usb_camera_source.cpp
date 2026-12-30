// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// OBS async audio/video source. The receiver thread only queues packets; this
// file's worker thread decodes and hands media to OBS. obs_source_output_video
// and obs_source_output_audio copy their input before returning, so decoder
// buffers never have to outlive the call.
#include "core/clock_mapper.hpp"
#include "core/h264_decoder.hpp"
#include "core/media_queue.hpp"
#include "core/packet_client.hpp"
#include "stream_config.hpp"

#include <algorithm>
#include <media-io/video-io.h>
#include <obs-module.h>
#include <util/platform.h>

#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

namespace {

using muc::protocol::PacketType;

#define LOG(level, ...) blog(level, "[mobile-usb-camera] " __VA_ARGS__)

class UsbCameraSource {
public:
    UsbCameraSource(obs_source_t* source, obs_data_t* settings) : source_(source) { update(settings); }

    ~UsbCameraSource()
    {
        stop();
        sws_freeContext(scaler_);
    }

    void update(obs_data_t* settings)
    {
        const auto port = static_cast<std::uint16_t>(obs_data_get_int(settings, "port"));
        {
            std::lock_guard<std::mutex> lock(mutex_);
            fallback_ = parse_fallback(obs_data_get_string(settings, "audio_fallback"));
        }
        obs_source_set_async_unbuffered(source_, obs_data_get_bool(settings, "low_latency"));
        std::string host = obs_data_get_string(settings, "wifi_ip");
        host.erase(std::remove(host.begin(), host.end(), ' '), host.end());
        std::string pin;
        for (const char* c = obs_data_get_string(settings, "wifi_pin"); *c; ++c)
            if (*c >= '0' && *c <= '9' && pin.size() < 12) pin += *c;
        if (host.empty()) {
            host = "127.0.0.1"; // USB cable.
            pin.clear();
        }
        if (!running_ || port != port_ || host != host_ || pin != pin_) {
            stop();
            port_ = port;
            host_ = host;
            pin_ = pin;
            start();
        }
    }

    std::string status()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string text = link_;
        if (width_) text += "\nVideo: " + std::to_string(width_) + " x " + std::to_string(height_);
        if (!audio_note_.empty()) text += "\n" + audio_note_;
        if (!video_note_.empty()) text += "\n" + video_note_;
        if (queue_.dropped()) text += "\nVideo packets dropped under load: " + std::to_string(queue_.dropped());
        return text;
    }

    muc::PhoneControls controls()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return config_.controls;
    }

    // Sends only the commands the connected phone said it understands.
    void apply_to_phone()
    {
        const std::unique_ptr<obs_data_t, void (*)(obs_data_t*)> owned(obs_source_get_settings(source_),
                                                                      obs_data_release);
        obs_data_t* settings = owned.get();
        const muc::PhoneControls can = controls();
        if (can.bitrate || can.video_mode) {
            std::string json = "{\"command\":\"set_video\"";
            if (can.bitrate)
                json += ",\"bitrate_bps\":" + std::to_string(obs_data_get_int(settings, "bitrate_mbps") * 1000000);
            int width = 0, height = 0, fps = 0;
            if (can.video_mode &&
                std::sscanf(obs_data_get_string(settings, "video_mode"), "%dx%d@%d", &width, &height, &fps) == 3)
                json += ",\"width\":" + std::to_string(width) + ",\"height\":" + std::to_string(height) +
                        ",\"fps\":" + std::to_string(fps);
            send(json + "}");
        }
        if (can.microphone) send_flag("set_mic", obs_data_get_bool(settings, "microphone"));
        if (can.torch) send_flag("set_torch", obs_data_get_bool(settings, "torch"));
        if (can.zoom) {
            const int tenths = static_cast<int>(obs_data_get_double(settings, "zoom") * 10.0 + 0.5);
            // Built from integers so a comma decimal locale cannot break the JSON.
            send("{\"command\":\"set_zoom\",\"factor\":" + std::to_string(tenths / 10) + "." +
                 std::to_string(tenths % 10) + "}");
        }
        if (can.camera)
            send(std::string("{\"command\":\"set_camera\",\"position\":\"") +
                 (obs_data_get_bool(settings, "front_camera") ? "front" : "back") + "\"}");
    }

private:
    static muc::AudioFormat parse_fallback(const std::string& value)
    {
        if (value == "48000x1") return {true, 48000, 1};
        if (value == "48000x2") return {true, 48000, 2};
        if (value == "44100x1") return {true, 44100, 1};
        return {};
    }

    void send(const std::string& json)
    {
        if (!client_.send_control(json)) LOG(LOG_WARNING, "no phone connected; command not sent");
    }

    void send_flag(const char* command, bool enabled)
    {
        send(std::string("{\"command\":\"") + command + "\",\"enabled\":" + (enabled ? "true}" : "false}"));
    }

    void start()
    {
        running_ = true;
        queue_.end_session();
        worker_ = std::thread([this] { decode_loop(); });
        muc::PacketClient::Options options;
        options.port = port_;
        options.host = host_;
        options.pin = pin_;
        client_.start(
            options,
            [this](muc::Packet&& packet) { queue_.push(std::move(packet), os_gettime_ns()); },
            [this](muc::LinkState state, const std::string& detail) { on_link(state, detail); });
    }

    void stop()
    {
        client_.stop(); // Joins first so nothing is queued afterwards.
        running_ = false;
        if (worker_.joinable()) worker_.join();
    }

    void on_link(muc::LinkState state, const std::string& detail)
    {
        LOG(state == muc::LinkState::ProtocolError ? LOG_WARNING : LOG_INFO, "%s", detail.c_str());
        {
            std::lock_guard<std::mutex> lock(mutex_);
            link_ = detail;
        }
        if (state != muc::LinkState::Streaming) queue_.end_session();
    }

    // Runs on the worker thread, which owns decoder_ and clock_.
    void forget_session()
    {
        decoder_->reset();
        clock_.reset();
        obs_source_output_video(source_, nullptr); // Do not leave a frozen frame on air.
        std::lock_guard<std::mutex> lock(mutex_);
        config_ = muc::StreamConfig{};
        width_ = height_ = 0;
        audio_note_.clear();
        video_note_.clear();
    }

    void decode_loop()
    {
        decoder_ = std::make_unique<muc::H264Decoder>();
        while (running_) {
            auto item = queue_.pop(50);
            if (!item) continue;
            if (item->end_of_session) {
                forget_session();
                continue;
            }
            switch (item->packet.type) {
            case PacketType::Video: handle_video(*item); break;
            case PacketType::Audio: handle_audio(*item); break;
            case PacketType::Telemetry: handle_telemetry(item->packet); break;
            default: break;
            }
        }
        obs_source_output_video(source_, nullptr);
        decoder_.reset();
    }

    void note(std::string& field, const std::string& text)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (field == text) return;
        field = text;
        if (!text.empty()) LOG(LOG_WARNING, "%s", text.c_str());
    }

    void handle_telemetry(const muc::Packet& packet)
    {
        muc::StreamConfig config;
        if (!muc::parse_stream_config(packet.payload.data(), packet.payload.size(), config)) return;
        if (config.audio.enabled)
            LOG(LOG_INFO, "phone audio: %u Hz, %d channel(s)", config.audio.sample_rate, config.audio.channels);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            config_ = config;
        }
        if (!config.video_enabled) {
            obs_source_output_video(source_, nullptr); // Microphone only: drop the last picture.
            std::lock_guard<std::mutex> lock(mutex_);
            width_ = height_ = 0;
        }
        if (config.video_codec != "h264")
            note(video_note_, "Phone is sending " + config.video_codec + "; only H.264 is supported");
    }

    void handle_audio(const muc::QueueItem& item)
    {
        muc::AudioFormat format;
        bool announced;
        std::string problem;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            announced = !config_.platform.empty();
            problem = config_.audio_problem;
            format = announced ? config_.audio : fallback_;
        }
        if (!problem.empty()) return note(audio_note_, problem);
        if (!format.enabled) {
            return note(audio_note_, announced ? "" : "Audio ignored: the phone has not announced its format. "
                                                      "Pick it under \"Audio format if not announced\".");
        }
        const std::size_t frame_bytes = 2 * static_cast<std::size_t>(format.channels);
        const std::size_t size = item.packet.payload.size();
        if (size == 0 || size % frame_bytes != 0) return note(audio_note_, "Dropped a malformed audio packet");
        note(audio_note_, "");

        // The payload is copied into aligned storage; the wire is little-endian
        // PCM, which matches every platform OBS runs on.
        samples_.assign(item.packet.payload.begin(), item.packet.payload.end());
        obs_source_audio audio{};
        audio.data[0] = samples_.data();
        audio.frames = static_cast<std::uint32_t>(size / frame_bytes);
        audio.speakers = format.channels == 2 ? SPEAKERS_STEREO : SPEAKERS_MONO;
        audio.format = AUDIO_FORMAT_16BIT;
        audio.samples_per_sec = format.sample_rate;
        audio.timestamp = clock_.map(muc::ClockMapper::Audio, item.packet.timestamp_us, item.arrival_ns);
        obs_source_output_audio(source_, &audio);
    }

    void handle_video(const muc::QueueItem& item)
    {
        if (item.discontinuity) decoder_->skip_to_keyframe();
        const std::uint64_t timestamp =
            clock_.map(muc::ClockMapper::Video, item.packet.timestamp_us, item.arrival_ns);
        const auto result = decoder_->decode(
            item.packet.payload.data(), item.packet.payload.size(), static_cast<std::int64_t>(timestamp),
            [this](const AVFrame& frame, std::int64_t pts) { output(frame, static_cast<std::uint64_t>(pts)); });
        using Result = muc::H264Decoder::Result;
        if (result == Result::MissingParameterSets)
            note(video_note_, "Keyframes arrive without SPS/PPS; the phone app must repeat them");
        else if (result == Result::Error)
            note(video_note_, "H.264 decode error; waiting for the next keyframe");
        else if (result == Result::Decoded)
            note(video_note_, clock_.separate_clocks()
                                  ? "Phone audio and video clocks differ; aligned by arrival time"
                                  : "");
    }

    void output(const AVFrame& frame, std::uint64_t timestamp)
    {
        obs_source_frame out{};
        out.width = static_cast<std::uint32_t>(frame.width);
        out.height = static_cast<std::uint32_t>(frame.height);
        out.timestamp = timestamp;
        bool full_range = frame.color_range == AVCOL_RANGE_JPEG;

        const int format = frame.format;
        if (format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P || format == AV_PIX_FMT_NV12) {
            out.format = format == AV_PIX_FMT_NV12 ? VIDEO_FORMAT_NV12 : VIDEO_FORMAT_I420;
            full_range = full_range || format == AV_PIX_FMT_YUVJ420P;
            const int planes = format == AV_PIX_FMT_NV12 ? 2 : 3;
            for (int i = 0; i < planes; ++i) {
                out.data[i] = frame.data[i];
                out.linesize[i] = static_cast<std::uint32_t>(frame.linesize[i]);
            }
        } else {
            // 10-bit and 4:2:2 profiles are converted to BGRA.
            scaler_ = sws_getCachedContext(scaler_, frame.width, frame.height,
                                           static_cast<AVPixelFormat>(format), frame.width, frame.height,
                                           AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!scaler_) return note(video_note_, "Unsupported decoded pixel format");
            converted_.resize(static_cast<std::size_t>(frame.width) * frame.height * 4);
            std::uint8_t* planes[4] = {converted_.data()};
            int strides[4] = {frame.width * 4};
            sws_scale(scaler_, frame.data, frame.linesize, 0, frame.height, planes, strides);
            out.format = VIDEO_FORMAT_BGRA;
            out.data[0] = converted_.data();
            out.linesize[0] = static_cast<std::uint32_t>(strides[0]);
        }

        if (out.format != VIDEO_FORMAT_BGRA) {
            const bool bt601 = frame.colorspace == AVCOL_SPC_SMPTE170M || frame.colorspace == AVCOL_SPC_BT470BG ||
                               (frame.colorspace == AVCOL_SPC_UNSPECIFIED && frame.height < 720);
            out.full_range = full_range;
            video_format_get_parameters_for_format(bt601 ? VIDEO_CS_601 : VIDEO_CS_709,
                                                   full_range ? VIDEO_RANGE_FULL : VIDEO_RANGE_PARTIAL,
                                                   out.format, out.color_matrix, out.color_range_min,
                                                   out.color_range_max);
        }
        obs_source_output_video(source_, &out);
        std::lock_guard<std::mutex> lock(mutex_);
        width_ = frame.width;
        height_ = frame.height;
    }

    obs_source_t* source_;
    std::uint16_t port_ = 8554;
    std::string host_ = "127.0.0.1";
    std::string pin_;
    muc::PacketClient client_;
    muc::MediaQueue queue_;
    std::thread worker_;
    std::atomic<bool> running_{false};

    // Worker-thread state.
    std::unique_ptr<muc::H264Decoder> decoder_;
    muc::ClockMapper clock_;
    SwsContext* scaler_ = nullptr;
    std::vector<std::uint8_t> converted_;
    std::vector<std::uint8_t> samples_;

    // Shared with the UI thread, guarded by mutex_.
    std::mutex mutex_;
    muc::StreamConfig config_;
    muc::AudioFormat fallback_;
    std::string link_ = "Starting";
    std::string audio_note_;
    std::string video_note_;
    int width_ = 0;
    int height_ = 0;
};

UsbCameraSource* self(void* data) { return static_cast<UsbCameraSource*>(data); }

void get_defaults(obs_data_t* settings)
{
    obs_data_set_default_int(settings, "port", 8554);
    obs_data_set_default_string(settings, "audio_fallback", "none");
    obs_data_set_default_bool(settings, "low_latency", true);
    obs_data_set_default_int(settings, "bitrate_mbps", 12);
    obs_data_set_default_string(settings, "video_mode", "1920x1080@30");
    obs_data_set_default_bool(settings, "microphone", true);
    obs_data_set_default_double(settings, "zoom", 1.0);
}

bool on_refresh(obs_properties_t*, obs_property_t*, void*) { return true; }

bool on_apply(obs_properties_t*, obs_property_t*, void* data)
{
    self(data)->apply_to_phone();
    return true;
}

obs_properties_t* get_properties(void* data)
{
    obs_properties_t* props = obs_properties_create();
    if (data) {
        const std::string status = self(data)->status();
        obs_properties_add_text(props, "status", status.c_str(), OBS_TEXT_INFO);
        obs_properties_add_button2(props, "refresh", obs_module_text("Refresh"), on_refresh, data);
    }
    obs_properties_add_text(props, "about", "Mobile USB Camera - made by Laith Shehab", OBS_TEXT_INFO);
    obs_properties_add_int(props, "port", obs_module_text("Port"), 1024, 65535, 1);
    obs_properties_add_text(props, "wifi_ip", obs_module_text("WifiIp"), OBS_TEXT_DEFAULT);
    obs_properties_add_text(props, "wifi_pin", obs_module_text("WifiPin"), OBS_TEXT_DEFAULT);
    obs_property_t* audio = obs_properties_add_list(props, "audio_fallback", obs_module_text("AudioFallback"),
                                                    OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(audio, obs_module_text("AudioNone"), "none");
    obs_property_list_add_string(audio, "PCM 16-bit, 48 kHz, mono", "48000x1");
    obs_property_list_add_string(audio, "PCM 16-bit, 48 kHz, stereo", "48000x2");
    obs_property_list_add_string(audio, "PCM 16-bit, 44.1 kHz, mono", "44100x1");
    obs_properties_add_bool(props, "low_latency", obs_module_text("LowLatency"));

    const muc::PhoneControls can = data ? self(data)->controls() : muc::PhoneControls{};
    if (!(can.bitrate || can.video_mode || can.microphone || can.zoom || can.torch || can.camera)) {
        obs_properties_add_text(props, "no_controls", obs_module_text("NoControls"), OBS_TEXT_INFO);
        return props;
    }
    obs_properties_t* phone = obs_properties_create();
    if (can.bitrate) obs_properties_add_int_slider(phone, "bitrate_mbps", obs_module_text("Bitrate"), 4, 25, 1);
    if (can.video_mode) {
        obs_property_t* mode = obs_properties_add_list(phone, "video_mode", obs_module_text("VideoMode"),
                                                       OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
        for (const char* value : {"1280x720@30", "1280x720@60", "1920x1080@30", "1920x1080@60", "3840x2160@30"})
            obs_property_list_add_string(mode, value, value);
    }
    if (can.microphone) obs_properties_add_bool(phone, "microphone", obs_module_text("Microphone"));
    if (can.camera) obs_properties_add_bool(phone, "front_camera", obs_module_text("FrontCamera"));
    if (can.zoom) obs_properties_add_float_slider(phone, "zoom", obs_module_text("Zoom"), 1.0, 10.0, 0.1);
    if (can.torch) obs_properties_add_bool(phone, "torch", obs_module_text("Torch"));
    obs_properties_add_button2(phone, "apply", obs_module_text("Apply"), on_apply, data);
    obs_properties_add_group(props, "phone", obs_module_text("PhoneControls"), OBS_GROUP_NORMAL, phone);
    return props;
}

} // namespace

void register_usb_camera_source()
{
    static obs_source_info info = {};
    info.id = "mobile_usb_camera";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_ASYNC_VIDEO | OBS_SOURCE_AUDIO | OBS_SOURCE_DO_NOT_DUPLICATE;
    info.icon_type = OBS_ICON_TYPE_CAMERA;
    info.get_name = [](void*) { return obs_module_text("SourceName"); };
    info.create = [](obs_data_t* settings, obs_source_t* source) -> void* {
        return new UsbCameraSource(source, settings);
    };
    info.destroy = [](void* data) { delete self(data); };
    info.update = [](void* data, obs_data_t* settings) { self(data)->update(settings); };
    info.get_defaults = get_defaults;
    info.get_properties = get_properties;
    obs_register_source(&info);
}
