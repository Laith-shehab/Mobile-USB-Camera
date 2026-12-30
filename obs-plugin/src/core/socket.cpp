// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
#include "socket.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace muc {
namespace {

#ifdef _WIN32
using Native = SOCKET;
bool would_block() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
constexpr int kSendFlags = 0;
#else
using Native = int;
bool would_block() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS || errno == EINTR; }
constexpr int kSendFlags = MSG_NOSIGNAL; // A closed peer must not raise SIGPIPE inside OBS.
#endif

Native native(std::intptr_t handle) { return static_cast<Native>(handle); }

} // namespace

Socket::Socket()
{
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data); // Reference counted; paired with WSACleanup.
#endif
}

Socket::~Socket()
{
    close();
#ifdef _WIN32
    WSACleanup();
#endif
}

void Socket::close()
{
    if (handle_ == -1) return;
    // shutdown() ends the connection even if another process holds a copy of
    // the descriptor; close() alone would leave the phone waiting.
#ifdef _WIN32
    shutdown(native(handle_), SD_BOTH);
    closesocket(native(handle_));
#else
    ::shutdown(native(handle_), SHUT_RDWR);
    ::close(native(handle_));
#endif
    handle_ = -1;
}

// select() on Windows and poll() elsewhere: POSIX select() is unsafe once a
// process such as OBS holds more than FD_SETSIZE descriptors.
bool Socket::wait(bool for_write, int timeout_ms)
{
#ifdef _WIN32
    fd_set ready, failed;
    FD_ZERO(&ready);
    FD_ZERO(&failed);
    FD_SET(native(handle_), &ready);
    FD_SET(native(handle_), &failed);
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    return select(0, for_write ? nullptr : &ready, for_write ? &ready : nullptr, &failed, &tv) > 0;
#else
    pollfd item{native(handle_), static_cast<short>(for_write ? POLLOUT : POLLIN), 0};
    return ::poll(&item, 1, timeout_ms) > 0;
#endif
}

bool Socket::connect_to(const std::string& host, std::uint16_t port, int timeout_ms)
{
    close();
    sockaddr_in address{};
    if (inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1) return false;
    const Native s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#ifdef _WIN32
    if (s == INVALID_SOCKET) return false;
    // OBS starts helper processes (the recording muxer); they must not inherit this.
    SetHandleInformation(reinterpret_cast<HANDLE>(s), HANDLE_FLAG_INHERIT, 0);
    u_long nonblocking = 1;
    ioctlsocket(s, FIONBIO, &nonblocking);
#else
    if (s < 0) return false;
    // OBS starts helper processes (the recording muxer); they must not inherit this.
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    handle_ = static_cast<std::intptr_t>(s);

    const int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));

    address.sin_family = AF_INET;
    address.sin_port = htons(port);

    if (::connect(s, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        if (!would_block() || !wait(true, timeout_ms)) {
            close();
            return false;
        }
        int error = 0;
        socklen_t length = sizeof(error);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) != 0 || error != 0) {
            close();
            return false;
        }
    }
    return true;
}

int Socket::receive(std::uint8_t* out, std::size_t capacity, int timeout_ms)
{
    if (handle_ == -1) return -1;
    if (!wait(false, timeout_ms)) return 0;
    const int chunk = static_cast<int>(capacity > 262144 ? 262144 : capacity);
    const auto count = ::recv(native(handle_), reinterpret_cast<char*>(out), chunk, 0);
    if (count > 0) return static_cast<int>(count);
    return (count < 0 && would_block()) ? 0 : -1;
}

bool Socket::send_all(const std::uint8_t* data, std::size_t size, int timeout_ms)
{
    std::size_t sent = 0;
    while (sent < size) {
        if (handle_ == -1 || !wait(true, timeout_ms)) return false;
        const auto count = ::send(native(handle_), reinterpret_cast<const char*>(data + sent),
                                  static_cast<int>(size - sent), kSendFlags);
        if (count > 0) sent += static_cast<std::size_t>(count);
        else if (!would_block()) return false;
    }
    return true;
}

} // namespace muc
