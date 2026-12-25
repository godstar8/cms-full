#include "ServerApp.h"
#include "cms/Crypto.h"
#include "cms/Log.h"

#include <sstream>
#include <cstring>

namespace cms {

bool ServerApp::Init() {
    NetInit();
    LoadMainConfig("cms_main.ini", cfg_);
    std::vector<uint8_t> salt(16, 0x43);
    auto key = DeriveKey(cfg_.encryptPassword, salt);
    memcpy(recordKey_, key.data(), kAesKeyLen);
    streamer_ = std::make_unique<Streamer>(&hub_, cfg_.targetDelayMinMs, cfg_.targetDelayMaxMs);
    return true;
}

void ServerApp::Shutdown() {
    StopAll();
    if (streamer_) streamer_->Stop();
    recorder_.FlushAll();
    db_.Close();
    SaveMainConfig("cms_main.ini", cfg_);
    NetShutdown();
}

bool ServerApp::ConnectMysql(const MysqlConfig& cfg, std::string& error) {
    cfg_.mysql = cfg;
    if (!db_.Connect(cfg, error)) return false;
    if (!db_.EnsureSchema(error)) return false;
    recorder_.Configure(cfg_.recordRoot, cfg_.splitSeconds, cfg_.encrypt, recordKey_, &db_);
    SaveMainConfig("cms_main.ini", cfg_);
    CMS_INFO("MySQL connected %s:%u", cfg.host.c_str(), cfg.port);
    return true;
}

bool ServerApp::LoadCamerasFromDb(std::string& error) {
    std::vector<MysqlRow> rows;
    if (!db_.QueryRows("SELECT id,name,host,port,transport,main_path,sub_path,username,password,enabled FROM cameras",
                       rows, error)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mu_);
    sessions_.clear();
    for (const auto& r : rows) {
        CameraInfo c;
        c.id = static_cast<uint32_t>(atoi(r.at("id").c_str()));
        c.name = r.at("name");
        c.host = r.at("host");
        c.port = static_cast<uint16_t>(atoi(r.at("port").c_str()));
        std::string t = r.at("transport");
        if (t == "tcp") c.transport = Transport::Tcp;
        else if (t == "udp") c.transport = Transport::Udp;
        else if (t == "rtsp_udp") c.transport = Transport::RtspUdp;
        else c.transport = Transport::RtspTcp;
        c.mainPath = r.at("main_path");
        c.subPath = r.at("sub_path");
        c.user = r.at("username");
        c.password = r.at("password");
        c.enabled = r.at("enabled") != "0";
        sessions_[c.id] = std::make_unique<CameraSession>(c, &hub_, &recorder_);
    }
    return true;
}

bool ServerApp::AddCamera(const CameraInfo& cam, std::string& error) {
    if (db_.Connected()) {
        std::ostringstream sql;
        const char* t = "rtsp_tcp";
        if (cam.transport == Transport::Tcp) t = "tcp";
        else if (cam.transport == Transport::Udp) t = "udp";
        else if (cam.transport == Transport::RtspUdp) t = "rtsp_udp";
        sql << "INSERT INTO cameras(name,host,port,transport,main_path,sub_path,username,password,enabled) VALUES('"
            << db_.Escape(cam.name) << "','" << db_.Escape(cam.host) << "'," << cam.port << ",'" << t << "','"
            << db_.Escape(cam.mainPath) << "','" << db_.Escape(cam.subPath) << "','" << db_.Escape(cam.user) << "','"
            << db_.Escape(cam.password) << "',1)";
        if (!db_.Query(sql.str(), error)) return false;
        return LoadCamerasFromDb(error);
    }
    std::lock_guard<std::mutex> lock(mu_);
    CameraInfo c = cam;
    if (c.id == 0) c.id = static_cast<uint32_t>(sessions_.size() + 1);
    sessions_[c.id] = std::make_unique<CameraSession>(c, &hub_, &recorder_);
    return true;
}

bool ServerApp::StartServices() {
    recorder_.Configure(cfg_.recordRoot, cfg_.splitSeconds, cfg_.encrypt, recordKey_, db_.Connected() ? &db_ : nullptr);
    if (!streamer_->Start(cfg_.streamPort)) return false;
    servicesStarted_ = true;
    return true;
}

bool ServerApp::StartAll() {
    if (!servicesStarted_ && !StartServices()) return false;
    std::lock_guard<std::mutex> lock(mu_);
    int n = 0;
    for (auto& kv : sessions_) {
        if (!kv.second->Info().enabled) continue;
        kv.second->Start();
        if (++n >= cfg_.maxCameras) break;
    }
    CMS_INFO("Started %d camera sessions", n);
    return true;
}

void ServerApp::StopAll() {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& kv : sessions_) kv.second->Stop();
}

std::vector<CameraInfo> ServerApp::Cameras() const {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<CameraInfo> out;
    for (const auto& kv : sessions_) out.push_back(kv.second->Info());
    return out;
}

int ServerApp::ActiveCameras() const {
    std::lock_guard<std::mutex> lock(mu_);
    int n = 0;
    for (const auto& kv : sessions_) if (kv.second->Running()) ++n;
    return n;
}

int ServerApp::StreamClients() const { return streamer_ ? streamer_->ClientCount() : 0; }
int ServerApp::LastDelayMs() const { return streamer_ ? streamer_->LastDelayMs() : 0; }

std::string ServerApp::StatusText() const {
    std::ostringstream ss;
    ss << "Cameras active: " << ActiveCameras() << " / " << Cameras().size()
       << "    Clients: " << StreamClients()
       << "    Last stream delay: " << LastDelayMs() << " ms"
       << "    MySQL: " << (db_.Connected() ? "connected" : "offline");
    return ss.str();
}

}  // namespace cms
