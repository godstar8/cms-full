#pragma once

#include "cms/Types.h"
#include <cstdint>
#include <vector>

namespace cms {

struct VideoFrame {
    int width = 0;
    int height = 0;
    int stride = 0;
    uint64_t ptsMs = 0;
    std::vector<uint8_t> bgra;
};

class VideoDecoder {
public:
    VideoDecoder();
    ~VideoDecoder();
    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    bool Open(Codec codec);
    void Close();
    bool Decode(const uint8_t* data, size_t size, uint64_t ptsMs, std::vector<VideoFrame>& out);
    bool Flush(std::vector<VideoFrame>& out);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace cms
