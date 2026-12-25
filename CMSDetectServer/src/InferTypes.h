#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cms {

struct Detection {
    int classId = 0;
    std::string className;
    float score = 0;
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

struct TrackedObject {
    int trackId = 0;
    Detection det;
    std::vector<float> embedding;
    int personId = -1;
};

struct TubeSample {
    uint64_t ptsMs = 0;
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    float score = 0;
};

struct Tube {
    int trackId = 0;
    int classId = 0;
    std::string className;
    uint64_t startMs = 0;
    uint64_t endMs = 0;
    int personId = -1;
    std::vector<float> embedding;
    std::vector<TubeSample> samples;
};

inline const char* CocoName(int id) {
    static const char* kNames[] = {
        "person","bicycle","car","motorcycle","airplane","bus","train","truck","boat","traffic light",
        "fire hydrant","stop sign","parking meter","bench","bird","cat","dog","horse","sheep","cow",
        "elephant","bear","zebra","giraffe","backpack","umbrella","handbag","tie","suitcase","frisbee",
        "skis","snowboard","sports ball","kite","baseball bat","baseball glove","skateboard","surfboard",
        "tennis racket","bottle","wine glass","cup","fork","knife","spoon","bowl","banana","apple",
        "sandwich","orange","broccoli","carrot","hot dog","pizza","donut","cake","chair","couch",
        "potted plant","bed","dining table","toilet","tv","laptop","mouse","remote","keyboard","cell phone",
        "microwave","oven","toaster","sink","refrigerator","book","clock","vase","scissors","teddy bear",
        "hair drier","toothbrush"};
    if (id >= 0 && id < 80) return kNames[id];
    return "object";
}

}  // namespace cms
