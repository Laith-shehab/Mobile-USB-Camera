# Mobile USB Camera for OBS

Made by **Laith Shehab**.

Use an iPhone or Android phone as a webcam and microphone in OBS over a USB cable or Wi-Fi.
No watermark.

**Status: early test version.** The Windows plugin was tested with a simulated phone,
not on real Windows with a real phone.

## What you need
- Windows with OBS 33 or newer (Linux: see `linux/README.md`). macOS is not supported yet.
- iPhone: iOS 15 or newer, and iTunes on Windows for the USB driver.
- Android: USB debugging turned on, and `adb.exe` from Google's platform-tools for USB.

## Install
1. Get the files from **Releases** on this page.
2. Windows: close OBS and run the Setup.exe. It is not code-signed, so Windows shows "Unknown publisher".
3. Android: install the .apk. iPhone: install the .ipa with Sideloadly (a free Apple ID works for 7 days).

## Connect with a USB cable
1. Plug in the phone and open **Connect phone to OBS** on the PC (Android: copy the adb files into its folder once).
2. Open the phone app and tap the start button.
3. In OBS add the source **Mobile USB Camera**. Leave "phone IP" empty.

## Connect with Wi-Fi
1. Put the phone and PC on the same network.
2. In the phone app turn on Wi-Fi, then tap start.
3. In the OBS source, type the phone IP, port and PIN shown on the phone.

Wi-Fi video is **not encrypted**. Use it only on a network you trust.

## Port
The default is 8554. If you change it, use the same number on the phone, in OBS and (for USB) in the PC window.

Found a problem? Open an Issue.

## Camera controls and messages

- **iPhone:** tap **Adjust camera** for zoom, exposure, focus and white balance.
- **Android:** while streaming, use **Adjust camera** for zoom, exposure, focus, white balance and light.
- **Black screen:** keeps streaming with the screen dimmed. Tap to wake.
- **Connect window:** says what is missing (iTunes, adb, driver, or the Trust tap).

Controls a camera does not support are hidden.

## License
The source code here (the OBS plugin, protocol and Windows tools) is GPL-2.0-or-later.
The phone apps are closed source. Copyright (c) 2026 Laith Shehab.
