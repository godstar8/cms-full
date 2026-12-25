#include "cms/Protocol.h"
#include <cstring>

namespace cms {

std::vector<uint8_t> EncodeMediaPacket(const MediaPacket& pkt) {
    MediaHeader h{};
    memcpy(h.magic, kMediaMagic, 4);
    h.cameraId = pkt.cameraId;
    h.streamType = static_cast<uint8_t>(pkt.stream);
    h.mediaType = static_cast<uint8_t>(pkt.media);
    h.flags = pkt.flags;
    h.codec = static_cast<uint8_t>(pkt.codec);
    h.ptsMs = pkt.ptsMs;
    h.captureMs = pkt.captureMs;
    h.payloadSize = static_cast<uint32_t>(pkt.payload.size());
    std::vector<uint8_t> out(sizeof(MediaHeader) + pkt.payload.size());
    memcpy(out.data(), &h, sizeof(h));
    if (!pkt.payload.empty()) {
        memcpy(out.data() + sizeof(h), pkt.payload.data(), pkt.payload.size());
    }
    return out;
}

bool DecodeMediaPacket(const uint8_t* data, size_t len, MediaPacket& pkt, size_t* consumed) {
    if (len < sizeof(MediaHeader)) return false;
    MediaHeader h{};
    memcpy(&h, data, sizeof(h));
    if (memcmp(h.magic, kMediaMagic, 4) != 0) return false;
    if (h.payloadSize > kMaxPayload) return false;
    if (len < sizeof(MediaHeader) + h.payloadSize) return false;
    pkt.cameraId = h.cameraId;
    pkt.stream = static_cast<StreamType>(h.streamType);
    pkt.media = static_cast<MediaType>(h.mediaType);
    pkt.flags = h.flags;
    pkt.codec = static_cast<Codec>(h.codec);
    pkt.ptsMs = h.ptsMs;
    pkt.captureMs = h.captureMs;
    pkt.payload.assign(data + sizeof(MediaHeader), data + sizeof(MediaHeader) + h.payloadSize);
    if (consumed) *consumed = sizeof(MediaHeader) + h.payloadSize;
    return true;
}

bool SendMediaPacket(TcpSocket& sock, const MediaPacket& pkt) {
    auto bytes = EncodeMediaPacket(pkt);
    return sock.SendAll(bytes.data(), static_cast<int>(bytes.size()));
}

bool RecvMediaPacket(TcpSocket& sock, MediaPacket& pkt) {
    MediaHeader h{};
    if (!sock.RecvAll(&h, sizeof(h))) return false;
    if (memcmp(h.magic, kMediaMagic, 4) != 0) return false;
    if (h.payloadSize > kMaxPayload) return false;
    pkt.cameraId = h.cameraId;
    pkt.stream = static_cast<StreamType>(h.streamType);
    pkt.media = static_cast<MediaType>(h.mediaType);
    pkt.flags = h.flags;
    pkt.codec = static_cast<Codec>(h.codec);
    pkt.ptsMs = h.ptsMs;
    pkt.captureMs = h.captureMs;
    pkt.payload.resize(h.payloadSize);
    if (h.payloadSize && !sock.RecvAll(pkt.payload.data(), static_cast<int>(h.payloadSize))) return false;
    return true;
}

bool SendClientRequest(TcpSocket& sock, uint32_t cameraId, StreamType stream) {
    ClientRequest req{};
    memcpy(req.magic, kClientMagic, 4);
    req.cameraId = cameraId;
    req.streamType = static_cast<uint8_t>(stream);
    return sock.SendAll(&req, sizeof(req));
}

bool RecvClientRequest(TcpSocket& sock, uint32_t& cameraId, StreamType& stream) {
    ClientRequest req{};
    if (!sock.RecvAll(&req, sizeof(req))) return false;
    if (memcmp(req.magic, kClientMagic, 4) != 0) return false;
    cameraId = req.cameraId;
    stream = static_cast<StreamType>(req.streamType);
    return true;
}

}  // namespace cms
