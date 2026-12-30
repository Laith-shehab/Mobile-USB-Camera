# Using Mobile USB Camera on Windows

Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later

Install with `release/MobileUSBCamera-Setup.exe` and follow `START-HERE.md`.
It needs 64-bit OBS Studio 33 or newer and has not been tried on a real PC.

`usb-connect.exe` uses `adb.exe` or `iproxy.exe` from its own folder or PATH.
The Python scripts are optional and need Python 3.9 or newer. iPhone also needs
Apple's driver, installed with iTunes or Apple Devices.

In OBS add the source **Mobile USB Camera**. Only one program can receive from
the phone at a time.

The source's settings show the connection status. Press **Refresh status** to
update it.

Only one program can receive from the phone at a time.

## Settings

| Setting | Meaning |
|---|---|
| Local TCP port | Must match `usb-connect.py --port` (default 8554) |
| Audio format if not announced | Used only when the phone sends no configuration |
| Low latency | Shows frames as they arrive instead of buffering |
| Phone controls | Only what the phone reports; press **Send to phone** |

Resolution, frame rate, bitrate and audio format are chosen in the phone app.

## Troubleshooting

First record what the phone sends (disable the OBS source meanwhile):

    python scripts\stream-recorder.py --seconds 15

Read `recording\report.txt`. Plugin messages are in the OBS log (Help > Log
Files), prefixed `[mobile-usb-camera]`.

| Symptom | Check |
|---|---|
| "Nothing is listening on port" | `usb-connect` is not running or not forwarding |
| "Waiting for the phone app" | Start streaming in the app; keep it in the foreground |
| "Keyframes arrive without SPS/PPS" | Phone app fault, update the phone app |
| No sound | Audio format setting, app microphone permission, OBS mixer mute |
| Port in use | Another program uses 8554 (RTSP servers do); pick another with `--port` |
| Plugin not listed | DLL location below; OBS Safe Mode loads no third-party plugins |
| Out of sync | Adjust **Sync Offset** in OBS Advanced Audio Properties |
