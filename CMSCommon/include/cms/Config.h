#pragma once

#include "cms/Types.h"
#include <string>

namespace cms {

struct MainServerConfig {
    MysqlConfig mysql;
    uint16_t cameraListenPort = 9100;
    uint16_t streamPort = 9200;
    std::string recordRoot = "D:\\CMS\\Recordings";
    int splitSeconds = 300;
    bool encrypt = true;
    std::string encryptPassword = "cms-record-key";
    int targetDelayMinMs = 400;
    int targetDelayMaxMs = 500;
    int maxCameras = 128;
};

struct DetectServerConfig {
    MysqlConfig mysql;
    std::string yoloModel = "models\\yolo26s.onnx";
    std::string osnetModel = "models\\osnet_x1_0.onnx";
    bool useGpu = false;
    int batchSize = 8;
    float confThreshold = 0.35f;
    float nmsThreshold = 0.45f;
    float reidThreshold = 0.55f;
    int frameStride = 2;
};

struct ClientConfig {
    MysqlConfig mysql;
    std::string serverHost = "127.0.0.1";
    uint16_t streamPort = 9200;
    StreamType preferredStream = StreamType::Sub;
};

bool LoadMainConfig(const std::string& path, MainServerConfig& cfg);
bool SaveMainConfig(const std::string& path, const MainServerConfig& cfg);
bool LoadDetectConfig(const std::string& path, DetectServerConfig& cfg);
bool SaveDetectConfig(const std::string& path, const DetectServerConfig& cfg);
bool LoadClientConfig(const std::string& path, ClientConfig& cfg);
bool SaveClientConfig(const std::string& path, const ClientConfig& cfg);

std::string WideToUtf8(const std::wstring& w);
std::wstring Utf8ToWide(const std::string& s);

}  // namespace cms
