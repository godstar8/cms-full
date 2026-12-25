#pragma once

#include "cms/Types.h"
#include "cms/RecordFormat.h"
#include "cms/Mysql.h"
#include <mutex>
#include <vector>
#include <string>

namespace cms {

class Recorder {
public:
    void Configure(const std::string& root, int splitSeconds, bool encrypt, const uint8_t key[kAesKeyLen],
                   MysqlClient* db);
    void OnPacket(const MediaPacket& pkt);
    void Flush(uint32_t cameraId);
    void FlushAll();

private:
    struct Session {
        uint32_t cameraId = 0;
        RecordWriter writer;
        std::vector<MediaPacket> gop;
        uint64_t fileStartMs = 0;
        Codec video = Codec::H264;
        Codec audio = Codec::G711U;
        bool started = false;
    };

    Session& Get(uint32_t cameraId);
    void CloseSession(Session& s, uint64_t endMs);
    bool SplitDue(const Session& s, uint64_t nowMs) const;

    std::mutex mu_;
    std::string root_;
    int splitSeconds_ = 300;
    bool encrypt_ = true;
    uint8_t key_[kAesKeyLen]{};
    MysqlClient* db_ = nullptr;
    std::map<uint32_t, Session> sessions_;
};

}  // namespace cms
