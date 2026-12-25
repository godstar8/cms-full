#include "RtspClient.h"
#include "cms/Gop.h"
#include "cms/Log.h"
#include "cms/Protocol.h"

#include <sstream>
#include <cstring>
#include <windows.h>

namespace cms {
namespace {

std::string Base64(const std::string& in) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(tbl[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(tbl[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

std::string HeaderValue(const std::string& resp, const std::string& key) {
    auto pos = resp.find(key);
    if (pos == std::string::npos) return {};
    pos += key.size();
    while (pos < resp.size() && (resp[pos] == ' ' || resp[pos] == ':')) ++pos;
    auto end = resp.find("\r\n", pos);
    if (end == std::string::npos) end = resp.size();
    return resp.substr(pos, end - pos);
}

}  // namespace

RtspClient::RtspClient() = default;
RtspClient::~RtspClient() { Stop(); }

bool RtspClient::Start(const CameraInfo& cam, StreamType stream, PacketFn cb) {
    Stop();
    cam_ = cam;
    stream_ = stream;
    cb_ = std::move(cb);
    interleaved_ = (cam.transport != Transport::RtspUdp && cam.transport != Transport::Udp);
    running_ = true;
    th_ = std::thread([this] { ThreadMain(); });
    return true;
}

void RtspClient::Stop() {
    running_ = false;
    sock_.Close();
    rtpSock_.Close();
    rtcpSock_.Close();
    if (th_.joinable()) th_.join();
}

void RtspClient::ThreadMain() {
    while (running_) {
        if (!sock_.Connect(cam_.host, cam_.port, 4000)) {
            CMS_WARN("Camera %u RTSP connect failed %s:%u", cam_.id, cam_.host.c_str(), cam_.port);
            Sleep(1500);
            continue;
        }
        sock_.SetTimeout(5000, 5000);
        if (!Handshake()) {
            CMS_WARN("Camera %u RTSP handshake failed", cam_.id);
            sock_.Close();
            Sleep(1500);
            continue;
        }
        sock_.SetTimeout(8000, 5000);
        ReadLoop();
        sock_.Close();
        if (running_) Sleep(800);
    }
}

bool RtspClient::SendRequest(const std::string& req, std::string& resp) {
    if (!sock_.SendAll(req.data(), static_cast<int>(req.size()))) return false;
    resp.clear();
    char buf[2048];
    while (resp.find("\r\n\r\n") == std::string::npos) {
        int n = sock_.RecvSome(buf, sizeof(buf));
        if (n <= 0) return false;
        resp.append(buf, buf + n);
        if (resp.size() > 64 * 1024) return false;
    }
    auto hdrEnd = resp.find("\r\n\r\n");
    int contentLen = 0;
    auto cl = HeaderValue(resp.substr(0, hdrEnd + 2), "Content-Length");
    if (cl.empty()) cl = HeaderValue(resp.substr(0, hdrEnd + 2), "Content-length");
    if (!cl.empty()) contentLen = atoi(cl.c_str());
    size_t need = hdrEnd + 4 + static_cast<size_t>(contentLen);
    while (resp.size() < need) {
        int n = sock_.RecvSome(buf, sizeof(buf));
        if (n <= 0) return false;
        resp.append(buf, buf + n);
    }
    return true;
}

bool RtspClient::Handshake() {
    const std::string path = (stream_ == StreamType::Sub) ? cam_.subPath : cam_.mainPath;
    std::string url = "rtsp://" + cam_.host + ":" + std::to_string(cam_.port) + path;
    std::string auth;
    if (!cam_.user.empty()) {
        auth = "Authorization: Basic " + Base64(cam_.user + ":" + cam_.password) + "\r\n";
    }

    std::string resp;
    std::ostringstream opt;
    opt << "OPTIONS " << url << " RTSP/1.0\r\nCSeq: " << cseq_++ << "\r\n" << auth << "\r\n";
    if (!SendRequest(opt.str(), resp)) return false;

    std::ostringstream desc;
    desc << "DESCRIBE " << url << " RTSP/1.0\r\nCSeq: " << cseq_++ << "\r\nAccept: application/sdp\r\n" << auth << "\r\n";
    if (!SendRequest(desc.str(), resp)) return false;
    if (resp.find("H265") != std::string::npos || resp.find("H.265") != std::string::npos ||
        resp.find("HEVC") != std::string::npos) {
        videoCodec_ = Codec::H265;
    } else {
        videoCodec_ = Codec::H264;
    }
    if (resp.find("PCMU") != std::string::npos) audioCodec_ = Codec::G711U;
    if (resp.find("PCMA") != std::string::npos) audioCodec_ = Codec::G711A;
    if (resp.find("MPEG4-GENERIC") != std::string::npos) audioCodec_ = Codec::AAC;

    controlUrl_ = url;
    auto control = resp.find("a=control:");
    if (control != std::string::npos) {
        auto e = resp.find("\r\n", control);
        std::string c = resp.substr(control + 10, e - (control + 10));
        if (c.find("rtsp://") == 0) controlUrl_ = c;
        else if (c != "*") controlUrl_ = url + (url.back() == '/' ? "" : "/") + c;
    }

    std::ostringstream setup;
    setup << "SETUP " << controlUrl_ << " RTSP/1.0\r\nCSeq: " << cseq_++ << "\r\n";
    if (interleaved_) {
        setup << "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n";
    } else {
        rtpSock_.Bind(0);
        rtcpSock_.Bind(static_cast<uint16_t>(rtpSock_.LocalPort() + 1));
        setup << "Transport: RTP/AVP;unicast;client_port=" << rtpSock_.LocalPort() << "-"
              << (rtpSock_.LocalPort() + 1) << "\r\n";
    }
    setup << auth << "\r\n";
    if (!SendRequest(setup.str(), resp)) return false;
    session_ = HeaderValue(resp, "Session");
    auto sc = session_.find(';');
    if (sc != std::string::npos) session_ = session_.substr(0, sc);

    std::ostringstream play;
    play << "PLAY " << url << " RTSP/1.0\r\nCSeq: " << cseq_++ << "\r\nSession: " << session_ << "\r\n" << auth
         << "\r\n";
    if (!SendRequest(play.str(), resp)) return false;
    CMS_INFO("Camera %u %s stream PLAY ok", cam_.id, stream_ == StreamType::Main ? "main" : "sub");
    return true;
}

void RtspClient::FlushFu() {
    if (fuBuf_.empty() || !cb_) return;
    MediaPacket pkt;
    pkt.cameraId = cam_.id;
    pkt.stream = stream_;
    pkt.media = MediaType::Video;
    pkt.codec = videoCodec_;
    pkt.ptsMs = fuPts_;
    pkt.captureMs = NowMs();
    pkt.payload = std::move(fuBuf_);
    if (IsKeyframeAccessUnit(pkt.payload.data(), pkt.payload.size(), pkt.codec)) pkt.flags |= kFlagKeyframe;
    cb_(pkt);
    fuBuf_.clear();
}

void RtspClient::HandleRtp(const uint8_t* data, int len, bool video) {
    if (len < 12) return;
    int cc = data[0] & 0x0F;
    bool ext = (data[0] & 0x10) != 0;
    int hdr = 12 + cc * 4;
    if (ext) {
        if (len < hdr + 4) return;
        int extLen = (data[hdr + 2] << 8) | data[hdr + 3];
        hdr += 4 + extLen * 4;
    }
    if (len <= hdr) return;
    uint32_t ts = (data[4] << 24) | (data[5] << 16) | (data[6] << 8) | data[7];
    const uint8_t* payload = data + hdr;
    int plen = len - hdr;
    bool marker = (data[1] & 0x80) != 0;
    uint64_t pts = video ? (ts / 90) : (ts / 8);

    if (!video) {
        MediaPacket pkt;
        pkt.cameraId = cam_.id;
        pkt.stream = stream_;
        pkt.media = MediaType::Audio;
        pkt.codec = audioCodec_;
        pkt.ptsMs = pts;
        pkt.captureMs = NowMs();
        pkt.payload.assign(payload, payload + plen);
        if (cb_) cb_(pkt);
        return;
    }

    if (videoCodec_ == Codec::H264) {
        int nalType = payload[0] & 0x1F;
        if (nalType >= 1 && nalType <= 23) {
            FlushFu();
            static const uint8_t sc[4] = {0, 0, 0, 1};
            fuBuf_.insert(fuBuf_.end(), sc, sc + 4);
            fuBuf_.insert(fuBuf_.end(), payload, payload + plen);
            fuPts_ = pts;
            if (marker) FlushFu();
        } else if (nalType == 24) {  // STAP-A
            FlushFu();
            int off = 1;
            while (off + 2 <= plen) {
                int nsz = (payload[off] << 8) | payload[off + 1];
                off += 2;
                if (off + nsz > plen) break;
                static const uint8_t sc[4] = {0, 0, 0, 1};
                fuBuf_.insert(fuBuf_.end(), sc, sc + 4);
                fuBuf_.insert(fuBuf_.end(), payload + off, payload + off + nsz);
                off += nsz;
            }
            fuPts_ = pts;
            if (marker) FlushFu();
        } else if (nalType == 28 && plen >= 2) {  // FU-A
            uint8_t fuInd = payload[0];
            uint8_t fuHdr = payload[1];
            bool start = (fuHdr & 0x80) != 0;
            bool end = (fuHdr & 0x40) != 0;
            if (start) {
                FlushFu();
                static const uint8_t sc[4] = {0, 0, 0, 1};
                fuBuf_.insert(fuBuf_.end(), sc, sc + 4);
                uint8_t nal = (fuInd & 0xE0) | (fuHdr & 0x1F);
                fuBuf_.push_back(nal);
                fuPts_ = pts;
            }
            fuBuf_.insert(fuBuf_.end(), payload + 2, payload + plen);
            if (end || marker) FlushFu();
        }
    } else {
        // H.265: pass payload as Annex-B when possible
        FlushFu();
        static const uint8_t sc[4] = {0, 0, 0, 1};
        int nalType = (payload[0] >> 1) & 0x3F;
        if (nalType == 49 && plen >= 3) {
            bool start = (payload[2] & 0x80) != 0;
            bool end = (payload[2] & 0x40) != 0;
            if (start) {
                fuBuf_.insert(fuBuf_.end(), sc, sc + 4);
                uint8_t h0 = (payload[0] & 0x81) | ((payload[2] & 0x3F) << 1);
                fuBuf_.push_back(h0);
                fuBuf_.push_back(payload[1]);
            }
            fuBuf_.insert(fuBuf_.end(), payload + 3, payload + plen);
            fuPts_ = pts;
            if (end || marker) FlushFu();
        } else {
            fuBuf_.insert(fuBuf_.end(), sc, sc + 4);
            fuBuf_.insert(fuBuf_.end(), payload, payload + plen);
            fuPts_ = pts;
            if (marker) FlushFu();
        }
    }
}

bool RtspClient::ReadLoop() {
    std::vector<uint8_t> buf(64 * 1024);
    std::vector<uint8_t> acc;
    while (running_ && sock_.Valid()) {
        if (interleaved_) {
            int n = sock_.RecvSome(buf.data(), static_cast<int>(buf.size()));
            if (n <= 0) return false;
            acc.insert(acc.end(), buf.begin(), buf.begin() + n);
            size_t off = 0;
            while (acc.size() >= off + 4) {
                if (acc[off] != '$') {
                    ++off;
                    continue;
                }
                int ch = acc[off + 1];
                int sz = (acc[off + 2] << 8) | acc[off + 3];
                if (acc.size() < off + 4 + static_cast<size_t>(sz)) break;
                if (ch == 0 || ch == 2) HandleRtp(acc.data() + off + 4, sz, ch == 0);
                off += 4 + sz;
            }
            if (off > 0) acc.erase(acc.begin(), acc.begin() + static_cast<std::ptrdiff_t>(off));
        } else {
            int n = rtpSock_.RecvFrom(buf.data(), static_cast<int>(buf.size()), nullptr, nullptr);
            if (n > 0) HandleRtp(buf.data(), n, true);
        }
    }
    return true;
}

bool RawCapture::StartTcp(const CameraInfo& cam, StreamType stream, PacketFn cb) {
    Stop();
    cam_ = cam;
    stream_ = stream;
    cb_ = std::move(cb);
    running_ = true;
    th_ = std::thread([this] { TcpThread(); });
    return true;
}

bool RawCapture::StartUdpListen(uint16_t port, PacketFn cb) {
    Stop();
    cb_ = std::move(cb);
    if (!udp_.Bind(port)) return false;
    udp_.SetTimeout(1000);
    running_ = true;
    th_ = std::thread([this] { UdpThread(); });
    return true;
}

void RawCapture::Stop() {
    running_ = false;
    sock_.Close();
    udp_.Close();
    if (th_.joinable()) th_.join();
}

void RawCapture::TcpThread() {
    while (running_) {
        if (!sock_.Connect(cam_.host, cam_.port, 4000)) {
            Sleep(1200);
            continue;
        }
        sock_.SetTimeout(8000, 5000);
        while (running_) {
            MediaPacket pkt;
            if (!RecvMediaPacket(sock_, pkt)) break;
            pkt.cameraId = cam_.id;
            pkt.stream = stream_;
            pkt.captureMs = NowMs();
            if (pkt.IsVideo() && IsKeyframeAccessUnit(pkt.payload.data(), pkt.payload.size(), pkt.codec)) {
                pkt.flags |= kFlagKeyframe;
            }
            if (cb_) cb_(pkt);
        }
        sock_.Close();
    }
}

void RawCapture::UdpThread() {
    std::vector<uint8_t> buf(64 * 1024);
    std::vector<uint8_t> acc;
    while (running_) {
        int n = udp_.RecvFrom(buf.data(), static_cast<int>(buf.size()), nullptr, nullptr);
        if (n <= 0) continue;
        MediaPacket pkt;
        size_t consumed = 0;
        if (DecodeMediaPacket(buf.data(), static_cast<size_t>(n), pkt, &consumed)) {
            pkt.captureMs = NowMs();
            if (cb_) cb_(pkt);
            continue;
        }
        acc.insert(acc.end(), buf.begin(), buf.begin() + n);
        while (DecodeMediaPacket(acc.data(), acc.size(), pkt, &consumed)) {
            pkt.captureMs = NowMs();
            if (cb_) cb_(pkt);
            acc.erase(acc.begin(), acc.begin() + static_cast<std::ptrdiff_t>(consumed));
        }
        if (acc.size() > 2 * 1024 * 1024) acc.clear();
    }
}

}  // namespace cms
