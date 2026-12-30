#!/bin/sh
# Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
# Builds the OBS plugin on Linux and installs it for the current user.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
if command -v apt-get >/dev/null 2>&1; then
    sudo apt-get update
    sudo apt-get install -y build-essential cmake pkg-config libobs-dev \
        libavcodec-dev libavutil-dev libswscale-dev adb usbmuxd libusbmuxd-tools python3
else
    echo "Install these first: cmake, a C++ compiler, libobs and FFmpeg headers, adb, usbmuxd, iproxy."
fi
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
cmake -S "$root/obs-plugin" -B "$build" -DCMAKE_BUILD_TYPE=Release -DMUC_BUILD_TESTS=OFF
cmake --build "$build" --parallel
plugin=$(find "$build" -name 'mobile-usb-camera.so' | head -n 1)
target="$HOME/.config/obs-studio/plugins/mobile-usb-camera"
mkdir -p "$target/bin/64bit" "$target/data/locale"
cp "$plugin" "$target/bin/64bit/"
cp "$root/obs-plugin/data/locale/en-US.ini" "$target/data/locale/"
echo
echo "Installed. Now run:  python3 $root/scripts/usb-connect.py"
echo "Then open OBS and add the source \"Mobile USB Camera\"."
