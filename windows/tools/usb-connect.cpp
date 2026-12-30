// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
//
// usb-connect.exe: a small window that keeps port 8554 forwarded to the phone.
// Looks for adb.exe and iproxy.exe next to itself, then on PATH.
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

namespace {

constexpr UINT WM_STATUS = WM_APP + 1;
constexpr int ID_GET_TOOL = 100;
constexpr int ID_FOLDER = 101;
const char* const TOOL_PAGE = "https://github.com/libimobiledevice-win32/imobiledevice-net/releases/tag/v1.3.17";

struct Status {
    COLORREF color = RGB(245, 166, 35);
    std::string title = "Starting...";
    std::string detail;
};

std::mutex status_lock;
Status status;
HWND window;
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

void show(COLORREF color, const std::string& title, const std::string& detail)
{
    {
        std::lock_guard<std::mutex> guard(status_lock);
        status = {color, title, detail};
    }
    PostMessageA(window, WM_STATUS, 0, 0);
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
    for (;; Sleep(2000)) {
        const std::string adb = find_tool("adb.exe");
        const std::string iproxy = find_tool("iproxy.exe");
        const std::string list_iphones = find_tool("idevice_id.exe");
        if (adb.empty() && iproxy.empty()) {
            show(red, "Phone tool missing",
                 "iPhone: click \"Get iPhone tool\", then extract all files into \"Open folder\".");
            continue;
        }
        std::string problem;
        const std::string serial = adb.empty() ? "" : android_serial(run("\"" + adb + "\" devices"), problem);
        const bool proxy_alive = proxy.hProcess && WaitForSingleObject(proxy.hProcess, 0) == WAIT_TIMEOUT;
        if (!serial.empty()) {
            if (proxy_alive) TerminateProcess(proxy.hProcess, 0); // Frees the port for adb.
            run("\"" + adb + "\" -s " + serial + " forward tcp:8554 tcp:8554");
            show(green, "Android phone connected", "Tap START on the phone, then check OBS.");
        } else if (!iproxy.empty()) {
            if (!proxy_alive) {
                if (proxy.hProcess) {
                    CloseHandle(proxy.hProcess);
                    CloseHandle(proxy.hThread);
                    proxy = {};
                }
                if (!adb.empty()) run("\"" + adb + "\" forward --remove tcp:8554");
                if (start("\"" + iproxy + "\" 8554 8554", proxy, nullptr))
                    AssignProcessToJobObject(job, proxy.hProcess);
                else {
                    show(red, "iPhone tool did not start", "Extract ALL files from the download, not only iproxy.exe.");
                    continue;
                }
                Sleep(500);
            }
            if (proxy.hProcess && WaitForSingleObject(proxy.hProcess, 0) != WAIT_TIMEOUT)
                show(red, "iPhone tool stopped", "Port 8554 may be in use, or some tool files are missing.");
            else if (!list_iphones.empty() &&
                     run("\"" + list_iphones + "\" -l").find_first_not_of(" \r\n") == std::string::npos)
                show(orange, "No iPhone found", "Plug in the cable, unlock the iPhone and tap Trust.");
            else
                show(green, "USB link ready", "Tap the red button on the iPhone, then check OBS.");
        } else {
            show(orange, "Waiting for Android phone",
                 problem.empty() ? "Plug it in and turn on USB debugging." : problem);
        }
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
        if (LOWORD(wparam) == ID_GET_TOOL) ShellExecuteA(target, "open", TOOL_PAGE, nullptr, nullptr, SW_SHOWNORMAL);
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
    button(window, "Get iPhone tool", ID_GET_TOOL, 24, face);
    button(window, "Open folder", ID_FOLDER, 236, face);
    ShowWindow(window, show_state);
    std::thread(watch).detach();

    MSG message;
    while (GetMessageA(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    return 0;
}
