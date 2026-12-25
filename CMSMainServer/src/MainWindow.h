#pragma once

#include "ServerApp.h"
#include <windows.h>
#include <string>

namespace cms {

class MainWindow {
public:
    explicit MainWindow(ServerApp* app);
    bool Create(HINSTANCE inst);
    int Run();
    HWND Hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void BuildControls();
    void Layout();
    void AppendLog(const std::string& line);
    void RefreshStatus();
    void RefreshCameraList();
    MysqlConfig ReadMysqlFromUi() const;
    void OnConnectMysql();
    void OnAddCamera();
    void OnStart();
    void OnStop();

    ServerApp* app_ = nullptr;
    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND host_ = nullptr;
    HWND port_ = nullptr;
    HWND user_ = nullptr;
    HWND pass_ = nullptr;
    HWND status_ = nullptr;
    HWND log_ = nullptr;
    HWND list_ = nullptr;
    HWND camName_ = nullptr;
    HWND camHost_ = nullptr;
    HWND camPort_ = nullptr;
    HWND camTransport_ = nullptr;
    HWND splitEdit_ = nullptr;
    HWND recordRoot_ = nullptr;
};

}  // namespace cms
