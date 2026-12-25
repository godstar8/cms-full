#include "DetectEngine.h"
#include "cms/Crypto.h"
#include "cms/RecordFormat.h"
#include "cms/Decoder.h"
#include "cms/Log.h"

#include <sstream>
#include <cstring>
#include <map>
#include <windows.h>

namespace cms {

bool DetectEngine::ConnectMysql(const MysqlConfig& cfg, std::string& error) {
    cfg_.mysql = cfg;
    if (!db_.Connect(cfg, error)) return false;
    return db_.EnsureSchema(error);
}

static std::string ResolveModelPath(const std::string& path) {
    if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) return path;
    char exe[MAX_PATH]{};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string dir(exe);
    auto slash = dir.find_last_of("\\/");
    if (slash != std::string::npos) dir.resize(slash);
    std::string cand = dir + "\\" + path;
    if (GetFileAttributesA(cand.c_str()) != INVALID_FILE_ATTRIBUTES) return cand;
    cand = dir + "\\models\\" + path;
    if (GetFileAttributesA(cand.c_str()) != INVALID_FILE_ATTRIBUTES) return cand;
    return path;
}

bool DetectEngine::LoadModels(const DetectServerConfig& cfg, std::string& error) {
    cfg_ = cfg;
    yolo_.SetThresholds(cfg.confThreshold, cfg.nmsThreshold);
    if (!yolo_.Load(ResolveModelPath(cfg.yoloModel), cfg.useGpu, cfg.batchSize, error)) return false;
    if (!osnet_.Load(ResolveModelPath(cfg.osnetModel), cfg.useGpu, cfg.batchSize, error)) return false;
    std::vector<uint8_t> salt(16, 0x43);
    auto key = DeriveKey("cms-record-key", salt);
    memcpy(recordKey_, key.data(), 32);
    return true;
}

bool DetectEngine::Start(ProgressFn progress) {
    if (running_) return true;
    progress_ = std::move(progress);
    running_ = true;
    worker_ = std::thread([this] { Worker(); });
    return true;
}

void DetectEngine::Stop() {
    running_ = false;
    if (worker_.joinable()) worker_.join();
}

void DetectEngine::Worker() {
    while (running_) {
        std::vector<MysqlRow> rows;
        std::string err;
        if (!db_.Connected() ||
            !db_.QueryRows("SELECT id,camera_id,path FROM recordings WHERE analyzed=0 ORDER BY id LIMIT 4", rows, err)) {
            if (progress_) progress_(err.empty() ? "Waiting for MySQL recordings..." : err);
            Sleep(1500);
            continue;
        }
        if (rows.empty()) {
            if (progress_) progress_("No pending recordings.");
            Sleep(1500);
            continue;
        }
        for (const auto& r : rows) {
            if (!running_) break;
            int id = atoi(r.at("id").c_str());
            int cam = atoi(r.at("camera_id").c_str());
            std::string path = r.at("path");
            if (progress_) progress_("Analyzing " + path);
            if (!AnalyzeRecording(id, cam, path, err)) {
                if (progress_) progress_("Analyze failed: " + err);
            } else {
                db_.Query("UPDATE recordings SET analyzed=1 WHERE id=" + std::to_string(id), err);
            }
        }
    }
}

int DetectEngine::MatchOrCreatePerson(const std::vector<float>& emb, std::string& error) {
    std::vector<MysqlRow> rows;
    if (!db_.QueryRows("SELECT id,embedding FROM persons", rows, error)) return -1;
    int bestId = -1;
    float best = cfg_.reidThreshold;
    for (const auto& r : rows) {
        const std::string& blob = r.at("embedding");
        if (blob.size() < emb.size() * sizeof(float)) continue;
        std::vector<float> other(emb.size());
        memcpy(other.data(), blob.data(), emb.size() * sizeof(float));
        float sim = OsNetEmbedder::Cosine(emb, other);
        if (sim > best) {
            best = sim;
            bestId = atoi(r.at("id").c_str());
        }
    }
    if (bestId >= 0) return bestId;

    std::string hex;
    hex.reserve(emb.size() * sizeof(float) * 2);
    const auto* bytes = reinterpret_cast<const uint8_t*>(emb.data());
    static const char* kHex = "0123456789ABCDEF";
    for (size_t i = 0; i < emb.size() * sizeof(float); ++i) {
        hex.push_back(kHex[bytes[i] >> 4]);
        hex.push_back(kHex[bytes[i] & 0xF]);
    }
    std::ostringstream sql;
    sql << "INSERT INTO persons(label,embedding,updated_ms) VALUES('person',UNHEX('" << hex << "')," << NowMs() << ")";
    if (!db_.Query(sql.str(), error)) return -1;
    std::vector<MysqlRow> idRows;
    if (!db_.QueryRows("SELECT LAST_INSERT_ID() AS id", idRows, error) || idRows.empty()) return -1;
    return atoi(idRows[0].at("id").c_str());
}

