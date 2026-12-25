#include "cms/Config.h"

#include <windows.h>
#include <fstream>
#include <sstream>
#include <map>

namespace cms {
namespace {

std::map<std::string, std::string> ReadIni(const std::string& path) {
    std::map<std::string, std::string> kv;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return kv;
}

void WriteIni(const std::string& path, const std::vector<std::pair<std::string, std::string>>& kv) {
    std::ofstream f(path, std::ios::trunc);
    for (const auto& p : kv) f << p.first << "=" << p.second << "\n";
}

std::string Get(const std::map<std::string, std::string>& kv, const std::string& k, const std::string& def) {
    auto it = kv.find(k);
    return it == kv.end() ? def : it->second;
}

int GetInt(const std::map<std::string, std::string>& kv, const std::string& k, int def) {
    auto it = kv.find(k);
    if (it == kv.end() || it->second.empty()) return def;
    return atoi(it->second.c_str());
}

}  // namespace

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}

bool LoadMainConfig(const std::string& path, MainServerConfig& cfg) {
    auto kv = ReadIni(path);
    if (kv.empty()) return false;
    cfg.mysql.host = Get(kv, "mysql.host", cfg.mysql.host);
    cfg.mysql.port = static_cast<uint16_t>(GetInt(kv, "mysql.port", cfg.mysql.port));
    cfg.mysql.user = Get(kv, "mysql.user", cfg.mysql.user);
    cfg.mysql.password = Get(kv, "mysql.password", cfg.mysql.password);
    cfg.mysql.database = Get(kv, "mysql.database", cfg.mysql.database);
    cfg.cameraListenPort = static_cast<uint16_t>(GetInt(kv, "camera.listen", cfg.cameraListenPort));
    cfg.streamPort = static_cast<uint16_t>(GetInt(kv, "stream.port", cfg.streamPort));
    cfg.recordRoot = Get(kv, "record.root", cfg.recordRoot);
    cfg.splitSeconds = GetInt(kv, "record.split", cfg.splitSeconds);
    cfg.encrypt = GetInt(kv, "record.encrypt", cfg.encrypt ? 1 : 0) != 0;
    cfg.encryptPassword = Get(kv, "record.password", cfg.encryptPassword);
    cfg.maxCameras = GetInt(kv, "camera.max", cfg.maxCameras);
    return true;
}

bool SaveMainConfig(const std::string& path, const MainServerConfig& cfg) {
    WriteIni(path, {
        {"mysql.host", cfg.mysql.host},
        {"mysql.port", std::to_string(cfg.mysql.port)},
        {"mysql.user", cfg.mysql.user},
        {"mysql.password", cfg.mysql.password},
        {"mysql.database", cfg.mysql.database},
        {"camera.listen", std::to_string(cfg.cameraListenPort)},
        {"stream.port", std::to_string(cfg.streamPort)},
        {"record.root", cfg.recordRoot},
        {"record.split", std::to_string(cfg.splitSeconds)},
        {"record.encrypt", cfg.encrypt ? "1" : "0"},
        {"record.password", cfg.encryptPassword},
        {"camera.max", std::to_string(cfg.maxCameras)},
    });
    return true;
}

bool LoadDetectConfig(const std::string& path, DetectServerConfig& cfg) {
    auto kv = ReadIni(path);
    if (kv.empty()) return false;
    cfg.mysql.host = Get(kv, "mysql.host", cfg.mysql.host);
    cfg.mysql.port = static_cast<uint16_t>(GetInt(kv, "mysql.port", cfg.mysql.port));
    cfg.mysql.user = Get(kv, "mysql.user", cfg.mysql.user);
    cfg.mysql.password = Get(kv, "mysql.password", cfg.mysql.password);
    cfg.mysql.database = Get(kv, "mysql.database", cfg.mysql.database);
    cfg.yoloModel = Get(kv, "model.yolo", cfg.yoloModel);
    cfg.osnetModel = Get(kv, "model.osnet", cfg.osnetModel);
    cfg.useGpu = GetInt(kv, "infer.gpu", 0) != 0;
    cfg.batchSize = GetInt(kv, "infer.batch", cfg.batchSize);
    cfg.frameStride = GetInt(kv, "infer.stride", cfg.frameStride);
    return true;
}

bool SaveDetectConfig(const std::string& path, const DetectServerConfig& cfg) {
    WriteIni(path, {
        {"mysql.host", cfg.mysql.host},
        {"mysql.port", std::to_string(cfg.mysql.port)},
        {"mysql.user", cfg.mysql.user},
        {"mysql.password", cfg.mysql.password},
        {"mysql.database", cfg.mysql.database},
        {"model.yolo", cfg.yoloModel},
        {"model.osnet", cfg.osnetModel},
        {"infer.gpu", cfg.useGpu ? "1" : "0"},
        {"infer.batch", std::to_string(cfg.batchSize)},
        {"infer.stride", std::to_string(cfg.frameStride)},
    });
    return true;
}

bool LoadClientConfig(const std::string& path, ClientConfig& cfg) {
    auto kv = ReadIni(path);
    if (kv.empty()) return false;
    cfg.mysql.host = Get(kv, "mysql.host", cfg.mysql.host);
    cfg.mysql.port = static_cast<uint16_t>(GetInt(kv, "mysql.port", cfg.mysql.port));
    cfg.mysql.user = Get(kv, "mysql.user", cfg.mysql.user);
    cfg.mysql.password = Get(kv, "mysql.password", cfg.mysql.password);
    cfg.mysql.database = Get(kv, "mysql.database", cfg.mysql.database);
    cfg.serverHost = Get(kv, "server.host", cfg.serverHost);
    cfg.streamPort = static_cast<uint16_t>(GetInt(kv, "server.port", cfg.streamPort));
    cfg.preferredStream = GetInt(kv, "stream.sub", 1) ? StreamType::Sub : StreamType::Main;
    return true;
}

bool SaveClientConfig(const std::string& path, const ClientConfig& cfg) {
    WriteIni(path, {
        {"mysql.host", cfg.mysql.host},
        {"mysql.port", std::to_string(cfg.mysql.port)},
        {"mysql.user", cfg.mysql.user},
        {"mysql.password", cfg.mysql.password},
        {"mysql.database", cfg.mysql.database},
        {"server.host", cfg.serverHost},
        {"server.port", std::to_string(cfg.streamPort)},
        {"stream.sub", cfg.preferredStream == StreamType::Sub ? "1" : "0"},
    });
    return true;
}

}  // namespace cms
