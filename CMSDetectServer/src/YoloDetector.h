#pragma once

#include "InferTypes.h"
#include "cms/Decoder.h"
#include <memory>
#include <string>
#include <vector>

namespace cms {

class YoloDetector {
public:
    YoloDetector();
    ~YoloDetector();

    bool Load(const std::string& modelPath, bool useGpu, int batchSize, std::string& error);
    void SetThresholds(float conf, float nms);
    int BatchSize() const { return batchSize_; }
    bool UsingGpu() const { return usingGpu_; }

    bool DetectBatch(const std::vector<VideoFrame>& frames, std::vector<std::vector<Detection>>& out, std::string& error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    int batchSize_ = 1;
    bool usingGpu_ = false;
    float conf_ = 0.35f;
    float nms_ = 0.45f;
};

}  // namespace cms
