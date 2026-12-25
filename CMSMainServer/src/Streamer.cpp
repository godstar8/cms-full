#include "Streamer.h"
#include "cms/Protocol.h"
#include "cms/Log.h"
#include <windows.h>

namespace cms {

Streamer::Streamer(LiveHub* hub, int delayMinMs, int delayMaxMs)
    : hub_(hub), delayMinMs_(delayMinMs), delayMaxMs_(delayMaxMs) {}

Streamer::~Streamer() { Stop(); }

bool Streamer::Start(uint16_t port) {
    Stop();
    if (!listen_.Listen(port, 256)) {
        CMS_ERROR("Stream listen failed on port %u", port);
        return false;
    }
    running_ = true;
    acceptTh_ = std::thread([this] { AcceptLoop(); });
    CMS_INFO("Streamer listening on %u, target delay %d-%d ms", port, delayMinMs_, delayMaxMs_);
    return true;
}

void Streamer::Stop() {
    running_ = false;
    listen_.Close();
    if (acceptTh_.joinable()) acceptTh_.join();
    std::lock_guard<std::mutex> lock(threadsMu_);
    for (auto& t : clientThreads_) {
        if (t.joinable()) t.join();
    }
    clientThreads_.clear();
}

void Streamer::AcceptLoop() {
    while (running_) {
        std::string ip;
        TcpSocket client = listen_.Accept(&ip);
        if (!client.Valid()) {
            if (!running_) break;
            Sleep(20);
            continue;
        }
        std::lock_guard<std::mutex> lock(threadsMu_);
        clientThreads_.emplace_back([this, sock = std::move(client)]() mutable { ClientLoop(std::move(sock)); });
    }
}

void Streamer::ClientLoop(TcpSocket sock) {
    ++clients_;
    sock.SetNoDelay(true);
    sock.SetTimeout(15000, 2000);
    uint32_t cameraId = 0;
    StreamType stream = StreamType::Sub;
    if (!RecvClientRequest(sock, cameraId, stream)) {
        --clients_;
        return;
    }
    CMS_INFO("Client subscribed camera=%u stream=%s", cameraId, stream == StreamType::Main ? "main" : "sub");

    LiveBuffer& buf = hub_->Get(cameraId, stream);
    auto snap = buf.SnapshotFromKeyframe();
    uint64_t lastSent = 0;
    for (const auto& pkt : snap) {
        if (!SendMediaPacket(sock, pkt)) {
            --clients_;
            return;
        }
        lastSent = pkt.captureMs;
    }

    // Hold the first live packets until the path delay sits inside 400-500 ms.
    uint64_t joinMs = SteadyMs();
    while (running_ && SteadyMs() - joinMs < static_cast<uint64_t>(delayMinMs_)) {
        Sleep(10);
    }

    while (running_ && sock.Valid()) {
        auto newer = buf.DrainNewerThan(lastSent);
        uint64_t now = NowMs();
        for (const auto& pkt : newer) {
            int delay = 0;
            if (pkt.captureMs && now > pkt.captureMs) delay = static_cast<int>(now - pkt.captureMs);
            lastDelayMs_ = delay;
            // If a client falls behind the 500 ms ceiling, skip forward to the next keyframe.
            if (delay > delayMaxMs_ && pkt.IsVideo() && !pkt.IsKeyframe()) {
                lastSent = pkt.captureMs;
                continue;
            }
            if (!SendMediaPacket(sock, pkt)) {
                --clients_;
                return;
            }
            lastSent = pkt.captureMs;
        }
        Sleep(5);
    }
    --clients_;
}

}  // namespace cms
