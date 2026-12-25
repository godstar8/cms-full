#pragma once

#include "cms/Config.h"
#include "cms/Mysql.h"
#include "YoloDetector.h"
#include "OsNetEmbedder.h"
#include "Tracker.h"
#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace cms {

class DetectEngine {
public:
    using ProgressFn = std::function<void(const std::string&)>;

    bool ConnectMysql(const MysqlConfig& cfg, std::string& error);
    bool LoadModels(const DetectServerConfig& cfg, std::string& error);
    bool Start(ProgressFn progress);
    void Stop();
    bool Running() const { return running_; }
    MysqlClient& Db() { return db_; }
    const std::vector<Tube>& LastTubes() const { return lastTubes_; }

private:
    void Worker();
    bool AnalyzeRecording(int recordingId, int cameraId, const std::string& path, std::string& error);
    int MatchOrCreatePerson(const std::vector<float>& emb, std::string& error);
    void SaveResults(int recordingId, int cameraId, const std::vector<Tube>& tubes, std::string& error);

    DetectServerConfig cfg_;
    MysqlClient db_;
    YoloDetector yolo_;
    OsNetEmbedder osnet_;
    std::thread worker_;
    std::atomic<bool> running_{false};
    ProgressFn progress_;
    std::vector<Tube> lastTubes_;
    uint8_t recordKey_[32]{};
};

}  // namespace cms
