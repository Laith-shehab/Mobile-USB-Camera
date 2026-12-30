# Building

Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later

## Cross-building from Linux (how the shipped installer was made)

    windows/build-from-linux.sh OBS_BIN_DIR OBS_SOURCE_DIR FFMPEG8_INCLUDE_DIR out

## Native Windows build with Visual Studio (not yet run)

The plugin must be built against the same FFmpeg major version that your OBS
ships. OBS 33 requires FFmpeg 8, and its Windows preset uses Visual Studio 2026
with SDK 10.0.26100.

Install Visual Studio 2026 (Desktop development with C++), CMake and Git. Then,
in PowerShell, build libobs once. Use the tag matching your installed OBS:

    git clone --recursive --branch 33.0.3 https://github.com/obsproject/obs-studio.git C:\src\obs-studio
    cd C:\src\obs-studio
    cmake --preset windows-x64
    cmake --build --preset windows-x64 --target libobs
    cmake --install build_x64 --config RelWithDebInfo --component Development --prefix C:\src\obs-sdk

The configure step downloads OBS's dependencies, including FFmpeg, into
`C:\src\obs-studio\.deps`. Then, from this project:

    $deps = (Get-ChildItem C:\src\obs-studio\.deps -Directory -Filter "obs-deps-2*x64" | Select-Object -Last 1).FullName
    cmake -S obs-plugin -B build -A x64 -DCMAKE_PREFIX_PATH="C:\src\obs-sdk;$deps" -DFFMPEG_ROOT="$deps"
    cmake --build build --config RelWithDebInfo
    ctest --test-dir build -C RelWithDebInfo

For the tests, add `$deps\bin` to PATH so the FFmpeg DLLs are found.

Install for all users (administrator PowerShell, OBS closed):

    cmake --install build --config RelWithDebInfo --prefix "$env:ProgramData\obs-studio\plugins"

This produces the OBS 33 layout:

    C:\ProgramData\obs-studio\plugins\mobile-usb-camera\mobile-usb-camera.dll
    C:\ProgramData\obs-studio\plugins\mobile-usb-camera\data\locale\en-US.ini

OBS 32 and older expect the DLL under `mobile-usb-camera\bin\64bit\` instead.

If a step fails, keep the first error message; the libobs SDK export and the
dependency paths are the parts most likely to need adjustment.

## Linux (what was actually tested, Ubuntu 24.04)

    sudo apt install cmake g++ libobs-dev libsimde-dev libavcodec-dev libavutil-dev libswscale-dev
    cmake -S obs-plugin -B build -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build
    sudo cmake --install build

## Receiver tests only (no OBS)

    cmake -S obs-plugin -B build -DMUC_BUILD_PLUGIN=OFF

## Testing without a phone

Needs `ffmpeg` with libx264 on PATH:

    python tests/fake-phone.py

Then add the source in OBS, or run `python scripts/stream-recorder.py`.
