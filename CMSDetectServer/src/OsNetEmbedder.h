#pragma once

#include "cms/Decoder.h"
#include "InferTypes.h"
#include <memory>
#include <string>
#include <vector>

namespace cms {

class OsNetEmbedder {
public:
    OsNetEmbedder();
    ~OsNetEmbedder();

    bool Load(const std::string& modelPath, bool useGpu, int batchSize, std::string& error);
    bool EmbedBatch(const VideoFrame& frame, const std::vector<Detection>& persons,
                    std::vector<std::vector<float>>& embeddings, std::string& error);
    static float Cosine(const std::vector<float>& a, const std::vector<float>& b);
    static void L2Normalize(std::vector<float>& v);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    int batchSize_ = 8;
};

}  // namespace cms
