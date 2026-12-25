#pragma once

#include "InferTypes.h"
#include <map>
#include <vector>

namespace cms {

class Tracker {
public:
    void Reset();
    std::vector<TrackedObject> Update(const std::vector<Detection>& dets, uint64_t ptsMs);
    const std::map<int, Tube>& Tubes() const { return tubes_; }
    std::vector<Tube> FinishedTubes() const;

private:
    struct Track {
        int id = 0;
        Detection det;
        int age = 0;
        int hits = 0;
        int missed = 0;
        std::vector<float> embedding;
        int personId = -1;
    };

    static float IoU(const Detection& a, const Detection& b);

    int nextId_ = 1;
    std::vector<Track> tracks_;
    std::map<int, Tube> tubes_;
};

}  // namespace cms
