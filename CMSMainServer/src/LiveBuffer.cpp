#include "LiveBuffer.h"
#include <map>

namespace cms {

LiveBuffer::LiveBuffer(int maxDelayMs) : maxDelayMs_(maxDelayMs) {}

void LiveBuffer::Push(const MediaPacket& pkt) {
    std::lock_guard<std::mutex> lock(mu_);
    q_.push_back(pkt);
    TrimLocked();
}

void LiveBuffer::TrimLocked() {
    if (q_.empty()) return;
    uint64_t newest = q_.back().captureMs;
    while (q_.size() > 2) {
        uint64_t oldest = q_.front().captureMs;
        if (newest > oldest && static_cast<int>(newest - oldest) > maxDelayMs_ + 200) {
            q_.pop_front();
        } else {
            break;
        }
    }
    // Keep at least one keyframe near the front when possible.
    while (q_.size() > 8 && q_.front().IsVideo() && !q_.front().IsKeyframe()) {
        q_.pop_front();
    }
}

std::vector<MediaPacket> LiveBuffer::SnapshotFromKeyframe() const {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<MediaPacket> out;
    int start = -1;
    for (int i = static_cast<int>(q_.size()) - 1; i >= 0; --i) {
        if (q_[static_cast<size_t>(i)].IsVideo() && q_[static_cast<size_t>(i)].IsKeyframe()) {
            start = i;
            break;
        }
    }
    if (start < 0) start = 0;
    for (size_t i = static_cast<size_t>(start); i < q_.size(); ++i) out.push_back(q_[i]);
    return out;
}

std::vector<MediaPacket> LiveBuffer::DrainNewerThan(uint64_t afterCaptureMs) const {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<MediaPacket> out;
    for (const auto& p : q_) {
        if (p.captureMs > afterCaptureMs) out.push_back(p);
    }
    return out;
}

uint64_t LiveBuffer::LatestCaptureMs() const {
    std::lock_guard<std::mutex> lock(mu_);
    return q_.empty() ? 0 : q_.back().captureMs;
}

int LiveBuffer::BufferedMs() const {
    std::lock_guard<std::mutex> lock(mu_);
    if (q_.size() < 2) return 0;
    uint64_t a = q_.front().captureMs;
    uint64_t b = q_.back().captureMs;
    return b > a ? static_cast<int>(b - a) : 0;
}

void LiveBuffer::Clear() {
    std::lock_guard<std::mutex> lock(mu_);
    q_.clear();
}

LiveBuffer& LiveHub::Main(uint32_t cameraId) { return Get(cameraId, StreamType::Main); }
LiveBuffer& LiveHub::Sub(uint32_t cameraId) { return Get(cameraId, StreamType::Sub); }

LiveBuffer& LiveHub::Get(uint32_t cameraId, StreamType stream) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& table = (stream == StreamType::Sub) ? sub_ : main_;
    auto& ptr = table[cameraId];
    if (!ptr) ptr = std::make_unique<LiveBuffer>(500);
    return *ptr;
}

void LiveHub::Remove(uint32_t cameraId) {
    std::lock_guard<std::mutex> lock(mu_);
    main_.erase(cameraId);
    sub_.erase(cameraId);
}

}  // namespace cms
