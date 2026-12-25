#include "cms/Gop.h"

namespace cms {

static void RemoveEmulation(const uint8_t* data, size_t size, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(size);
    int zeros = 0;
    for (size_t i = 0; i < size; ++i) {
        if (zeros >= 2 && data[i] == 0x03) {
            zeros = 0;
            continue;
        }
        out.push_back(data[i]);
        zeros = (data[i] == 0) ? zeros + 1 : 0;
    }
}

BitReader::BitReader(const uint8_t* data, size_t size) {
    RemoveEmulation(data, size, rbsp_);
    bitSize_ = rbsp_.size() * 8;
}

uint32_t BitReader::ReadBits(int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; ++i) {
        v <<= 1;
        if (bitPos_ < bitSize_) {
            size_t byte = bitPos_ / 8;
            int bit = 7 - static_cast<int>(bitPos_ % 8);
            v |= (rbsp_[byte] >> bit) & 1;
            ++bitPos_;
        }
    }
    return v;
}

uint32_t BitReader::ReadUe() {
    int zeros = 0;
    while (!Eof() && ReadBits(1) == 0 && zeros < 31) ++zeros;
    uint32_t rest = zeros ? ReadBits(zeros) : 0;
    return ((1u << zeros) - 1u) + rest;
}

static int FindStart(const uint8_t* data, size_t size, size_t from, size_t& scSize) {
    for (size_t i = from; i + 3 <= size; ++i) {
        if (data[i] == 0 && data[i + 1] == 0) {
            if (data[i + 2] == 1) {
                scSize = 3;
                return static_cast<int>(i);
            }
            if (i + 4 <= size && data[i + 2] == 0 && data[i + 3] == 1) {
                scSize = 4;
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

std::vector<NalUnit> ParseAnnexB(const uint8_t* data, size_t size, Codec codec) {
    std::vector<NalUnit> nals;
    size_t sc = 0;
    int pos = FindStart(data, size, 0, sc);
    if (pos < 0) {
        if (size > 0) {
            NalUnit n;
            n.data = data;
            n.size = size;
            nals.push_back(n);
        }
        return nals;
    }
    while (pos >= 0) {
        size_t nalStart = static_cast<size_t>(pos) + sc;
        size_t nextSc = 0;
        int next = FindStart(data, size, nalStart, nextSc);
        size_t nalEnd = next >= 0 ? static_cast<size_t>(next) : size;
        while (nalEnd > nalStart && data[nalEnd - 1] == 0) --nalEnd;
        if (nalEnd > nalStart) {
            NalUnit n;
            n.data = data + nalStart;
            n.size = nalEnd - nalStart;
            if (codec == Codec::H265) {
                n.type = (n.data[0] >> 1) & 0x3F;
                n.config = (n.type == 32 || n.type == 33 || n.type == 34);
                n.keyframe = (n.type >= 16 && n.type <= 21);
                n.startOfPicture = (n.type <= 31);
            } else {
                n.type = n.data[0] & 0x1F;
                n.config = (n.type == 7 || n.type == 8);
                n.startOfPicture = (n.type == 1 || n.type == 5);
                if (n.type == 5) {
                    n.keyframe = true;
                } else if (n.type == 1 && n.size > 1) {
                    BitReader br(n.data + 1, n.size - 1);
                    br.ReadUe();
                    uint32_t sliceType = br.ReadUe();
                    n.keyframe = (sliceType % 5) == 2;
                }
            }
            nals.push_back(n);
        }
        pos = next;
        sc = nextSc;
    }
    return nals;
}

bool IsKeyframeAccessUnit(const uint8_t* data, size_t size, Codec codec) {
    auto nals = ParseAnnexB(data, size, codec);
    for (const auto& n : nals) {
        if (n.keyframe) return true;
    }
    return false;
}

bool IsPictureAccessUnit(const uint8_t* data, size_t size, Codec codec) {
    auto nals = ParseAnnexB(data, size, codec);
    for (const auto& n : nals) {
        if (n.startOfPicture) return true;
    }
    return !nals.empty();
}

bool AccessUnitEndsGop(const std::vector<MediaPacket>& gop, const MediaPacket& nextVideo) {
    if (gop.empty()) return false;
    if (!nextVideo.IsVideo()) return false;
    return nextVideo.IsKeyframe();
}

}  // namespace cms
