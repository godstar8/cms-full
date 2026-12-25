#include "Tracker.h"
#include <algorithm>
#include <cmath>

namespace cms {

void Tracker::Reset() {
    nextId_ = 1;
    tracks_.clear();
    tubes_.clear();
}

float Tracker::IoU(const Detection& a, const Detection& b) {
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

std::vector<TrackedObject> Tracker::Update(const std::vector<Detection>& dets, uint64_t ptsMs) {
    std::vector<int> detUsed(dets.size(), 0);
    std::vector<int> trkUsed(tracks_.size(), 0);

    struct Pair { float iou; int t; int d; };
    std::vector<Pair> pairs;
    for (size_t t = 0; t < tracks_.size(); ++t) {
        for (size_t d = 0; d < dets.size(); ++d) {
            if (tracks_[t].det.classId != dets[d].classId) continue;
            float iou = IoU(tracks_[t].det, dets[d]);
            if (iou >= 0.3f) pairs.push_back({iou, static_cast<int>(t), static_cast<int>(d)});
        }
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.iou > b.iou; });
    for (const auto& p : pairs) {
        if (trkUsed[p.t] || detUsed[p.d]) continue;
        trkUsed[p.t] = 1;
        detUsed[p.d] = 1;
        tracks_[p.t].det = dets[p.d];
        tracks_[p.t].hits++;
        tracks_[p.t].missed = 0;
        tracks_[p.t].age++;
    }
    for (size_t t = 0; t < tracks_.size(); ++t) {
        if (!trkUsed[t]) {
            tracks_[t].missed++;
            tracks_[t].age++;
        }
    }
    for (size_t d = 0; d < dets.size(); ++d) {
        if (detUsed[d]) continue;
        Track tr;
        tr.id = nextId_++;
        tr.det = dets[d];
        tr.hits = 1;
        tracks_.push_back(tr);
    }

    std::vector<TrackedObject> live;
    std::vector<Track> kept;
    for (auto& tr : tracks_) {
        if (tr.missed > 15) continue;
        kept.push_back(tr);
        if (tr.missed == 0) {
            TrackedObject o;
            o.trackId = tr.id;
            o.det = tr.det;
            o.embedding = tr.embedding;
            o.personId = tr.personId;
            live.push_back(o);

            Tube& tube = tubes_[tr.id];
            if (tube.samples.empty()) {
                tube.trackId = tr.id;
                tube.classId = tr.det.classId;
                tube.className = tr.det.className;
                tube.startMs = ptsMs;
            }
            tube.endMs = ptsMs;
            tube.personId = tr.personId;
            TubeSample s;
            s.ptsMs = ptsMs;
            s.x1 = tr.det.x1;
            s.y1 = tr.det.y1;
            s.x2 = tr.det.x2;
            s.y2 = tr.det.y2;
            s.score = tr.det.score;
            tube.samples.push_back(s);
        }
    }
    tracks_.swap(kept);
    return live;
}

std::vector<Tube> Tracker::FinishedTubes() const {
    std::vector<Tube> out;
    for (const auto& kv : tubes_) out.push_back(kv.second);
    return out;
}

}  // namespace cms
