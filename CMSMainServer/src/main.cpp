#include "MainWindow.h"
#include "ServerApp.h"
#include "cms/Log.h"

#include <windows.h>

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    cms::SetLogFile("cms_main_server.log");
    cms::ServerApp app;
    if (!app.Init()) return 1;

    cms::MainWindow wnd(&app);
    if (!wnd.Create(inst)) return 1;
    HWND hwnd = wnd.Hwnd();
    cms::SetLogSink([hwnd](cms::LogLevel, const std::string& line) {
        if (hwnd) PostMessageW(hwnd, WM_APP + 1, 0, reinterpret_cast<LPARAM>(new std::string(line)));
    });
    return wnd.Run();
}
