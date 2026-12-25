#include "YoloDetector.h"
#include "cms/Log.h"

#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace cms {
namespace {

struct Letterbox {
    float scale = 1.f;
    int padX = 0;
    int padY = 0;
};

void LetterboxBgra(const VideoFrame& frame, int dst, std::vector<float>& nchw, Letterbox& lb) {
    nchw.assign(static_cast<size_t>(3 * dst * dst), 114.f / 255.f);
    if (frame.width <= 0 || frame.height <= 0 || frame.bgra.empty()) return;
    lb.scale = std::min(dst / static_cast<float>(frame.width), dst / static_cast<float>(frame.height));
    int nw = std::max(1, static_cast<int>(std::round(frame.width * lb.scale)));
    int nh = std::max(1, static_cast<int>(std::round(frame.height * lb.scale)));
    lb.padX = (dst - nw) / 2;
    lb.padY = (dst - nh) / 2;
    for (int y = 0; y < nh; ++y) {
        int sy = std::min(frame.height - 1, static_cast<int>(y / lb.scale));
        for (int x = 0; x < nw; ++x) {
            int sx = std::min(frame.width - 1, static_cast<int>(x / lb.scale));
            const uint8_t* p = &frame.bgra[(static_cast<size_t>(sy) * frame.width + sx) * 4];
            int dx = x + lb.padX;
            int dy = y + lb.padY;
            size_t idx = static_cast<size_t>(dy * dst + dx);
            nchw[0 * dst * dst + idx] = p[2] / 255.f;
            nchw[1 * dst * dst + idx] = p[1] / 255.f;
            nchw[2 * dst * dst + idx] = p[0] / 255.f;
        }
    }
}

float IoU(const Detection& a, const Detection& b) {
    float xx1 = std::max(a.x1, b.x1);
    float yy1 = std::max(a.y1, b.y1);
    float xx2 = std::min(a.x2, b.x2);
    float yy2 = std::min(a.y2, b.y2);
    float w = std::max(0.f, xx2 - xx1);
    float h = std::max(0.f, yy2 - yy1);
    float inter = w * h;
    float areaA = std::max(0.f, a.x2 - a.x1) * std::max(0.f, a.y2 - a.y1);
    float areaB = std::max(0.f, b.x2 - b.x1) * std::max(0.f, b.y2 - b.y1);
    float uni = areaA + areaB - inter;
    return uni > 0 ? inter / uni : 0;
}

void Nms(std::vector<Detection>& dets, float thr) {
    std::sort(dets.begin(), dets.end(), [](const Detection& a, const Detection& b) { return a.score > b.score; });
    std::vector<Detection> keep;
    std::vector<char> removed(dets.size(), 0);
    for (size_t i = 0; i < dets.size(); ++i) {
        if (removed[i]) continue;
        keep.push_back(dets[i]);
        for (size_t j = i + 1; j < dets.size(); ++j) {
            if (!removed[j] && dets[i].classId == dets[j].classId && IoU(dets[i], dets[j]) > thr) removed[j] = 1;
        }
    }
    dets.swap(keep);
}

void MapBack(Detection& d, const Letterbox& lb, int srcW, int srcH) {
    d.x1 = (d.x1 - lb.padX) / lb.scale;
    d.y1 = (d.y1 - lb.padY) / lb.scale;
    d.x2 = (d.x2 - lb.padX) / lb.scale;
    d.y2 = (d.y2 - lb.padY) / lb.scale;
    d.x1 = std::max(0.f, std::min(d.x1, static_cast<float>(srcW - 1)));
    d.y1 = std::max(0.f, std::min(d.y1, static_cast<float>(srcH - 1)));
    d.x2 = std::max(0.f, std::min(d.x2, static_cast<float>(srcW - 1)));
    d.y2 = std::max(0.f, std::min(d.y2, static_cast<float>(srcH - 1)));
}

}  // namespace

struct YoloDetector::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "cms-yolo"};
    Ort::SessionOptions opts;
    std::unique_ptr<Ort::Session> session;
    std::string inputName;
    std::string outputName;
    int inputSize = 640;
    int modelBatch = 1;
};

YoloDetector::YoloDetector() : impl_(std::make_unique<Impl>()) {}
YoloDetector::~YoloDetector() = default;

void YoloDetector::SetThresholds(float conf, float nms) {
    conf_ = conf;
    nms_ = nms;
}

