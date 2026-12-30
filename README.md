# Mobile USB Camera for OBS

Made by **Laith Shehab**.

Use an iPhone or Android phone as a webcam and microphone in OBS over a USB cable.
No watermark, no Wi-Fi.

**Status: early test version.** The Windows plugin was tested with a simulated phone,
not on real Windows with a real phone.

## Install
1. Get the files from **Releases** on this page.
2. Windows: close OBS (33 or newer), then use the manual ZIP (follow INSTALL.txt) or the Setup.exe.
   The .exe is not code-signed, so Windows may warn about it.
3. Android: install the .apk and turn on USB debugging.
   iPhone: install the .ipa with Sideloadly (a free Apple ID works for 7 days).
4. Connect: `adb forward tcp:8554 tcp:8554` (Android) or `iproxy 8554 8554` (iPhone).
5. Start the phone app and add the **Mobile USB Camera** source in OBS.

Found a problem? Open an Issue.

## License
The source code here (the OBS plugin, protocol and Windows tools) is GPL-2.0-or-later.
The phone apps are closed source. Copyright (c) 2026 Laith Shehab.
