#pragma once

#include "cms/Types.h"
#include <deque>
#include <mutex>
#include <vector>
#include <memory>
#include <map>

namespace cms {

class LiveBuffer {
public:
    explicit LiveBuffer(int maxDelayMs = 500);

    void Push(const MediaPacket& pkt);
    std::vector<MediaPacket> SnapshotFromKeyframe() const;
    std::vector<MediaPacket> DrainNewerThan(uint64_t afterCaptureMs) const;
    uint64_t LatestCaptureMs() const;
    int BufferedMs() const;
    void Clear();

private:
    void TrimLocked();

    mutable std::mutex mu_;
    std::deque<MediaPacket> q_;
    int maxDelayMs_;
};

class LiveHub {
public:
    LiveBuffer& Main(uint32_t cameraId);
    LiveBuffer& Sub(uint32_t cameraId);
    LiveBuffer& Get(uint32_t cameraId, StreamType stream);
    void Remove(uint32_t cameraId);

private:
    std::mutex mu_;
    std::map<uint32_t, std::unique_ptr<LiveBuffer>> main_;
    std::map<uint32_t, std::unique_ptr<LiveBuffer>> sub_;
};

}  // namespace cms
