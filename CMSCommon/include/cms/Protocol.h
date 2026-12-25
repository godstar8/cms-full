#pragma once

#include "cms/Types.h"
#include "cms/Net.h"
#include <string>

namespace cms {

constexpr char kMediaMagic[4] = {'C', 'M', 'S', '1'};
constexpr char kClientMagic[4] = {'C', 'M', 'S', 'C'};
constexpr uint32_t kMaxPayload = 8 * 1024 * 1024;

#pragma pack(push, 1)
struct MediaHeader {
    char magic[4];
    uint32_t cameraId;
    uint8_t streamType;
    uint8_t mediaType;
    uint8_t flags;
    uint8_t codec;
    uint64_t ptsMs;
    uint64_t captureMs;
    uint32_t payloadSize;
};

struct ClientRequest {
    char magic[4];
    uint32_t cameraId;
    uint8_t streamType;
    uint8_t reserved[3];
};
#pragma pack(pop)

bool SendMediaPacket(TcpSocket& sock, const MediaPacket& pkt);
bool RecvMediaPacket(TcpSocket& sock, MediaPacket& pkt);
std::vector<uint8_t> EncodeMediaPacket(const MediaPacket& pkt);
bool DecodeMediaPacket(const uint8_t* data, size_t len, MediaPacket& pkt, size_t* consumed);

bool SendClientRequest(TcpSocket& sock, uint32_t cameraId, StreamType stream);
bool RecvClientRequest(TcpSocket& sock, uint32_t& cameraId, StreamType& stream);

}  // namespace cms
