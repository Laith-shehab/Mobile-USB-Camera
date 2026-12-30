; Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
; Build: makensis -DDLL=<plugin dll> -DCONNECT=<usb-connect.exe> -DOUT=<setup exe> setup.nsi
Unicode true
VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "Mobile USB Camera for OBS"
VIAddVersionKey "CompanyName" "Laith Shehab"
VIAddVersionKey "LegalCopyright" "Copyright (c) 2026 Laith Shehab"
VIAddVersionKey "FileDescription" "Mobile USB Camera setup, made by Laith Shehab"
VIAddVersionKey "FileVersion" "1.0.0.0"
BrandingText "Made by Laith Shehab"
!include "MUI2.nsh"
!include "x64.nsh"
!define MUI_ICON "..\app.ico"
!define MUI_UNICON "..\app.ico"

Name "Mobile USB Camera for OBS"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES64\Mobile USB Camera"
RequestExecutionLevel admin

!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\MobileUSBCamera"

!define MUI_WELCOMEPAGE_TEXT "Mobile USB Camera, made by Laith Shehab.$\r$\n$\r$\nThis installs the OBS plugin and the USB connect tool.$\r$\n$\r$\nRequires 64-bit OBS Studio 33 or newer. Close OBS before continuing."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section
    SetRegView 64
    SetShellVarContext all ; $APPDATA is then C:\ProgramData
    SetOutPath "$APPDATA\obs-studio\plugins\mobile-usb-camera"
    File "/oname=mobile-usb-camera.dll" "${DLL}"
    SetOutPath "$APPDATA\obs-studio\plugins\mobile-usb-camera\data\locale"
    File "..\..\obs-plugin\data\locale\en-US.ini"

    SetOutPath "$INSTDIR"
    File "/oname=usb-connect.exe" "${CONNECT}"
    File "/oname=README.txt" "..\README.md"
    File "/oname=LICENSE.txt" "..\..\LICENSE"
    !ifdef IPHONE_DIR
    File "${IPHONE_DIR}/iproxy.exe"
    File "${IPHONE_DIR}/idevice_id.exe"
    File "${IPHONE_DIR}/getopt.dll"
    File "${IPHONE_DIR}/imobiledevice.dll"
    File "${IPHONE_DIR}/libcrypto-1_1-x64.dll"
    File "${IPHONE_DIR}/libssl-1_1-x64.dll"
    File "${IPHONE_DIR}/plist.dll"
    File "${IPHONE_DIR}/usbmuxd.dll"
    File "${IPHONE_DIR}/vcruntime140.dll"
    File "THIRD-PARTY.txt"
    !endif
    WriteUninstaller "$INSTDIR\uninstall.exe"
    CreateShortcut "$SMPROGRAMS\Mobile USB Camera - Connect phone.lnk" "$INSTDIR\usb-connect.exe"
    CreateShortcut "$DESKTOP\Connect phone to OBS.lnk" "$INSTDIR\usb-connect.exe"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "Mobile USB Camera for OBS"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "Laith Shehab"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
SectionEnd

Section "Uninstall"
    SetRegView 64
    SetShellVarContext all
    Delete "$APPDATA\obs-studio\plugins\mobile-usb-camera\mobile-usb-camera.dll"
    Delete "$APPDATA\obs-studio\plugins\mobile-usb-camera\data\locale\en-US.ini"
    RMDir "$APPDATA\obs-studio\plugins\mobile-usb-camera\data\locale"
    RMDir "$APPDATA\obs-studio\plugins\mobile-usb-camera\data"
    RMDir "$APPDATA\obs-studio\plugins\mobile-usb-camera"
    Delete "$SMPROGRAMS\Mobile USB Camera - Connect phone.lnk"
    Delete "$DESKTOP\Connect phone to OBS.lnk"
    ; adb.exe or iproxy.exe copied here by the user are left alone.
    Delete "$INSTDIR\usb-connect.exe"
    Delete "$INSTDIR\README.txt"
    Delete "$INSTDIR\LICENSE.txt"
    Delete "$INSTDIR\iproxy.exe"
    Delete "$INSTDIR\idevice_id.exe"
    Delete "$INSTDIR\getopt.dll"
    Delete "$INSTDIR\imobiledevice.dll"
    Delete "$INSTDIR\libcrypto-1_1-x64.dll"
    Delete "$INSTDIR\libssl-1_1-x64.dll"
    Delete "$INSTDIR\plist.dll"
    Delete "$INSTDIR\usbmuxd.dll"
    Delete "$INSTDIR\vcruntime140.dll"
    Delete "$INSTDIR\THIRD-PARTY.txt"
    Delete "$INSTDIR\uninstall.exe"
    RMDir "$INSTDIR"
    DeleteRegKey HKLM "${UNINSTALL_KEY}"
SectionEnd
