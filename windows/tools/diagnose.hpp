// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// Turns what the PC can see into one plain message about what is missing.
// No Windows calls here, so it can be tested on any system.
#pragma once

#include <string>

namespace muc {

struct Facts {
    bool adb_tool = false;        // adb.exe was found
    bool iproxy_tool = false;     // iproxy.exe was found
    bool apple_service = false;   // Apple's device service answers
    bool apple_usb = false;       // an Apple device is on USB
    bool android_usb = false;     // a phone from a known Android maker is on USB
    bool android_ready = false;   // adb lists the phone as ready
    bool iphone_listed = false;   // idevice_id lists the iPhone
    bool can_list_iphone = false; // idevice_id.exe was found
    std::string adb_problem;      // adb sees the phone but cannot use it
};

enum class Level { ok, wait, error };

struct Advice {
    Level level;
    std::string title;
    std::string detail;
};

inline Advice diagnose(const Facts& facts)
{
    if (facts.android_ready)
        return {Level::ok, "Android phone connected", "Tap START on the phone, then check OBS."};
    if (!facts.adb_problem.empty())
        return {Level::wait, "Allow this PC on the phone", facts.adb_problem};

    if (facts.apple_usb) {
        if (!facts.iproxy_tool)
            return {Level::error, "iPhone tool missing", "Run the Mobile USB Camera installer again."};
        if (!facts.apple_service)
            return {Level::error, "Apple driver missing",
                    "Install iTunes from apple.com (not the Microsoft Store), then restart the PC."};
        if (facts.can_list_iphone && !facts.iphone_listed)
            return {Level::wait, "iPhone needs your OK", "Unlock the iPhone and tap Trust, then plug it in again."};
        return {Level::ok, "USB link ready", "Tap the red button on the iPhone, then check OBS."};
    }
    if (facts.iphone_listed)
        return {Level::ok, "USB link ready", "Tap the red button on the iPhone, then check OBS."};

    if (facts.android_usb) {
        if (!facts.adb_tool)
            return {Level::error, "adb is missing",
                    "Copy adb.exe, AdbWinApi.dll and AdbWinUsbApi.dll into \"Open folder\"."};
        return {Level::wait, "Android phone not ready",
                "Turn on USB debugging. If it is on, install your phone maker's USB driver."};
    }
    return {Level::wait, "No phone found", "Plug in with a data cable. Some cables only charge."};
}

} // namespace muc
