#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <chrono>

namespace cms {

enum class StreamType : uint8_t { Main = 0, Sub = 1 };
enum class MediaType : uint8_t { Video = 0, Audio = 1 };
enum class Codec : uint8_t { Unknown = 0, H264 = 1, H265 = 2, AAC = 3, G711U = 4, G711A = 5, PCM = 6 };
enum class Transport : uint8_t { Tcp = 0, Udp = 1, RtspTcp = 2, RtspUdp = 3 };

constexpr uint8_t kFlagKeyframe = 0x01;
constexpr uint8_t kFlagConfig = 0x02;
constexpr uint8_t kFlagEndOfGop = 0x04;

inline uint64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

inline uint64_t SteadyMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

struct MediaPacket {
    uint32_t cameraId = 0;
    StreamType stream = StreamType::Main;
    MediaType media = MediaType::Video;
    Codec codec = Codec::H264;
    uint8_t flags = 0;
    uint64_t ptsMs = 0;
    uint64_t captureMs = 0;
    std::vector<uint8_t> payload;

    bool IsKeyframe() const { return (flags & kFlagKeyframe) != 0; }
    bool IsVideo() const { return media == MediaType::Video; }
    bool IsAudio() const { return media == MediaType::Audio; }
};

struct MysqlConfig {
    std::string host = "127.0.0.1";
    uint16_t port = 3306;
    std::string user = "root";
    std::string password;
    std::string database = "cms";
};

struct CameraInfo {
    uint32_t id = 0;
    std::string name;
    std::string host;
    uint16_t port = 554;
    Transport transport = Transport::RtspTcp;
    std::string mainPath = "/Streaming/Channels/101";
    std::string subPath = "/Streaming/Channels/102";
    std::string user;
    std::string password;
    bool enabled = true;
};

}  // namespace cms
