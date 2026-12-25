#include "CameraSession.h"
#include "cms/Log.h"

namespace cms {

CameraSession::CameraSession(CameraInfo info, LiveHub* hub, Recorder* recorder)
    : info_(std::move(info)), hub_(hub), recorder_(recorder) {}

CameraSession::~CameraSession() { Stop(); }

bool CameraSession::Start() {
    Stop();
    running_ = true;
    auto cb = [this](const MediaPacket& pkt) { OnPacket(pkt); };

    if (info_.transport == Transport::RtspTcp || info_.transport == Transport::RtspUdp) {
        rtspMain_ = std::make_unique<RtspClient>();
        rtspSub_ = std::make_unique<RtspClient>();
        rtspMain_->Start(info_, StreamType::Main, cb);
        rtspSub_->Start(info_, StreamType::Sub, cb);
    } else if (info_.transport == Transport::Tcp) {
        rawMain_ = std::make_unique<RawCapture>();
        rawSub_ = std::make_unique<RawCapture>();
        CameraInfo sub = info_;
        sub.port = static_cast<uint16_t>(info_.port + 1);
        rawMain_->StartTcp(info_, StreamType::Main, cb);
        rawSub_->StartTcp(sub, StreamType::Sub, cb);
    } else {
        rawMain_ = std::make_unique<RawCapture>();
        rawMain_->StartUdpListen(info_.port, cb);
    }
    CMS_INFO("Camera session %u started (%s)", info_.id, info_.name.c_str());
    return true;
}

void CameraSession::Stop() {
    running_ = false;
    if (rtspMain_) rtspMain_->Stop();
    if (rtspSub_) rtspSub_->Stop();
    if (rawMain_) rawMain_->Stop();
    if (rawSub_) rawSub_->Stop();
    rtspMain_.reset();
    rtspSub_.reset();
    rawMain_.reset();
    rawSub_.reset();
    if (recorder_) recorder_->Flush(info_.id);
}

void CameraSession::OnPacket(const MediaPacket& pkt) {
    MediaPacket p = pkt;
    p.cameraId = info_.id;
    if (p.captureMs == 0) p.captureMs = NowMs();
    if (hub_) hub_->Get(info_.id, p.stream).Push(p);
    if (recorder_ && p.stream == StreamType::Main) recorder_->OnPacket(p);
    if (p.stream == StreamType::Main) ++packetsMain_;
    else ++packetsSub_;
}

}  // namespace cms
