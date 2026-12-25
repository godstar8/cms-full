#include "cms/Net.h"
#include "cms/Log.h"

#include <atomic>

#pragma comment(lib, "ws2_32.lib")

namespace cms {
namespace {
std::atomic<int> g_netRefs{0};
}

bool NetInit() {
    if (g_netRefs.fetch_add(1) == 0) {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            g_netRefs.fetch_sub(1);
            return false;
        }
    }
    return true;
}

void NetShutdown() {
    if (g_netRefs.fetch_sub(1) == 1) {
        WSACleanup();
    }
}

TcpSocket::TcpSocket() = default;
TcpSocket::TcpSocket(SOCKET s) : sock_(s) {}
TcpSocket::~TcpSocket() { Close(); }

TcpSocket::TcpSocket(TcpSocket&& other) noexcept : sock_(other.sock_) {
    other.sock_ = INVALID_SOCKET;
}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept {
    if (this != &other) {
        Close();
        sock_ = other.sock_;
        other.sock_ = INVALID_SOCKET;
    }
    return *this;
}

bool TcpSocket::Connect(const std::string& host, uint16_t port, int timeoutMs) {
    Close();
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* res = nullptr;
    char portStr[16];
    sprintf_s(portStr, "%u", port);
    if (getaddrinfo(host.c_str(), portStr, &hints, &res) != 0 || !res) return false;

    sock_ = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock_ == INVALID_SOCKET) {
        freeaddrinfo(res);
        return false;
    }

    u_long nb = 1;
    ioctlsocket(sock_, FIONBIO, &nb);
    int rc = connect(sock_, res->ai_addr, static_cast<int>(res->ai_addrlen));
    freeaddrinfo(res);
    if (rc == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK) {
        Close();
        return false;
    }
    fd_set wset, eset;
    FD_ZERO(&wset);
    FD_ZERO(&eset);
    FD_SET(sock_, &wset);
    FD_SET(sock_, &eset);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    rc = select(0, nullptr, &wset, &eset, &tv);
    if (rc <= 0 || FD_ISSET(sock_, &eset)) {
        Close();
        return false;
    }
    nb = 0;
    ioctlsocket(sock_, FIONBIO, &nb);
    SetNoDelay(true);
    return true;
}

bool TcpSocket::Listen(uint16_t port, int backlog) {
    Close();
    sock_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock_ == INVALID_SOCKET) return false;
    BOOL yes = TRUE;
    setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&yes), sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(sock_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        Close();
        return false;
    }
    if (listen(sock_, backlog) != 0) {
        Close();
        return false;
    }
    return true;
}

TcpSocket TcpSocket::Accept(std::string* peerIp) {
    sockaddr_in addr{};
    int len = sizeof(addr);
    SOCKET s = accept(sock_, reinterpret_cast<sockaddr*>(&addr), &len);
    if (s == INVALID_SOCKET) return TcpSocket();
    if (peerIp) {
        char buf[64]{};
        inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf));
        *peerIp = buf;
    }
    TcpSocket client(s);
    client.SetNoDelay(true);
    return client;
}

bool TcpSocket::SendAll(const void* data, int len) {
    const char* p = static_cast<const char*>(data);
    int sent = 0;
    while (sent < len) {
        int n = send(sock_, p + sent, len - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    return true;
}

int TcpSocket::RecvSome(void* data, int len) {
    return recv(sock_, static_cast<char*>(data), len, 0);
}

bool TcpSocket::RecvAll(void* data, int len) {
    char* p = static_cast<char*>(data);
    int got = 0;
    while (got < len) {
        int n = recv(sock_, p + got, len - got, 0);
        if (n <= 0) return false;
        got += n;
    }
    return true;
}

void TcpSocket::Close() {
    if (sock_ != INVALID_SOCKET) {
        shutdown(sock_, SD_BOTH);
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
}

void TcpSocket::SetNoDelay(bool enable) {
    BOOL v = enable ? TRUE : FALSE;
    setsockopt(sock_, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&v), sizeof(v));
}

void TcpSocket::SetTimeout(int recvMs, int sendMs) {
    DWORD r = static_cast<DWORD>(recvMs);
    DWORD s = static_cast<DWORD>(sendMs);
    setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&r), sizeof(r));
    setsockopt(sock_, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&s), sizeof(s));
}

void TcpSocket::SetNonBlocking(bool enable) {
    u_long nb = enable ? 1 : 0;
    ioctlsocket(sock_, FIONBIO, &nb);
}

UdpSocket::UdpSocket() = default;
UdpSocket::~UdpSocket() { Close(); }

bool UdpSocket::Bind(uint16_t port) {
    Close();
    sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_ == INVALID_SOCKET) return false;
    BOOL yes = TRUE;
    setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&yes), sizeof(yes));
    int buf = 4 * 1024 * 1024;
    setsockopt(sock_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<char*>(&buf), sizeof(buf));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(sock_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        Close();
        return false;
    }
    sockaddr_in local{};
    int len = sizeof(local);
    getsockname(sock_, reinterpret_cast<sockaddr*>(&local), &len);
    localPort_ = ntohs(local.sin_port);
    return true;
}

bool UdpSocket::SendTo(const std::string& host, uint16_t port, const void* data, int len) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
    int n = sendto(sock_, static_cast<const char*>(data), len, 0, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    return n == len;
}

int UdpSocket::RecvFrom(void* data, int len, std::string* fromHost, uint16_t* fromPort) {
    sockaddr_in addr{};
    int alen = sizeof(addr);
    int n = recvfrom(sock_, static_cast<char*>(data), len, 0, reinterpret_cast<sockaddr*>(&addr), &alen);
    if (n > 0) {
        if (fromHost) {
            char buf[64]{};
            inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf));
            *fromHost = buf;
        }
        if (fromPort) *fromPort = ntohs(addr.sin_port);
    }
    return n;
}

void UdpSocket::Close() {
    if (sock_ != INVALID_SOCKET) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
}

void UdpSocket::SetTimeout(int recvMs) {
    DWORD r = static_cast<DWORD>(recvMs);
    setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&r), sizeof(r));
}

}  // namespace cms