bool DetectEngine::AnalyzeRecording(int recordingId, int cameraId, const std::string& path, std::string& error) {
    RecordReader reader;
    if (!reader.Open(path, recordKey_)) {
        error = "Cannot open recording";
        return false;
    }
    VideoDecoder decoder;
    Codec codec = static_cast<Codec>(reader.Header().videoCodec);
    if (!decoder.Open(codec == Codec::Unknown ? Codec::H264 : codec)) {
        error = "Decoder open failed";
        return false;
    }

    Tracker tracker;
    std::vector<VideoFrame> batch;
    std::vector<uint64_t> batchPts;
    int frameIndex = 0;
    std::map<int, std::vector<float>> trackEmb;

    auto flushBatch = [&]() -> bool {
        if (batch.empty()) return true;
        std::vector<std::vector<Detection>> dets;
        if (!yolo_.DetectBatch(batch, dets, error)) return false;
        for (size_t i = 0; i < batch.size(); ++i) {
            auto live = tracker.Update(dets[i], batchPts[i]);
            std::vector<Detection> persons;
            std::vector<int> personTrack;
            for (auto& obj : live) {
                if (obj.det.classId == 0) {
                    persons.push_back(obj.det);
                    personTrack.push_back(obj.trackId);
                }
            }
            std::vector<std::vector<float>> embs;
            if (!persons.empty()) {
                if (!osnet_.EmbedBatch(batch[i], persons, embs, error)) return false;
                for (size_t p = 0; p < embs.size(); ++p) {
                    trackEmb[personTrack[p]] = embs[p];
                    int pid = MatchOrCreatePerson(embs[p], error);
                    auto& tubes = const_cast<std::map<int, Tube>&>(tracker.Tubes());
                    auto it = tubes.find(personTrack[p]);
                    if (it != tubes.end()) {
                        it->second.embedding = embs[p];
                        it->second.personId = pid;
                    }
                }
            }
        }
        batch.clear();
        batchPts.clear();
        return true;
    };

    std::vector<MediaPacket> gop;
    while (reader.ReadNextGop(gop)) {
        for (const auto& pkt : gop) {
            if (!pkt.IsVideo()) continue;
            std::vector<VideoFrame> frames;
            decoder.Decode(pkt.payload.data(), pkt.payload.size(), pkt.ptsMs, frames);
            for (auto& f : frames) {
                if ((frameIndex++ % std::max(1, cfg_.frameStride)) != 0) continue;
                batch.push_back(std::move(f));
                batchPts.push_back(pkt.ptsMs);
                if (static_cast<int>(batch.size()) >= cfg_.batchSize) {
                    if (!flushBatch()) return false;
                }
            }
        }
    }
    std::vector<VideoFrame> tail;
    decoder.Flush(tail);
    if (!flushBatch()) return false;

    lastTubes_ = tracker.FinishedTubes();
    SaveResults(recordingId, cameraId, lastTubes_, error);
    if (progress_) {
        progress_("Finished recording " + std::to_string(recordingId) + " tubes=" + std::to_string(lastTubes_.size()));
    }
    return true;
}

void DetectEngine::SaveResults(int recordingId, int cameraId, const std::vector<Tube>& tubes, std::string& error) {
    for (const auto& t : tubes) {
        std::string hex;
        if (!t.embedding.empty()) {
            const auto* bytes = reinterpret_cast<const uint8_t*>(t.embedding.data());
            static const char* kHex = "0123456789ABCDEF";
            for (size_t i = 0; i < t.embedding.size() * sizeof(float); ++i) {
                hex.push_back(kHex[bytes[i] >> 4]);
                hex.push_back(kHex[bytes[i] & 0xF]);
            }
        }
        std::ostringstream sql;
        sql << "INSERT INTO tubes(recording_id,camera_id,track_id,class_id,class_name,start_ms,end_ms,person_id,embedding) VALUES("
            << recordingId << "," << cameraId << "," << t.trackId << "," << t.classId << ",'" << db_.Escape(t.className)
            << "'," << t.startMs << "," << t.endMs << "," << (t.personId >= 0 ? std::to_string(t.personId) : "NULL")
            << ",";
        if (hex.empty()) sql << "NULL)";
        else sql << "UNHEX('" << hex << "'))";
        db_.Query(sql.str(), error);

        for (const auto& s : t.samples) {
            std::ostringstream dsql;
            dsql << "INSERT INTO detections(recording_id,camera_id,track_id,class_id,class_name,pts_ms,x1,y1,x2,y2,score,person_id) VALUES("
                 << recordingId << "," << cameraId << "," << t.trackId << "," << t.classId << ",'"
                 << db_.Escape(t.className) << "'," << s.ptsMs << "," << s.x1 << "," << s.y1 << "," << s.x2 << ","
                 << s.y2 << "," << s.score << "," << (t.personId >= 0 ? std::to_string(t.personId) : "NULL") << ")";
            db_.Query(dsql.str(), error);
        }
    }
}

}  // namespace cms
