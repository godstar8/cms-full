#pragma once

#include "cms/Net.h"
#include "LiveBuffer.h"
#include <atomic>
#include <thread>
#include <vector>
#include <mutex>

namespace cms {

class Streamer {
public:
    Streamer(LiveHub* hub, int delayMinMs, int delayMaxMs);
    ~Streamer();

    bool Start(uint16_t port);
    void Stop();
    int ClientCount() const { return clients_; }
    int LastDelayMs() const { return lastDelayMs_; }

private:
    void AcceptLoop();
    void ClientLoop(TcpSocket sock);

    LiveHub* hub_ = nullptr;
    int delayMinMs_ = 400;
    int delayMaxMs_ = 500;
    TcpSocket listen_;
    std::thread acceptTh_;
    std::atomic<bool> running_{false};
    std::atomic<int> clients_{0};
    std::atomic<int> lastDelayMs_{0};
    std::mutex threadsMu_;
    std::vector<std::thread> clientThreads_;
};

}  // namespace cms
