#include "cms/Decoder.h"
#include "cms/Log.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <cstring>
#include <mutex>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "ole32.lib")

namespace cms {
namespace {

std::once_flag g_mfOnce;

void InitMf() {
    std::call_once(g_mfOnce, [] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        MFStartup(MF_VERSION);
    });
}

template <class T>
void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

const CLSID kClsidH264Dec = {0x62CE7E72, 0x4C71, 0x4d20, {0xB1, 0x5D, 0x45, 0x28, 0x31, 0xA8, 0x7D, 0x9D}};
const CLSID kClsidH265Dec = {0x420A51A3, 0xD605, 0x430C, {0xB4, 0xFC, 0x45, 0x27, 0x4F, 0xA6, 0xC5, 0x62}};

void Nv12ToBgra(const uint8_t* nv12, int w, int h, int stride, std::vector<uint8_t>& bgra) {
    bgra.resize(static_cast<size_t>(w) * h * 4);
    const uint8_t* yPlane = nv12;
    const uint8_t* uvPlane = nv12 + stride * h;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int Y = yPlane[y * stride + x];
            int U = uvPlane[(y / 2) * stride + (x & ~1)] - 128;
            int V = uvPlane[(y / 2) * stride + (x & ~1) + 1] - 128;
            int C = Y - 16;
            int R = (298 * C + 409 * V + 128) >> 8;
            int G = (298 * C - 100 * U - 208 * V + 128) >> 8;
            int B = (298 * C + 516 * U + 128) >> 8;
            auto clip = [](int v) { return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v)); };
            uint8_t* p = &bgra[(static_cast<size_t>(y) * w + x) * 4];
            p[0] = clip(B);
            p[1] = clip(G);
            p[2] = clip(R);
            p[3] = 255;
        }
    }
}

}  // namespace

struct VideoDecoder::Impl {
    IMFTransform* decoder = nullptr;
    Codec codec = Codec::H264;
    int width = 0;
    int height = 0;
    bool opened = false;
};

VideoDecoder::VideoDecoder() : impl_(new Impl) {}

VideoDecoder::~VideoDecoder() {
    Close();
    delete impl_;
}

bool VideoDecoder::Open(Codec codec) {
    InitMf();
    Close();
    impl_->codec = (codec == Codec::Unknown) ? Codec::H264 : codec;

    MFT_REGISTER_TYPE_INFO inInfo{};
    inInfo.guidMajorType = MFMediaType_Video;
    inInfo.guidSubtype = (impl_->codec == Codec::H265) ? MFVideoFormat_HEVC : MFVideoFormat_H264;
    IMFActivate** acts = nullptr;
    UINT32 count = 0;
    HRESULT hr = MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER,
                           MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER,
                           &inInfo, nullptr, &acts, &count);
    if (SUCCEEDED(hr) && count > 0) {
        hr = acts[0]->ActivateObject(IID_PPV_ARGS(&impl_->decoder));
        for (UINT32 i = 0; i < count; ++i) acts[i]->Release();
        CoTaskMemFree(acts);
    }
    if (!impl_->decoder) {
        CLSID id = (impl_->codec == Codec::H265) ? kClsidH265Dec : kClsidH264Dec;
        hr = CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&impl_->decoder));
    }
    if (!impl_->decoder) {
        CMS_ERROR("Failed to create video decoder MFT");
        return false;
    }

    IMFMediaType* inType = nullptr;
    MFCreateMediaType(&inType);
    inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    inType->SetGUID(MF_MT_SUBTYPE, impl_->codec == Codec::H265 ? MFVideoFormat_HEVC : MFVideoFormat_H264);
    hr = impl_->decoder->SetInputType(0, inType, 0);
    SafeRelease(inType);
    if (FAILED(hr)) {
        CMS_ERROR("Decoder SetInputType failed");
        Close();
        return false;
    }

    bool outSet = false;
    for (DWORD i = 0;; ++i) {
        IMFMediaType* outType = nullptr;
        hr = impl_->decoder->GetOutputAvailableType(0, i, &outType);
        if (FAILED(hr)) break;
        GUID sub{};
        outType->GetGUID(MF_MT_SUBTYPE, &sub);
        if (sub == MFVideoFormat_NV12 || sub == MFVideoFormat_RGB32) {
            hr = impl_->decoder->SetOutputType(0, outType, 0);
            SafeRelease(outType);
            if (SUCCEEDED(hr)) {
                outSet = true;
                break;
            }
        } else {
            SafeRelease(outType);
        }
    }
    if (!outSet) {
        CMS_ERROR("Decoder SetOutputType failed");
        Close();
        return false;
    }

    impl_->decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    impl_->decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    impl_->opened = true;
    return true;
}

void VideoDecoder::Close() {
    if (!impl_) return;
    if (impl_->decoder) {
        impl_->decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        impl_->decoder->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
    }
    SafeRelease(impl_->decoder);
    impl_->opened = false;
}

