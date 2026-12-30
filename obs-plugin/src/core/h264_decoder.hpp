// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Low-delay H.264 Annex-B decoder. Decoding starts only at a keyframe for which
// SPS and PPS are known, either inline or cached from an earlier packet.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

struct AVCodecContext;
struct AVFrame;
struct AVPacket;

namespace muc {

struct NalSummary {
    bool sps = false;
    bool pps = false;
    bool idr = false;
    bool slice = false; // Any picture data, IDR or not.
};

NalSummary scan_annexb(const std::uint8_t* data, std::size_t size);

class H264Decoder {
public:
    using FrameHandler = std::function<void(const AVFrame&, std::int64_t timestamp)>;
    enum class Result { Decoded, NeedKeyframe, MissingParameterSets, Error };

    H264Decoder();
    ~H264Decoder();
    H264Decoder(const H264Decoder&) = delete;
    H264Decoder& operator=(const H264Decoder&) = delete;

    Result decode(const std::uint8_t* data, std::size_t size, std::int64_t timestamp,
                  const FrameHandler& on_frame);
    // Discards reference frames and cached parameter sets.
    void reset();
    // Keeps parameter sets but waits for the next keyframe.
    void skip_to_keyframe();

private:
    bool open();
    void close();

    AVCodecContext* context_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVPacket* packet_ = nullptr;
    std::vector<std::uint8_t> parameter_sets_;
    bool waiting_for_keyframe_ = true;
};

} // namespace muc
