// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("Laith Shehab")
OBS_MODULE_USE_DEFAULT_LOCALE("mobile-usb-camera", "en-US")

void register_usb_camera_source();

MODULE_EXPORT const char* obs_module_description(void)
{
    return "Webcam and microphone from an iPhone or Android phone over USB";
}

bool obs_module_load(void)
{
    register_usb_camera_source();
    blog(LOG_INFO, "[mobile-usb-camera] loaded");
    return true;
}
