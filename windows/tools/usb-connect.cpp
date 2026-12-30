// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// usb-connect.exe: a small window that keeps port 8554 forwarded to the phone.
// Looks for adb.exe and iproxy.exe next to itself, then on PATH.
#include <winsock2.h>
#include <windows.h>
#include <setupapi.h>
#include <shellapi.h>

#include "diagnose.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

namespace {

constexpr UINT WM_STATUS = WM_APP + 1;
constexpr int ID_FOLDER = 101;

struct Status {
    COLORREF color = RGB(245, 166, 35);
    std::string title = "Starting...";
    std::string detail;
};

std::mutex status_lock;
Status status;
HWND window;
HWND port_box;
std::atomic<int> port{8554};
constexpr int ID_PORT = 102;
const char* const SETTINGS_KEY = "Software\\MobileUSBCamera";
int dpi = 96;

int px(int value) { return MulDiv(value, dpi, 96); }

std::string own_folder()
{
    char own[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, own, MAX_PATH);
    const std::string path(own);
    return path.substr(0, path.find_last_of("\\/") + 1);
}

std::string find_tool(const char* name)
{
    const std::string local = own_folder() + name;
    if (GetFileAttributesA(local.c_str()) != INVALID_FILE_ATTRIBUTES) return local;
    char found[MAX_PATH] = {};
    return SearchPathA(nullptr, name, nullptr, MAX_PATH, found, nullptr) ? std::string(found) : std::string();
}

// Starts a command without a console window, optionally capturing its output.
bool start(const std::string& command, PROCESS_INFORMATION& process, HANDLE output)
{
    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    if (output) {
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = output;
        startup.hStdError = output;
    }
    std::string mutable_command = command;
    return CreateProcessA(nullptr, &mutable_command[0], nullptr, nullptr, output != nullptr, CREATE_NO_WINDOW,
                          nullptr, nullptr, &startup, &process) != 0;
}

// Output goes through a temporary file so a full pipe can never block adb.
std::string run(const std::string& command)
{
    char directory[MAX_PATH], path[MAX_PATH];
    GetTempPathA(MAX_PATH, directory);
    GetTempFileNameA(directory, "muc", 0, path);
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_TEMPORARY, nullptr);
    std::string text;
    PROCESS_INFORMATION process{};
    if (file != INVALID_HANDLE_VALUE && start(command, process, file)) {
        WaitForSingleObject(process.hProcess, 20000);
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
    }
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (FILE* input = std::fopen(path, "rb")) {
        char buffer[512];
        for (std::size_t n; (n = std::fread(buffer, 1, sizeof(buffer), input)) > 0;) text.append(buffer, n);
        std::fclose(input);
    }
    DeleteFileA(path);
    return text;
}

// First serial that `adb devices` lists as ready. Sets `problem` otherwise.
std::string android_serial(const std::string& listing, std::string& problem)
{
    std::size_t begin = 0;
    while (begin < listing.size()) {
        std::size_t end = listing.find('\n', begin);
        if (end == std::string::npos) end = listing.size();
        const std::string line = listing.substr(begin, end - begin);
        begin = end + 1;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string state = line.substr(tab + 1, line.find_last_not_of("\r ") - tab);
        if (state == "device") return line.substr(0, tab);
        problem = state == "unauthorized" ? "Accept the USB debugging prompt on the Android phone."
                                          : "adb reports the phone as " + state + ".";
    }
    return {};
}

// idevice_id prints one identifier per line; error messages contain spaces.
bool lists_a_device(const std::string& listing)
{
    std::size_t length = 0;
    bool spaced = false;
    for (const char c : listing + "\n") {
        if (c == '\n') {
            if (!spaced && length >= 24) return true;
            length = 0;
            spaced = false;
        } else if (c == ' ') {
            spaced = true;
        } else if (c != '\r') {
            ++length;
        }
    }
    return false;
}

void show(COLORREF color, const std::string& title, const std::string& detail)
{
    {
        std::lock_guard<std::mutex> guard(status_lock);
        status = {color, title, detail};
    }
    PostMessageA(window, WM_STATUS, 0, 0);
}

// Apple's service (from iTunes or Apple Devices) listens on this local port.
bool apple_service_answers()
{
    const SOCKET socket_handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket_handle == INVALID_SOCKET) return false;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(27015);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const bool ok = connect(socket_handle, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    closesocket(socket_handle);
    return ok;
}

