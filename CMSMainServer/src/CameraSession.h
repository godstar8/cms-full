#pragma once

#include "cms/Types.h"
#include "RtspClient.h"
#include "LiveBuffer.h"
#include "Recorder.h"
#include <memory>

namespace cms {

class CameraSession {
public:
    CameraSession(CameraInfo info, LiveHub* hub, Recorder* recorder);
    ~CameraSession();

    bool Start();
    void Stop();
    const CameraInfo& Info() const { return info_; }
    bool Running() const { return running_; }
    uint64_t PacketsMain() const { return packetsMain_; }
    uint64_t PacketsSub() const { return packetsSub_; }

private:
    void OnPacket(const MediaPacket& pkt);

    CameraInfo info_;
    LiveHub* hub_ = nullptr;
    Recorder* recorder_ = nullptr;
    std::unique_ptr<RtspClient> rtspMain_;
    std::unique_ptr<RtspClient> rtspSub_;
    std::unique_ptr<RawCapture> rawMain_;
    std::unique_ptr<RawCapture> rawSub_;
    bool running_ = false;
    uint64_t packetsMain_ = 0;
    uint64_t packetsSub_ = 0;
};

}  // namespace cms
