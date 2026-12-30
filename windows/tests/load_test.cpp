// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Loads the built DLL into the real Windows obs.dll (no window, no graphics)
// and counts the video and audio it produces from tests/fake-phone.py.
#include <obs.h>

#include <windows.h>

#include <atomic>
#include <cstdio>

static std::atomic<int> audio_blocks{0};

static void on_audio(void*, obs_source_t*, const struct audio_data*, bool) { ++audio_blocks; }
static void on_log(int, const char* format, va_list args, void*)
{
    std::vprintf(format, args);
    std::printf("\n");
    std::fflush(stdout);
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    base_set_log_handler(on_log, nullptr);
    if (!obs_startup("en-US", nullptr, nullptr)) return 3;
    obs_audio_info audio{48000, SPEAKERS_STEREO};
    if (!obs_reset_audio(&audio)) return 4;
    // Video frames are only handed over once the render loop is ticking.
    obs_video_info video{};
    video.graphics_module = "libobs-opengl";
    video.fps_num = 30;
    video.fps_den = 1;
    video.base_width = video.output_width = 1280;
    video.base_height = video.output_height = 720;
    video.output_format = VIDEO_FORMAT_NV12;
    video.colorspace = VIDEO_CS_709;
    video.range = VIDEO_RANGE_PARTIAL;
    video.scale_type = OBS_SCALE_BICUBIC;
    const int video_result = obs_reset_video(&video);
    std::printf("video reset: %d\n", video_result);
    obs_module_t* module = nullptr;
    const int opened = obs_open_module(&module, argv[1], argv[2]);
    if (opened != MODULE_SUCCESS || !obs_init_module(module)) {
        std::printf("module load failed: %d\n", opened);
        return 5;
    }
    obs_source_t* source = obs_source_create("mobile_usb_camera", "Phone", nullptr, nullptr);
    if (!source) return 6;
    obs_source_add_audio_capture_callback(source, on_audio, nullptr);
    obs_source_inc_showing(source); // Only shown sources are ticked for video.

    int video_frames = 0, width = 0, height = 0;
    for (int i = 0; i < 300; ++i) {
        Sleep(20);
        if (obs_source_frame* frame = obs_source_get_frame(source)) {
            ++video_frames;
            width = static_cast<int>(frame->width);
            height = static_cast<int>(frame->height);
            obs_source_release_frame(source, frame);
        }
    }
    std::printf("RESULT video_frames=%d size=%dx%d audio_blocks=%d\n", video_frames, width, height,
                audio_blocks.load());
    obs_source_remove_audio_capture_callback(source, on_audio, nullptr);
    obs_source_release(source);
    obs_shutdown();
    return video_frames > 0 && audio_blocks > 0 ? 0 : 1;
}
