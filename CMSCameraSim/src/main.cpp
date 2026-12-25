#include "cms/Net.h"
#include "cms/Protocol.h"
#include "cms/Types.h"
#include "cms/Log.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <wmcodecdsp.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <atomic>
#include <vector>
#include <string>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "wmcodecdspuuid.lib")

using namespace cms;

static const CLSID kClsidH264Enc = {0x6CA50344, 0x051A, 0x4DED, {0x97, 0x79, 0xA4, 0x33, 0x05, 0x16, 0x5E, 0x35}};

class H264Encoder {
public:
    bool Open(int w, int h, int fps) {
        width_ = w;
        height_ = h;
        fps_ = fps;
        if (FAILED(CoCreateInstance(kClsidH264Enc, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enc_)))) return false;
        IMFMediaType* outType = nullptr;
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, w >= 1280 ? 2000000 : 600000);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, w, h);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (FAILED(enc_->SetOutputType(0, outType, 0))) {
            outType->Release();
            return false;
        }
        outType->Release();

        IMFMediaType* inType = nullptr;
        MFCreateMediaType(&inType);
        inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, w, h);
        MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
        HRESULT hr = enc_->SetInputType(0, inType, 0);
        inType->Release();
        if (FAILED(hr)) return false;
        enc_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        enc_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        return true;
    }

    bool Encode(const std::vector<uint8_t>& nv12, uint64_t ptsMs, std::vector<uint8_t>& annexB, bool& key) {
        annexB.clear();
        key = false;
        IMFSample* sample = nullptr;
        IMFMediaBuffer* buf = nullptr;
        MFCreateSample(&sample);
        MFCreateMemoryBuffer(static_cast<DWORD>(nv12.size()), &buf);
        BYTE* p = nullptr;
        buf->Lock(&p, nullptr, nullptr);
        memcpy(p, nv12.data(), nv12.size());
        buf->Unlock();
        buf->SetCurrentLength(static_cast<DWORD>(nv12.size()));
        sample->AddBuffer(buf);
        sample->SetSampleTime(static_cast<LONGLONG>(ptsMs) * 10000);
        sample->SetSampleDuration(10000000 / fps_);
        HRESULT hr = enc_->ProcessInput(0, sample, 0);
        buf->Release();
        sample->Release();
        if (FAILED(hr)) return false;

        MFT_OUTPUT_STREAM_INFO info{};
        enc_->GetOutputStreamInfo(0, &info);
        IMFSample* outSample = nullptr;
        IMFMediaBuffer* outBuf = nullptr;
        bool provide = (info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) == 0;
        if (provide) {
            MFCreateSample(&outSample);
            MFCreateMemoryBuffer(info.cbSize ? info.cbSize : 512 * 1024, &outBuf);
            outSample->AddBuffer(outBuf);
        }
        MFT_OUTPUT_DATA_BUFFER odb{};
        odb.pSample = outSample;
        DWORD status = 0;
        hr = enc_->ProcessOutput(0, 1, &odb, &status);
        if (FAILED(hr)) {
            if (outBuf) outBuf->Release();
            if (outSample) outSample->Release();
            return false;
        }
        IMFSample* got = odb.pSample;
        IMFMediaBuffer* contig = nullptr;
        got->ConvertToContiguousBuffer(&contig);
        BYTE* op = nullptr;
        DWORD cur = 0;
        contig->Lock(&op, nullptr, &cur);
        annexB.assign(op, op + cur);
        contig->Unlock();
        UINT32 clean = 0;
        if (SUCCEEDED(got->GetUINT32(MFSampleExtension_CleanPoint, &clean)) && clean) key = true;
        contig->Release();
        if (odb.pEvents) odb.pEvents->Release();
        if (provide) {
            if (outBuf) outBuf->Release();
            if (outSample) outSample->Release();
        } else if (odb.pSample) {
            odb.pSample->Release();
        }
        if (!annexB.empty() && !(annexB.size() > 4 && annexB[0] == 0 && annexB[1] == 0)) {
            std::vector<uint8_t> withSc = {0, 0, 0, 1};
            withSc.insert(withSc.end(), annexB.begin(), annexB.end());
            annexB.swap(withSc);
        }
        return !annexB.empty();
    }

    ~H264Encoder() {
        if (enc_) enc_->Release();
    }