bool VideoDecoder::Decode(const uint8_t* data, size_t size, uint64_t ptsMs, std::vector<VideoFrame>& out) {
    if (!impl_->opened) return false;

    if (data && size) {
        IMFSample* sample = nullptr;
        IMFMediaBuffer* buffer = nullptr;
        MFCreateSample(&sample);
        MFCreateMemoryBuffer(static_cast<DWORD>(size), &buffer);
        BYTE* dst = nullptr;
        buffer->Lock(&dst, nullptr, nullptr);
        memcpy(dst, data, size);
        buffer->Unlock();
        buffer->SetCurrentLength(static_cast<DWORD>(size));
        sample->AddBuffer(buffer);
        sample->SetSampleTime(static_cast<LONGLONG>(ptsMs) * 10000);
        HRESULT hrIn = impl_->decoder->ProcessInput(0, sample, 0);
        SafeRelease(buffer);
        SafeRelease(sample);
        if (FAILED(hrIn) && hrIn != MF_E_NOTACCEPTING) return false;
    }

    while (true) {
        MFT_OUTPUT_STREAM_INFO info{};
        impl_->decoder->GetOutputStreamInfo(0, &info);
        IMFSample* outSample = nullptr;
        IMFMediaBuffer* outBuf = nullptr;
        bool provide = (info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) == 0;
        if (provide) {
            MFCreateSample(&outSample);
            DWORD bufSize = info.cbSize ? info.cbSize : 1920 * 1088 * 2;
            MFCreateMemoryBuffer(bufSize, &outBuf);
            outSample->AddBuffer(outBuf);
        }
        MFT_OUTPUT_DATA_BUFFER odb{};
        odb.pSample = outSample;
        DWORD status = 0;
        HRESULT hr = impl_->decoder->ProcessOutput(0, 1, &odb, &status);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
            SafeRelease(outBuf);
            SafeRelease(outSample);
            break;
        }
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            for (DWORD i = 0;; ++i) {
                IMFMediaType* type = nullptr;
                if (FAILED(impl_->decoder->GetOutputAvailableType(0, i, &type))) break;
                GUID sub{};
                type->GetGUID(MF_MT_SUBTYPE, &sub);
                if (sub == MFVideoFormat_NV12 || sub == MFVideoFormat_RGB32) {
                    impl_->decoder->SetOutputType(0, type, 0);
                    UINT32 w = 0, h = 0;
                    MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h);
                    impl_->width = static_cast<int>(w);
                    impl_->height = static_cast<int>(h);
                    SafeRelease(type);
                    break;
                }
                SafeRelease(type);
            }
            SafeRelease(outBuf);
            SafeRelease(outSample);
            continue;
        }
        if (FAILED(hr)) {
            SafeRelease(outBuf);
            SafeRelease(outSample);
            break;
        }

        IMFSample* got = odb.pSample;
        IMFMediaBuffer* contig = nullptr;
        if (got) got->ConvertToContiguousBuffer(&contig);
        if (contig) {
            BYTE* p = nullptr;
            DWORD maxLen = 0, cur = 0;
            contig->Lock(&p, &maxLen, &cur);
            IMFMediaType* curType = nullptr;
            impl_->decoder->GetOutputCurrentType(0, &curType);
            UINT32 w = static_cast<UINT32>(impl_->width);
            UINT32 h = static_cast<UINT32>(impl_->height);
            GUID sub = MFVideoFormat_NV12;
            if (curType) {
                MFGetAttributeSize(curType, MF_MT_FRAME_SIZE, &w, &h);
                curType->GetGUID(MF_MT_SUBTYPE, &sub);
                impl_->width = static_cast<int>(w);
                impl_->height = static_cast<int>(h);
            }
            if (w > 0 && h > 0) {
                VideoFrame frame;
                frame.width = static_cast<int>(w);
                frame.height = static_cast<int>(h);
                frame.stride = frame.width * 4;
                frame.ptsMs = ptsMs;
                if (sub == MFVideoFormat_RGB32) {
                    size_t bytes = static_cast<size_t>(w) * h * 4;
                    if (cur >= bytes) frame.bgra.assign(p, p + bytes);
                } else {
                    Nv12ToBgra(p, static_cast<int>(w), static_cast<int>(h), static_cast<int>(w), frame.bgra);
                }
                if (!frame.bgra.empty()) out.push_back(std::move(frame));
            }
            contig->Unlock();
            SafeRelease(curType);
            SafeRelease(contig);
        }
        if (odb.pEvents) odb.pEvents->Release();
        if (provide) {
            SafeRelease(outBuf);
            SafeRelease(outSample);
        } else if (odb.pSample) {
            odb.pSample->Release();
        }
    }
    return true;
}

bool VideoDecoder::Flush(std::vector<VideoFrame>& out) {
    if (!impl_->opened) return false;
    impl_->decoder->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
    Decode(nullptr, 0, 0, out);
    return true;
}

}  // namespace cms
