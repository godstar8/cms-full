#pragma once

#include "cms/Config.h"
#include "cms/Mysql.h"
#include "cms/Net.h"
#include "cms/Decoder.h"
#include <windows.h>
#include <atomic>
#include <thread>
#include <mutex>
#include <vector>

namespace cms {

class ClientWindow {
public:
    bool Create(HINSTANCE inst);
    int Run();

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void Build();
    MysqlConfig ReadMysql() const;
    void ConnectMysql();
    void LoadCameras();
    void StartLive();
    void StopLive();
    void RecvLoop();
    void PaintVideo(HDC hdc);

    ClientConfig cfg_;
    MysqlClient db_;
    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND host_ = nullptr, port_ = nullptr, user_ = nullptr, pass_ = nullptr;
    HWND server_ = nullptr, sport_ = nullptr, list_ = nullptr, streamBox_ = nullptr, video_ = nullptr, status_ = nullptr;

    std::thread recvTh_;
    std::atomic<bool> live_{false};
    TcpSocket sock_;
    VideoDecoder decoder_;
    std::mutex frameMu_;
    VideoFrame latest_;
    int delayMs_ = 0;
};

}  // namespace cms