private:
    IMFTransform* enc_ = nullptr;
    int width_ = 0, height_ = 0, fps_ = 25;
};

static void MakeNv12(int w, int h, int t, uint32_t cam, std::vector<uint8_t>& nv12) {
    nv12.resize(static_cast<size_t>(w) * h * 3 / 2);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            nv12[y * w + x] = static_cast<uint8_t>((x + y + t * 3 + cam * 20) & 255);
        }
    }
    uint8_t* uv = nv12.data() + w * h;
    for (int y = 0; y < h / 2; ++y) {
        for (int x = 0; x < w; x += 2) {
            uv[y * w + x] = 128;
            uv[y * w + x + 1] = static_cast<uint8_t>(80 + (t + cam) % 80);
        }
    }
}

static void Serve(uint16_t port, uint32_t cameraId, StreamType stream, int w, int h) {
    TcpSocket listen;
    if (!listen.Listen(port)) {
        printf("listen failed %u\n", port);
        return;
    }
    printf("Camera %u %s listening on %u (%dx%d)\n", cameraId, stream == StreamType::Main ? "main" : "sub", port, w, h);
    while (true) {
        TcpSocket client = listen.Accept();
        if (!client.Valid()) continue;
        std::thread([client = std::move(client), cameraId, stream, w, h]() mutable {
            H264Encoder enc;
            if (!enc.Open(w, h, 25)) {
                printf("encoder open failed\n");
                return;
            }
            int t = 0;
            while (true) {
                std::vector<uint8_t> nv12, nal;
                MakeNv12(w, h, t, cameraId, nv12);
                bool key = false;
                uint64_t pts = static_cast<uint64_t>(t) * 40;
                if (enc.Encode(nv12, pts, nal, key)) {
                    MediaPacket pkt;
                    pkt.cameraId = cameraId;
                    pkt.stream = stream;
                    pkt.media = MediaType::Video;
                    pkt.codec = Codec::H264;
                    pkt.ptsMs = pts;
                    pkt.captureMs = NowMs();
                    pkt.payload = std::move(nal);
                    if (key || t % 25 == 0) pkt.flags |= kFlagKeyframe;
                    if (!SendMediaPacket(client, pkt)) break;
                }
                MediaPacket audio;
                audio.cameraId = cameraId;
                audio.stream = stream;
                audio.media = MediaType::Audio;
                audio.codec = Codec::G711U;
                audio.ptsMs = pts;
                audio.captureMs = NowMs();
                audio.payload.resize(160);
                for (int i = 0; i < 160; ++i) {
                    int s = static_cast<int>(8000 * sin((t * 160 + i) * 0.05));
                    audio.payload[i] = static_cast<uint8_t>(s >> 8);
                }
                if (!SendMediaPacket(client, audio)) break;
                ++t;
                Sleep(40);
            }
        }).detach();
    }
}

int main(int argc, char** argv) {
    NetInit();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION);
    uint32_t cam = 1;
    uint16_t mainPort = 9300;
    if (argc >= 2) cam = static_cast<uint32_t>(atoi(argv[1]));
    if (argc >= 3) mainPort = static_cast<uint16_t>(atoi(argv[2]));
    std::thread t1([=] { Serve(mainPort, cam, StreamType::Main, 1280, 720); });
    std::thread t2([=] { Serve(static_cast<uint16_t>(mainPort + 1), cam, StreamType::Sub, 640, 360); });
    t1.join();
    t2.join();
    return 0;
}
