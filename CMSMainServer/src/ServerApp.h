#pragma once

#include "cms/Config.h"
#include "cms/Mysql.h"
#include "CameraSession.h"
#include "Streamer.h"
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace cms {

class ServerApp {
public:
    bool Init();
    void Shutdown();

    bool ConnectMysql(const MysqlConfig& cfg, std::string& error);
    bool LoadCamerasFromDb(std::string& error);
    bool AddCamera(const CameraInfo& cam, std::string& error);
    bool StartAll();
    void StopAll();
    bool StartServices();

    MainServerConfig& Config() { return cfg_; }
    MysqlClient& Db() { return db_; }
    std::vector<CameraInfo> Cameras() const;
    int ActiveCameras() const;
    int StreamClients() const;
    int LastDelayMs() const;
    std::string StatusText() const;

private:
    MainServerConfig cfg_;
    MysqlClient db_;
    LiveHub hub_;
    Recorder recorder_;
    std::unique_ptr<Streamer> streamer_;
    std::map<uint32_t, std::unique_ptr<CameraSession>> sessions_;
    mutable std::mutex mu_;
    uint8_t recordKey_[kAesKeyLen]{};
    bool servicesStarted_ = false;
};

}  // namespace cms
