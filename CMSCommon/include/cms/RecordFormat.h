#pragma once

#include "cms/Types.h"
#include "cms/Crypto.h"
#include <fstream>
#include <string>
#include <vector>

namespace cms {

#pragma pack(push, 1)
struct RecordFileHeader {
    char magic[4];  // CMSR
    uint32_t version;
    uint32_t cameraId;
    uint64_t startMs;
    uint8_t videoCodec;
    uint8_t audioCodec;
    uint8_t encrypted;
    uint8_t reserved;
    uint8_t salt[16];
};
#pragma pack(pop)

class RecordWriter {
public:
    bool Open(const std::string& path, uint32_t cameraId, Codec video, Codec audio,
              const uint8_t key[kAesKeyLen], bool encrypt);
    bool WriteGop(const std::vector<MediaPacket>& gop);
    void Close();
    bool IsOpen() const { return file_.is_open(); }
    const std::string& Path() const { return path_; }
    uint64_t BytesWritten() const { return bytes_; }
    uint32_t GopCount() const { return gops_; }

private:
    std::ofstream file_;
    std::string path_;
    uint8_t key_[kAesKeyLen]{};
    bool encrypt_ = true;
    uint64_t bytes_ = 0;
    uint32_t gops_ = 0;
};

class RecordReader {
public:
    bool Open(const std::string& path, const uint8_t key[kAesKeyLen]);
    bool ReadNextGop(std::vector<MediaPacket>& gop);
    void Close();
    const RecordFileHeader& Header() const { return header_; }

private:
    std::ifstream file_;
    RecordFileHeader header_{};
    uint8_t key_[kAesKeyLen]{};
};

std::string MakeRecordPath(const std::string& root, uint32_t cameraId, uint64_t startMs);

}  // namespace cms
