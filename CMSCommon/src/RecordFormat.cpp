#include "cms/RecordFormat.h"
#include "cms/Protocol.h"
#include "cms/Gop.h"
#include "cms/Log.h"

#include <windows.h>
#include <sstream>
#include <iomanip>
#include <cstring>

namespace cms {

static void EnsureDir(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        char c = path[i];
        cur.push_back(c);
        if (c == '\\' || c == '/') {
            if (cur.size() > 3) CreateDirectoryA(cur.c_str(), nullptr);
        }
    }
    CreateDirectoryA(path.c_str(), nullptr);
}

std::string MakeRecordPath(const std::string& root, uint32_t cameraId, uint64_t startMs) {
    time_t t = static_cast<time_t>(startMs / 1000);
    std::tm tm{};
    localtime_s(&tm, &t);
    char dir[512];
    sprintf_s(dir, "%s\\cam%03u\\%04d%02d%02d", root.c_str(), cameraId, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    EnsureDir(dir);
    char file[640];
    sprintf_s(file, "%s\\cam%03u_%04d%02d%02d_%02d%02d%02d_%03u.cmsr", dir, cameraId, tm.tm_year + 1900,
              tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, static_cast<unsigned>(startMs % 1000));
    return file;
}

bool RecordWriter::Open(const std::string& path, uint32_t cameraId, Codec video, Codec audio,
                        const uint8_t key[kAesKeyLen], bool encrypt) {
    Close();
    path_ = path;
    encrypt_ = encrypt;
    memcpy(key_, key, kAesKeyLen);
    file_.open(path, std::ios::binary | std::ios::trunc);
    if (!file_) return false;

    RecordFileHeader h{};
    memcpy(h.magic, "CMSR", 4);
    h.version = 1;
    h.cameraId = cameraId;
    h.startMs = NowMs();
    h.videoCodec = static_cast<uint8_t>(video);
    h.audioCodec = static_cast<uint8_t>(audio);
    h.encrypted = encrypt ? 1 : 0;
    RandomBytes(h.salt, sizeof(h.salt));
    file_.write(reinterpret_cast<char*>(&h), sizeof(h));
    bytes_ = sizeof(h);
    gops_ = 0;
    return true;
}

bool RecordWriter::WriteGop(const std::vector<MediaPacket>& gop) {
    if (!file_ || gop.empty()) return false;
    if (!gop.front().IsVideo() || !gop.front().IsKeyframe()) {
        CMS_WARN("Refuse to write GOP that does not start with I picture");
        return false;
    }

    std::vector<uint8_t> plain;
    uint32_t count = static_cast<uint32_t>(gop.size());
    plain.insert(plain.end(), reinterpret_cast<uint8_t*>(&count), reinterpret_cast<uint8_t*>(&count) + 4);
    for (const auto& pkt : gop) {
        auto enc = EncodeMediaPacket(pkt);
        plain.insert(plain.end(), enc.begin(), enc.end());
    }

    std::vector<uint8_t> blob;
    if (encrypt_) {
        if (!AesGcmEncrypt(key_, plain.data(), plain.size(), blob)) return false;
    } else {
        blob = std::move(plain);
    }
    uint32_t blobSize = static_cast<uint32_t>(blob.size());
    file_.write(reinterpret_cast<char*>(&blobSize), 4);
    file_.write(reinterpret_cast<char*>(blob.data()), blob.size());
    file_.flush();
    bytes_ += 4 + blob.size();
    ++gops_;
    return true;
}

void RecordWriter::Close() {
    if (file_.is_open()) file_.close();
}

bool RecordReader::Open(const std::string& path, const uint8_t key[kAesKeyLen]) {
    Close();
    memcpy(key_, key, kAesKeyLen);
    file_.open(path, std::ios::binary);
    if (!file_) return false;
    file_.read(reinterpret_cast<char*>(&header_), sizeof(header_));
    if (!file_ || memcmp(header_.magic, "CMSR", 4) != 0) {
        Close();
        return false;
    }
    return true;
}

bool RecordReader::ReadNextGop(std::vector<MediaPacket>& gop) {
    gop.clear();
    uint32_t blobSize = 0;
    file_.read(reinterpret_cast<char*>(&blobSize), 4);
    if (!file_ || blobSize == 0 || blobSize > 64 * 1024 * 1024) return false;
    std::vector<uint8_t> blob(blobSize);
    file_.read(reinterpret_cast<char*>(blob.data()), blobSize);
    if (!file_) return false;

    std::vector<uint8_t> plain;
    if (header_.encrypted) {
        if (!AesGcmDecrypt(key_, blob.data(), blob.size(), plain)) return false;
    } else {
        plain = std::move(blob);
    }
    if (plain.size() < 4) return false;
    uint32_t count = 0;
    memcpy(&count, plain.data(), 4);
    size_t off = 4;
    for (uint32_t i = 0; i < count; ++i) {
        MediaPacket pkt;
        size_t consumed = 0;
        if (!DecodeMediaPacket(plain.data() + off, plain.size() - off, pkt, &consumed)) return false;
        off += consumed;
        gop.push_back(std::move(pkt));
    }
    return !gop.empty();
}

void RecordReader::Close() {
    if (file_.is_open()) file_.close();
}

}  // namespace cms
