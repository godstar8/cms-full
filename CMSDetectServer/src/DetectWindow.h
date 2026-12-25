#pragma once

#include "DetectEngine.h"
#include <windows.h>

namespace cms {

class DetectWindow {
public:
    explicit DetectWindow(DetectEngine* engine);
    bool Create(HINSTANCE inst);
    int Run();

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void Build();
    void Append(const std::string& line);
    MysqlConfig ReadMysql() const;

    DetectEngine* engine_ = nullptr;
    DetectServerConfig cfg_;
    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND host_ = nullptr, port_ = nullptr, user_ = nullptr, pass_ = nullptr;
    HWND yolo_ = nullptr, osnet_ = nullptr, batch_ = nullptr, gpu_ = nullptr;
    HWND log_ = nullptr, tubes_ = nullptr;
};

}  // namespace cms
