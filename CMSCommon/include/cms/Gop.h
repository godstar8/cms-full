#pragma once

#include "cms/Types.h"
#include <cstdint>
#include <vector>

namespace cms {

struct NalUnit {
    const uint8_t* data = nullptr;
    size_t size = 0;
    int type = 0;
    bool startOfPicture = false;
    bool keyframe = false;
    bool config = false;
};

class BitReader {
public:
    BitReader(const uint8_t* data, size_t size);
    uint32_t ReadBits(int n);
    uint32_t ReadUe();
    bool Eof() const { return bitPos_ >= bitSize_; }

private:
    std::vector<uint8_t> rbsp_;
    size_t bitPos_ = 0;
    size_t bitSize_ = 0;
};

std::vector<NalUnit> ParseAnnexB(const uint8_t* data, size_t size, Codec codec);
bool IsKeyframeAccessUnit(const uint8_t* data, size_t size, Codec codec);
bool IsPictureAccessUnit(const uint8_t* data, size_t size, Codec codec);
bool AccessUnitEndsGop(const std::vector<MediaPacket>& gop, const MediaPacket& nextVideo);

}  // namespace cms