// Looks at the USB devices Windows sees, even ones without a working driver.
void scan_usb(bool& apple, bool& android)
{
    static const char* const ANDROID_MAKERS[] = {"VID_18D1", "VID_04E8", "VID_2717", "VID_12D1", "VID_22D9",
                                                 "VID_2A70", "VID_2D95", "VID_0BB4", "VID_22B8", "VID_0FCE"};
    apple = android = false;
    HDEVINFO devices = SetupDiGetClassDevsA(nullptr, "USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (devices == INVALID_HANDLE_VALUE) return;
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    for (DWORD index = 0; SetupDiEnumDeviceInfo(devices, index, &device); ++index) {
        char id[256] = {};
        if (!SetupDiGetDeviceInstanceIdA(devices, &device, id, sizeof(id) - 1, nullptr)) continue;
        const std::string value(id);
        if (value.find("VID_05AC&PID_12") != std::string::npos) apple = true; // iPhone and iPad
        for (const char* maker : ANDROID_MAKERS)
            if (value.find(maker) != std::string::npos) android = true;
    }
    SetupDiDestroyDeviceInfoList(devices);
}

void watch()
{
    const COLORREF green = RGB(46, 204, 113), orange = RGB(245, 166, 35), red = RGB(229, 56, 59);
    // Children (iproxy) end with this program because the job closes with it.
    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    PROCESS_INFORMATION proxy{};
    int used_port = 0;
    for (;; Sleep(2000)) {
        const std::string number = std::to_string(port.load());
        if (used_port != port.load()) {
            // A new port needs a new tunnel.
            if (proxy.hProcess) {
                TerminateProcess(proxy.hProcess, 0);
                WaitForSingleObject(proxy.hProcess, 2000);
            }
            used_port = port.load();
        }
        const std::string adb = find_tool("adb.exe");
        const std::string iproxy = find_tool("iproxy.exe");
        const std::string list_iphones = find_tool("idevice_id.exe");
        muc::Facts facts;
        facts.adb_tool = !adb.empty();
        facts.iproxy_tool = !iproxy.empty();
        facts.can_list_iphone = !list_iphones.empty();
        scan_usb(facts.apple_usb, facts.android_usb);
        const std::string serial =
            adb.empty() ? "" : android_serial(run("\"" + adb + "\" devices"), facts.adb_problem);
        facts.android_ready = !serial.empty();
        const bool proxy_alive = proxy.hProcess && WaitForSingleObject(proxy.hProcess, 0) == WAIT_TIMEOUT;
        std::string tunnel_problem;
        if (facts.android_ready) {
            if (proxy_alive) TerminateProcess(proxy.hProcess, 0); // Frees the port for adb.
            run("\"" + adb + "\" -s " + serial + " forward tcp:" + number + " tcp:" + number);
        } else if (facts.iproxy_tool) {
            facts.apple_service = apple_service_answers();
            if (!proxy_alive) {
                if (proxy.hProcess) {
                    CloseHandle(proxy.hProcess);
                    CloseHandle(proxy.hThread);
                    proxy = {};
                }
                if (!adb.empty()) run("\"" + adb + "\" forward --remove tcp:" + number);
                if (start("\"" + iproxy + "\" " + number + " " + number, proxy, nullptr))
                    AssignProcessToJobObject(job, proxy.hProcess);
                else
                    tunnel_problem = "The iPhone tool did not start. Run the installer again.";
                Sleep(500);
            }
            if (proxy.hProcess && WaitForSingleObject(proxy.hProcess, 0) != WAIT_TIMEOUT)
                tunnel_problem = "Port " + number + " may be in use. Try another port.";
            if (facts.can_list_iphone && facts.apple_service)
                facts.iphone_listed = lists_a_device(run("\"" + list_iphones + "\" -l"));
        }

        const muc::Advice advice = muc::diagnose(facts);
        if (!tunnel_problem.empty() && !facts.android_ready && (facts.apple_usb || facts.iphone_listed))
            show(red, "USB link failed", tunnel_problem);
        else
            show(advice.level == muc::Level::ok ? green : advice.level == muc::Level::wait ? orange : red,
                 advice.title, advice.detail);
    }
}

HFONT font(int size, int weight)
{
    return CreateFontA(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
}

void text(HDC dc, const std::string& value, int x, int y, int width, int height, int size, int weight,
          COLORREF color)
{
    HFONT face = font(size, weight);
    HGDIOBJ old = SelectObject(dc, face);
    SetTextColor(dc, color);
    RECT area{px(x), px(y), px(x + width), px(y + height)};
    DrawTextA(dc, value.c_str(), -1, &area, DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    DeleteObject(face);
}

void block(HDC dc, int left, int top, int right, int bottom, COLORREF color, int round)
{
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, px(left), px(top), px(right), px(bottom), px(round), px(round));
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(brush);
}

void paint(HDC dc)
{
    Status now;
    {
        std::lock_guard<std::mutex> guard(status_lock);
        now = status;
    }
    SetBkMode(dc, TRANSPARENT);
    block(dc, -20, -20, 500, 520, RGB(14, 30, 66), 1);
    text(dc, "Mobile USB Camera", 24, 20, 400, 36, 24, FW_BOLD, RGB(255, 255, 255));
    text(dc, "by Laith Shehab", 24, 54, 400, 22, 14, FW_NORMAL, RGB(150, 190, 235));

    block(dc, 24, 92, 436, 200, RGB(28, 48, 92), 18);
    block(dc, 44, 112, 60, 128, now.color, 16);
    text(dc, now.title, 74, 106, 340, 30, 19, FW_SEMIBOLD, RGB(255, 255, 255));
    text(dc, now.detail, 44, 142, 372, 52, 14, FW_NORMAL, RGB(205, 218, 240));

    text(dc, "1.  Plug the phone into this PC\n2.  Open the app and tap Start\n"
             "3.  In OBS add the source \"Mobile USB Camera\"",
         24, 220, 412, 80, 15, FW_NORMAL, RGB(225, 233, 248));
    text(dc, "USB port:", 250, 346, 80, 22, 14, FW_NORMAL, RGB(225, 233, 248));
    text(dc, "Keep this window open (you can minimize it).", 24, 304, 412, 22, 13, FW_NORMAL,
         RGB(150, 170, 205));
}

void button(HWND parent, const char* label, int id, int x, HFONT face)
{
    HWND control = CreateWindowA("BUTTON", label, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, px(x), px(338), px(200),
                                 px(36), parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageA(control, WM_SETFONT, reinterpret_cast<WPARAM>(face), TRUE);
}

LRESULT CALLBACK handle(HWND target, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_STATUS:
        InvalidateRect(target, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(target); // Leaving the port box applies it.
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC screen = BeginPaint(target, &ps);
        RECT area;
        GetClientRect(target, &area);
        HDC memory = CreateCompatibleDC(screen);
        HBITMAP bitmap = CreateCompatibleBitmap(screen, area.right, area.bottom);
        HGDIOBJ old = SelectObject(memory, bitmap);
        paint(memory);
        BitBlt(screen, 0, 0, area.right, area.bottom, memory, 0, 0, SRCCOPY);
        SelectObject(memory, old);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(target, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == ID_PORT && HIWORD(wparam) == EN_KILLFOCUS) {
            char value[8] = {};
            GetWindowTextA(port_box, value, sizeof(value));
            const int chosen = std::atoi(value);
            if (chosen >= 1024 && chosen <= 65535) {
                const DWORD stored = static_cast<DWORD>(chosen);
                port = chosen;
                RegSetKeyValueA(HKEY_CURRENT_USER, SETTINGS_KEY, "Port", REG_DWORD, &stored, sizeof(stored));
            }
            SetWindowTextA(port_box, std::to_string(port.load()).c_str());
        }
        if (LOWORD(wparam) == ID_FOLDER)
            ShellExecuteA(target, "open", own_folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(target, message, wparam, lparam);
}

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show_state)
{
    // A second copy would fight the first one for port 8554.
    CreateMutexA(nullptr, FALSE, "MobileUSBCameraConnect");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    SetProcessDPIAware();
    WSADATA sockets;
    WSAStartup(MAKEWORD(2, 2), &sockets); // For the Apple service check.
    HDC screen = GetDC(nullptr);
    dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);

    WNDCLASSA type{};
    type.lpfnWndProc = handle;
    type.hInstance = instance;
    type.lpszClassName = "MobileUSBCamera";
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.hIcon = LoadIconA(instance, MAKEINTRESOURCEA(1));
    RegisterClassA(&type);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT size{0, 0, px(460), px(394)};
    AdjustWindowRect(&size, style, FALSE);
    window = CreateWindowA("MobileUSBCamera", "Mobile USB Camera", style, CW_USEDEFAULT, CW_USEDEFAULT,
                           size.right - size.left, size.bottom - size.top, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    HFONT face = font(14, FW_NORMAL);
    button(window, "Open folder", ID_FOLDER, 24, face);
    DWORD stored = 0, stored_size = sizeof(stored);
    if (RegGetValueA(HKEY_CURRENT_USER, SETTINGS_KEY, "Port", RRF_RT_REG_DWORD, nullptr, &stored, &stored_size) ==
            ERROR_SUCCESS && stored >= 1024 && stored <= 65535)
        port = static_cast<int>(stored);
    port_box = CreateWindowA("EDIT", std::to_string(port.load()).c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
                             px(336), px(344), px(100), px(26), window,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_PORT)), nullptr, nullptr);
    SendMessageA(port_box, WM_SETFONT, reinterpret_cast<WPARAM>(face), TRUE);
    SendMessageA(port_box, EM_SETLIMITTEXT, 5, 0);
    ShowWindow(window, show_state);
    std::thread(watch).detach();

    MSG message;
    while (GetMessageA(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    return 0;
}