bool YoloDetector::Load(const std::string& modelPath, bool useGpu, int batchSize, std::string& error) {
    try {
        batchSize_ = std::max(1, batchSize);
        impl_->opts = Ort::SessionOptions();
        impl_->opts.SetIntraOpNumThreads(2);
        impl_->opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        usingGpu_ = false;
        if (useGpu) {
            try {
                OrtCUDAProviderOptions cuda{};
                cuda.device_id = 0;
                impl_->opts.AppendExecutionProvider_CUDA(cuda);
                usingGpu_ = true;
            } catch (const std::exception& ex) {
                CMS_WARN("CUDA provider unavailable, using CPU: %s", ex.what());
                usingGpu_ = false;
            }
        }
        std::wstring wpath(modelPath.begin(), modelPath.end());
        impl_->session = std::make_unique<Ort::Session>(impl_->env, wpath.c_str(), impl_->opts);
        Ort::AllocatorWithDefaultOptions alloc;
        impl_->inputName = impl_->session->GetInputNameAllocated(0, alloc).get();
        impl_->outputName = impl_->session->GetOutputNameAllocated(0, alloc).get();
        auto typeInfo = impl_->session->GetInputTypeInfo(0).GetTensorTypeAndShapeInfo();
        auto shape = typeInfo.GetShape();
        if (shape.size() == 4 && shape[2] > 0) impl_->inputSize = static_cast<int>(shape[2]);
        impl_->modelBatch = (shape.size() == 4 && shape[0] > 0) ? static_cast<int>(shape[0]) : batchSize_;
        CMS_INFO("YOLO26s loaded (%s), input %d, model batch %d, requested batch %d",
                 usingGpu_ ? "GPU" : "CPU", impl_->inputSize, impl_->modelBatch, batchSize_);
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

bool YoloDetector::DetectBatch(const std::vector<VideoFrame>& frames, std::vector<std::vector<Detection>>& out,
                               std::string& error) {
    out.assign(frames.size(), {});
    if (!impl_->session || frames.empty()) return true;
    const int step = std::max(1, impl_->modelBatch);
    if (static_cast<int>(frames.size()) > step) {
        for (size_t off = 0; off < frames.size(); off += static_cast<size_t>(step)) {
            size_t nchunk = std::min(static_cast<size_t>(step), frames.size() - off);
            std::vector<VideoFrame> chunk(frames.begin() + static_cast<std::ptrdiff_t>(off),
                                          frames.begin() + static_cast<std::ptrdiff_t>(off + nchunk));
            std::vector<std::vector<Detection>> part;
            if (!DetectBatch(chunk, part, error)) return false;
            for (size_t i = 0; i < part.size(); ++i) out[off + i] = std::move(part[i]);
        }
        return true;
    }
    try {
        const int dst = impl_->inputSize;
        const int64_t n = static_cast<int64_t>(frames.size());
        std::vector<float> input(static_cast<size_t>(n * 3 * dst * dst));
        std::vector<Letterbox> lbs(frames.size());
        std::vector<float> one;
        for (size_t i = 0; i < frames.size(); ++i) {
            LetterboxBgra(frames[i], dst, one, lbs[i]);
            memcpy(input.data() + i * one.size(), one.data(), one.size() * sizeof(float));
        }
        std::array<int64_t, 4> shape{n, 3, dst, dst};
        Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        Ort::Value tensor = Ort::Value::CreateTensor<float>(mem, input.data(), input.size(), shape.data(), shape.size());
        const char* inNames[] = {impl_->inputName.c_str()};
        const char* outNames[] = {impl_->outputName.c_str()};
        auto outputs = impl_->session->Run(Ort::RunOptions{nullptr}, inNames, &tensor, 1, outNames, 1);
        float* data = outputs[0].GetTensorMutableData<float>();
        auto outShape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();

        auto parseEnd2End = [&](int64_t rows, int64_t cols, int batchIndex) {
            std::vector<Detection> dets;
            for (int64_t r = 0; r < rows; ++r) {
                const float* row = data + (batchIndex * rows + r) * cols;
                float score = row[4];
                if (score < conf_) continue;
                Detection d;
                d.x1 = row[0];
                d.y1 = row[1];
                d.x2 = row[2];
                d.y2 = row[3];
                d.score = score;
                d.classId = static_cast<int>(row[5]);
                d.className = CocoName(d.classId);
                MapBack(d, lbs[static_cast<size_t>(batchIndex)], frames[static_cast<size_t>(batchIndex)].width,
                        frames[static_cast<size_t>(batchIndex)].height);
                dets.push_back(d);
            }
            out[static_cast<size_t>(batchIndex)] = std::move(dets);
        };

        auto parseRaw = [&](int64_t attrs, int64_t anchors, int batchIndex) {
            std::vector<Detection> dets;
            const float* base = data + batchIndex * attrs * anchors;
            int classes = static_cast<int>(attrs - 4);
            for (int64_t a = 0; a < anchors; ++a) {
                int best = 0;
                float bestScore = 0;
                for (int c = 0; c < classes; ++c) {
                    float s = base[(4 + c) * anchors + a];
                    if (s > bestScore) {
                        bestScore = s;
                        best = c;
                    }
                }
                if (bestScore < conf_) continue;
                float cx = base[0 * anchors + a];
                float cy = base[1 * anchors + a];
                float w = base[2 * anchors + a];
                float h = base[3 * anchors + a];
                Detection d;
                d.x1 = cx - w * 0.5f;
                d.y1 = cy - h * 0.5f;
                d.x2 = cx + w * 0.5f;
                d.y2 = cy + h * 0.5f;
                d.score = bestScore;
                d.classId = best;
                d.className = CocoName(best);
                MapBack(d, lbs[static_cast<size_t>(batchIndex)], frames[static_cast<size_t>(batchIndex)].width,
                        frames[static_cast<size_t>(batchIndex)].height);
                dets.push_back(d);
            }
            Nms(dets, nms_);
            out[static_cast<size_t>(batchIndex)] = std::move(dets);
        };

        if (outShape.size() == 3 && outShape[2] == 6) {
            for (int64_t b = 0; b < n; ++b) parseEnd2End(outShape[1], outShape[2], static_cast<int>(b));
        } else if (outShape.size() == 3 && outShape[1] == 6) {
            // some exports are [N,6,M]
            for (int64_t b = 0; b < n; ++b) {
                std::vector<Detection> dets;
                int64_t rows = outShape[2];
                const float* base = data + b * 6 * rows;
                for (int64_t r = 0; r < rows; ++r) {
                    float score = base[4 * rows + r];
                    if (score < conf_) continue;
                    Detection d;
                    d.x1 = base[0 * rows + r];
                    d.y1 = base[1 * rows + r];
                    d.x2 = base[2 * rows + r];
                    d.y2 = base[3 * rows + r];
                    d.score = score;
                    d.classId = static_cast<int>(base[5 * rows + r]);
                    d.className = CocoName(d.classId);
                    MapBack(d, lbs[static_cast<size_t>(b)], frames[static_cast<size_t>(b)].width,
                            frames[static_cast<size_t>(b)].height);
                    dets.push_back(d);
                }
                out[static_cast<size_t>(b)] = std::move(dets);
            }
        } else if (outShape.size() == 3) {
            int64_t attrs = outShape[1];
            int64_t anchors = outShape[2];
            if (attrs < anchors) {
                for (int64_t b = 0; b < n; ++b) parseRaw(attrs, anchors, static_cast<int>(b));
            } else {
                // [N, anchors, attrs]
                for (int64_t b = 0; b < n; ++b) {
                    std::vector<Detection> dets;
                    const float* base = data + b * attrs * anchors;
                    int classes = static_cast<int>(anchors - 4);
                    for (int64_t a = 0; a < attrs; ++a) {
                        const float* row = base + a * anchors;
                        int best = 0;
                        float bestScore = 0;
                        for (int c = 0; c < classes; ++c) {
                            if (row[4 + c] > bestScore) {
                                bestScore = row[4 + c];
                                best = c;
                            }
                        }
                        if (bestScore < conf_) continue;
                        Detection d;
                        d.x1 = row[0] - row[2] * 0.5f;
                        d.y1 = row[1] - row[3] * 0.5f;
                        d.x2 = row[0] + row[2] * 0.5f;
                        d.y2 = row[1] + row[3] * 0.5f;
                        d.score = bestScore;
                        d.classId = best;
                        d.className = CocoName(best);
                        MapBack(d, lbs[static_cast<size_t>(b)], frames[static_cast<size_t>(b)].width,
                                frames[static_cast<size_t>(b)].height);
                        dets.push_back(d);
                    }
                    Nms(dets, nms_);
                    out[static_cast<size_t>(b)] = std::move(dets);
                }
            }
        }
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

}  // namespace cms
