#!/bin/sh
# Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
# Cross-builds the Windows plugin, usb-connect.exe and the installer with MinGW.
# usage: build-from-linux.sh OBS_BIN_DIR OBS_SOURCE_DIR FFMPEG8_INCLUDE_DIR OUT_DIR [IPHONE_TOOLS_DIR]
#   IPHONE_TOOLS_DIR  optional: iproxy.exe, idevice_id.exe and their DLLs to bundle
#   OBS_BIN_DIR     bin/64bit from the official OBS Windows zip
#   OBS_SOURCE_DIR  obs-studio checkout of the same tag
# Needs: mingw-w64, mingw-w64-tools, nsis, libsimde-dev.
set -eu
obs_bin=$(realpath "$1"); obs_src=$(realpath "$2"); ffmpeg=$(realpath "$3"); mkdir -p "$4"; out=$(realpath "$4")
iphone=${5:+$(realpath "$5")}
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
cxx=x86_64-w64-mingw32-g++-posix

for dll in obs avcodec-62 avutil-60 swscale-9; do
    (cd "$work" && gendef "$obs_bin/$dll.dll" >/dev/null 2>&1 &&
        x86_64-w64-mingw32-dlltool -d "$dll.def" -D "$dll.dll" -l "lib$dll.dll.a")
done
mkdir -p "$work/inc"
cp -r /usr/include/simde "$work/inc/"
printf '#pragma once\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n' > "$work/inc/obsconfig.h"

cd "$root"
$cxx -std=c++17 -O2 -s -shared -DNOMINMAX -DWIN32_LEAN_AND_MEAN \
    -I"$obs_src/libobs" -I"$work/inc" -I"$ffmpeg" -Iobs-plugin/src -Iprotocol \
    obs-plugin/src/plugin.cpp obs-plugin/src/usb_camera_source.cpp obs-plugin/src/stream_config.cpp \
    obs-plugin/src/core/socket.cpp obs-plugin/src/core/packet_client.cpp obs-plugin/src/core/h264_decoder.cpp \
    protocol/packet_header.cpp -o "$out/mobile-usb-camera.dll" \
    -L"$work" -lobs -lavcodec-62 -lavutil-60 -lswscale-9 -lws2_32 -static-libgcc -static-libstdc++ \
    -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic
echo '1 ICON "windows/app.ico"' > "$work/icon.rc"
x86_64-w64-mingw32-windres -I. "$work/icon.rc" -O coff -o "$work/icon.o"
$cxx -std=c++17 -O2 -s -static -mwindows windows/tools/usb-connect.cpp "$work/icon.o" -o "$out/usb-connect.exe" -lgdi32 -lshell32 -lsetupapi -lws2_32
makensis -V2 ${iphone:+-DIPHONE_DIR="$iphone"} -DDLL="$out/mobile-usb-camera.dll" -DCONNECT="$out/usb-connect.exe" \
    -DOUT="$out/MobileUSBCamera-Setup.exe" windows/installer/setup.nsi
rm -rf "$work"
