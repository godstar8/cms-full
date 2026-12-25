#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <winsock2.h>
#include <ws2tcpip.h>

namespace cms {

bool NetInit();
void NetShutdown();

class TcpSocket {
public:
    TcpSocket();
    explicit TcpSocket(SOCKET s);
    ~TcpSocket();
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;
    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;

    bool Connect(const std::string& host, uint16_t port, int timeoutMs = 5000);
    bool Listen(uint16_t port, int backlog = 256);
    TcpSocket Accept(std::string* peerIp = nullptr);
    bool SendAll(const void* data, int len);
    int RecvSome(void* data, int len);
    bool RecvAll(void* data, int len);
    void Close();
    bool Valid() const { return sock_ != INVALID_SOCKET; }
    SOCKET Handle() const { return sock_; }
    void SetNoDelay(bool enable);
    void SetTimeout(int recvMs, int sendMs);
    void SetNonBlocking(bool enable);

private:
    SOCKET sock_ = INVALID_SOCKET;
};

class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    bool Bind(uint16_t port);
    bool SendTo(const std::string& host, uint16_t port, const void* data, int len);
    int RecvFrom(void* data, int len, std::string* fromHost, uint16_t* fromPort);
    void Close();
    bool Valid() const { return sock_ != INVALID_SOCKET; }
    SOCKET Handle() const { return sock_; }
    uint16_t LocalPort() const { return localPort_; }
    void SetTimeout(int recvMs);

private:
    SOCKET sock_ = INVALID_SOCKET;
    uint16_t localPort_ = 0;
};

}  // namespace cms
