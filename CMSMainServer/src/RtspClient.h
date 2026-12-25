#pragma once

#include "cms/Types.h"
#include "cms/Net.h"
#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace cms {

class RtspClient {
public:
    using PacketFn = std::function<void(const MediaPacket&)>;

    RtspClient();
    ~RtspClient();

    bool Start(const CameraInfo& cam, StreamType stream, PacketFn cb);
    void Stop();
    bool Running() const { return running_; }

private:
    void ThreadMain();
    bool Handshake();
    bool ReadLoop();
    bool SendRequest(const std::string& req, std::string& resp);
    void HandleRtp(const uint8_t* data, int len, bool video);
    void FlushFu();

    CameraInfo cam_;
    StreamType stream_ = StreamType::Main;
    PacketFn cb_;
    std::thread th_;
    std::atomic<bool> running_{false};
    TcpSocket sock_;
    UdpSocket rtpSock_;
    UdpSocket rtcpSock_;
    std::string session_;
    std::string controlUrl_;
    int cseq_ = 1;
    bool interleaved_ = true;
    Codec videoCodec_ = Codec::H264;
    Codec audioCodec_ = Codec::G711U;
    int videoPt_ = 96;
    int audioPt_ = 0;
    std::vector<uint8_t> fuBuf_;
    uint64_t fuPts_ = 0;
    bool fuKey_ = false;
    uint32_t ssrc_ = 0;
};

class RawCapture {
public:
    using PacketFn = std::function<void(const MediaPacket&)>;
    bool StartTcp(const CameraInfo& cam, StreamType stream, PacketFn cb);
    bool StartUdpListen(uint16_t port, PacketFn cb);
    void Stop();

private:
    void TcpThread();
    void UdpThread();
    CameraInfo cam_;
    StreamType stream_ = StreamType::Main;
    PacketFn cb_;
    std::thread th_;
    std::atomic<bool> running_{false};
    TcpSocket sock_;
    UdpSocket udp_;
};

}  // namespace cms
