#include "OsNetEmbedder.h"
#include "cms/Log.h"

#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace cms {
namespace {

constexpr int kH = 256;
constexpr int kW = 128;
const float kMean[3] = {0.485f, 0.456f, 0.406f};
const float kStd[3] = {0.229f, 0.224f, 0.225f};

void CropResize(const VideoFrame& frame, const Detection& box, std::vector<float>& nchw) {
    nchw.assign(3 * kH * kW, 0.f);
    int x1 = std::max(0, static_cast<int>(box.x1));
    int y1 = std::max(0, static_cast<int>(box.y1));
    int x2 = std::min(frame.width - 1, static_cast<int>(box.x2));
    int y2 = std::min(frame.height - 1, static_cast<int>(box.y2));
    int cw = std::max(1, x2 - x1);
    int ch = std::max(1, y2 - y1);
    for (int y = 0; y < kH; ++y) {
        int sy = y1 + y * ch / kH;
        for (int x = 0; x < kW; ++x) {
            int sx = x1 + x * cw / kW;
            const uint8_t* p = &frame.bgra[(static_cast<size_t>(sy) * frame.width + sx) * 4];
            float rgb[3] = {p[2] / 255.f, p[1] / 255.f, p[0] / 255.f};
            size_t idx = static_cast<size_t>(y * kW + x);
            nchw[0 * kH * kW + idx] = (rgb[0] - kMean[0]) / kStd[0];
            nchw[1 * kH * kW + idx] = (rgb[1] - kMean[1]) / kStd[1];
            nchw[2 * kH * kW + idx] = (rgb[2] - kMean[2]) / kStd[2];
        }
    }
}

}  // namespace

struct OsNetEmbedder::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "cms-osnet"};
    Ort::SessionOptions opts;
    std::unique_ptr<Ort::Session> session;
    std::string inputName;
    std::string outputName;
};

OsNetEmbedder::OsNetEmbedder() : impl_(std::make_unique<Impl>()) {}
OsNetEmbedder::~OsNetEmbedder() = default;

void OsNetEmbedder::L2Normalize(std::vector<float>& v) {
    double n = 0;
    for (float x : v) n += static_cast<double>(x) * x;
    n = std::sqrt(n);
    if (n < 1e-12) return;
    for (float& x : v) x = static_cast<float>(x / n);
}

float OsNetEmbedder::Cosine(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size() || a.empty()) return 0;
    double dot = 0, na = 0, nb = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        dot += a[i] * b[i];
        na += a[i] * a[i];
        nb += b[i] * b[i];
    }
    if (na <= 0 || nb <= 0) return 0;
    return static_cast<float>(dot / (std::sqrt(na) * std::sqrt(nb)));
}

bool OsNetEmbedder::Load(const std::string& modelPath, bool useGpu, int batchSize, std::string& error) {
    try {
        batchSize_ = std::max(1, batchSize);
        impl_->opts = Ort::SessionOptions();
        impl_->opts.SetIntraOpNumThreads(2);
        impl_->opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        if (useGpu) {
            try {
                OrtCUDAProviderOptions cuda{};
                impl_->opts.AppendExecutionProvider_CUDA(cuda);
            } catch (const std::exception& ex) {
                CMS_WARN("OSNet CUDA unavailable: %s", ex.what());
            }
        }
        std::wstring wpath(modelPath.begin(), modelPath.end());
        impl_->session = std::make_unique<Ort::Session>(impl_->env, wpath.c_str(), impl_->opts);
        Ort::AllocatorWithDefaultOptions alloc;
        impl_->inputName = impl_->session->GetInputNameAllocated(0, alloc).get();
        impl_->outputName = impl_->session->GetOutputNameAllocated(0, alloc).get();
        CMS_INFO("OSNet loaded, batch %d", batchSize_);
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

bool OsNetEmbedder::EmbedBatch(const VideoFrame& frame, const std::vector<Detection>& persons,
                               std::vector<std::vector<float>>& embeddings, std::string& error) {
    embeddings.assign(persons.size(), {});
    if (!impl_->session || persons.empty()) return true;
    try {
        size_t offset = 0;
        while (offset < persons.size()) {
            size_t n = std::min(static_cast<size_t>(batchSize_), persons.size() - offset);
            std::vector<float> input(n * 3 * kH * kW);
            std::vector<float> one;
            for (size_t i = 0; i < n; ++i) {
                CropResize(frame, persons[offset + i], one);
                memcpy(input.data() + i * one.size(), one.data(), one.size() * sizeof(float));
            }
            std::array<int64_t, 4> shape{static_cast<int64_t>(n), 3, kH, kW};
            Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            Ort::Value tensor =
                Ort::Value::CreateTensor<float>(mem, input.data(), input.size(), shape.data(), shape.size());
            const char* inNames[] = {impl_->inputName.c_str()};
            const char* outNames[] = {impl_->outputName.c_str()};
            auto outputs = impl_->session->Run(Ort::RunOptions{nullptr}, inNames, &tensor, 1, outNames, 1);
            float* data = outputs[0].GetTensorMutableData<float>();
            auto outShape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
            int dim = 512;
            if (outShape.size() >= 2) dim = static_cast<int>(outShape.back());
            for (size_t i = 0; i < n; ++i) {
                std::vector<float> emb(data + i * dim, data + (i + 1) * dim);
                L2Normalize(emb);
                embeddings[offset + i] = std::move(emb);
            }
            offset += n;
        }
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

}  // namespace cms
