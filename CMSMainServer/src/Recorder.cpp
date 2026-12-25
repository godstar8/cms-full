#include "Recorder.h"
#include "cms/Gop.h"
#include "cms/Log.h"

#include <map>
#include <sstream>
#include <cstring>

namespace cms {

void Recorder::Configure(const std::string& root, int splitSeconds, bool encrypt, const uint8_t key[kAesKeyLen],
                         MysqlClient* db) {
    std::lock_guard<std::mutex> lock(mu_);
    root_ = root;
    splitSeconds_ = splitSeconds > 0 ? splitSeconds : 300;
    encrypt_ = encrypt;
    memcpy(key_, key, kAesKeyLen);
    db_ = db;
}

Recorder::Session& Recorder::Get(uint32_t cameraId) {
    auto& s = sessions_[cameraId];
    s.cameraId = cameraId;
    return s;
}

bool Recorder::SplitDue(const Session& s, uint64_t nowMs) const {
    if (!s.started) return false;
    return nowMs >= s.fileStartMs + static_cast<uint64_t>(splitSeconds_) * 1000ull;
}

void Recorder::CloseSession(Session& s, uint64_t endMs) {
    if (!s.gop.empty() && s.writer.IsOpen()) {
        s.writer.WriteGop(s.gop);
        s.gop.clear();
    }
    if (s.writer.IsOpen()) {
        std::string path = s.writer.Path();
        uint64_t bytes = s.writer.BytesWritten();
        uint32_t gops = s.writer.GopCount();
        s.writer.Close();
        if (db_ && db_->Connected()) {
            std::string err;
            std::ostringstream sql;
            sql << "INSERT INTO recordings(camera_id,path,start_ms,end_ms,bytes,gop_count,encrypted,analyzed) VALUES("
                << s.cameraId << ",'" << db_->Escape(path) << "'," << s.fileStartMs << "," << endMs << "," << bytes
                << "," << gops << "," << (encrypt_ ? 1 : 0) << ",0)";
            if (!db_->Query(sql.str(), err)) CMS_WARN("MySQL recording insert failed: %s", err.c_str());
        }
        CMS_INFO("Closed recording %s gops=%u bytes=%llu", path.c_str(), gops, static_cast<unsigned long long>(bytes));
    }
    s.started = false;
}

void Recorder::OnPacket(const MediaPacket& pkt) {
    if (pkt.stream != StreamType::Main) return;
    std::lock_guard<std::mutex> lock(mu_);
    Session& s = Get(pkt.cameraId);
    if (pkt.IsVideo()) s.video = pkt.codec;
    if (pkt.IsAudio()) s.audio = pkt.codec;

    if (pkt.IsVideo() && pkt.IsKeyframe()) {
        if (!s.gop.empty() && s.writer.IsOpen()) {
            s.writer.WriteGop(s.gop);
            s.gop.clear();
        }
        if (s.started && SplitDue(s, pkt.captureMs)) {
            CloseSession(s, pkt.captureMs);
        }
        if (!s.started) {
            s.fileStartMs = pkt.captureMs ? pkt.captureMs : NowMs();
            std::string path = MakeRecordPath(root_, s.cameraId, s.fileStartMs);
            if (!s.writer.Open(path, s.cameraId, s.video, s.audio, key_, encrypt_)) {
                CMS_ERROR("Cannot open recording %s", path.c_str());
                return;
            }
            s.started = true;
            CMS_INFO("Started recording %s", path.c_str());
        }
    }

    if (!s.started) return;
    s.gop.push_back(pkt);
}

void Recorder::Flush(uint32_t cameraId) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = sessions_.find(cameraId);
    if (it == sessions_.end()) return;
    CloseSession(it->second, NowMs());
}

void Recorder::FlushAll() {
    std::lock_guard<std::mutex> lock(mu_);
    uint64_t now = NowMs();
    for (auto& kv : sessions_) CloseSession(kv.second, now);
}

}  // namespace cms
