# Windows receiver and OBS plugin

Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later

A native C++17 OBS source that shows the phone camera and microphone, with USB
forwarding and diagnostic scripts.

## Contents

| Path | Purpose |
|---|---|
| `obs-plugin/src/core/` | Sockets, reconnection, H.264 decoding, timestamps, queue (no OBS dependency) |
| `obs-plugin/src/usb_camera_source.cpp` | OBS video and audio source and its settings |
| `obs-plugin/src/stream_config.*` | Validates the phone's format announcement |
| `obs-plugin/src/plugin.cpp` | Module entry point |
| `obs-plugin/data/locale/en-US.ini` | UI text |
| `obs-plugin/tests/core_tests.cpp` | Unit tests |
| `obs-plugin/CMakeLists.txt` | Build and install rules |
| `protocol/` | Shared packet header and protocol document |
| `windows/tools/`, `windows/installer/` | `usb-connect.exe` and the setup program |
| `scripts/usb-connect.py` | adb / iproxy forwarding that survives replugging |
| `scripts/stream-recorder.py` | Records a phone's stream and reports faults |
| `tests/fake-phone.py` | Simulated phone for testing without hardware |
| `windows/README.md` | Installation, use, troubleshooting |
| `windows/BUILDING.md` | Building on Windows and Linux |

## What was tested

Linux (OBS 30.0.2, FFmpeg 6.1, simulated phone): real OBS recordings had picture
and sound; fragmented writes, five forced disconnects, a corrupt header,
mismatched clocks, port changes and the control commands behaved correctly.
`stream-recorder.py` and `usb-connect.py` (fake adb) were also run.

Windows parts, under Wine: the cross-built DLL loaded into the official OBS
33.0.3 `obs.dll` and delivered 720p video and audio; `usb-connect.exe` forwarded
with a fake adb; the installer installed and uninstalled its files.

## Not tested

- The OBS window on a real Windows PC. Wine is not Windows.
- Any phone. The Android and iPhone apps have not been compiled.
- The iPhone path of the USB tools.
- Latency, long sessions, 4K or 60 FPS, audio/video sync accuracy.

## Not implemented

- AAC, HEVC and any lossless codec. H.264 is lossy at every bitrate.
- Hardware decoding.
- Manual focus, exposure, ISO, shutter and white balance from OBS. Android also
  lacks zoom and torch.
- Filtering the phone apps' resolution list by what the device supports.
- Orientation lock and blackout screen modes.

## Phone fixes in this release (written, not compiled)

- Android: SPS/PPS before every keyframe, format announcement, one clock for
  audio and video, mute command, loopback-only listener, safer encoder shutdown.
- iPhone: microphone added to the session, real audio format reported, compile
  errors fixed, loopback-only listener, HEVC/AAC choices removed.

## License

GPL-2.0-or-later, because the plugin links against libobs. See `../LICENSE`.
