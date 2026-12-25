#include "MainWindow.h"
#include "cms/Config.h"
#include "cms/Log.h"

#include <commctrl.h>
#include <string>

#pragma comment(lib, "comctl32.lib")

namespace cms {
namespace {

enum {
    IDC_HOST = 101,
    IDC_PORT,
    IDC_USER,
    IDC_PASS,
    IDC_CONNECT,
    IDC_STATUS,
    IDC_LOG,
    IDC_LIST,
    IDC_CAM_NAME,
    IDC_CAM_HOST,
    IDC_CAM_PORT,
    IDC_CAM_TRANS,
    IDC_ADD,
    IDC_START,
    IDC_STOP,
    IDC_SPLIT,
    IDC_ROOT,
    IDC_LOAD,
    IDT_STATUS = 1
};

HWND MakeLabel(HWND parent, const wchar_t* text, int x, int y, int w, int h) {
    return CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, h, parent, nullptr, nullptr, nullptr);
}

HWND MakeEdit(HWND parent, int id, int x, int y, int w, int h, bool password = false) {
    DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL;
    if (password) style |= ES_PASSWORD;
    return CreateWindowW(L"EDIT", L"", style, x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                         nullptr, nullptr);
}

std::string EditText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring w(n, L'\0');
    GetWindowTextW(h, w.data(), n + 1);
    return WideToUtf8(w);
}

void SetEdit(HWND h, const std::string& s) {
    SetWindowTextW(h, Utf8ToWide(s).c_str());
}

}  // namespace

MainWindow::MainWindow(ServerApp* app) : app_(app) {}

bool MainWindow::Create(HINSTANCE inst) {
    inst_ = inst;
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"CMSMainServerWnd";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);

    hwnd_ = CreateWindowW(wc.lpszClassName, L"CMS Main Server - Recording and Streaming",
                          WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 980, 680, nullptr, nullptr, inst, this);
    return hwnd_ != nullptr;
}

int MainWindow::Run() {
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void MainWindow::BuildControls() {
    MakeLabel(hwnd_, L"MySQL IP", 16, 16, 70, 20);
    host_ = MakeEdit(hwnd_, IDC_HOST, 90, 14, 140, 24);
    MakeLabel(hwnd_, L"Port", 240, 16, 36, 20);
    port_ = MakeEdit(hwnd_, IDC_PORT, 278, 14, 60, 24);
    MakeLabel(hwnd_, L"User", 350, 16, 40, 20);
    user_ = MakeEdit(hwnd_, IDC_USER, 392, 14, 110, 24);
    MakeLabel(hwnd_, L"Password", 512, 16, 70, 20);
    pass_ = MakeEdit(hwnd_, IDC_PASS, 584, 14, 120, 24, true);
    CreateWindowW(L"BUTTON", L"Connect MySQL", WS_CHILD | WS_VISIBLE, 716, 12, 120, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_CONNECT), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Load Cameras", WS_CHILD | WS_VISIBLE, 844, 12, 110, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_LOAD), inst_, nullptr);

    MakeLabel(hwnd_, L"Record folder", 16, 50, 90, 20);
    recordRoot_ = MakeEdit(hwnd_, IDC_ROOT, 110, 48, 280, 24);
    MakeLabel(hwnd_, L"Split (sec)", 404, 50, 70, 20);
    splitEdit_ = MakeEdit(hwnd_, IDC_SPLIT, 478, 48, 60, 24);

    MakeLabel(hwnd_, L"Camera name", 16, 86, 90, 20);
    camName_ = MakeEdit(hwnd_, IDC_CAM_NAME, 110, 84, 120, 24);
    MakeLabel(hwnd_, L"Host", 240, 86, 40, 20);
    camHost_ = MakeEdit(hwnd_, IDC_CAM_HOST, 280, 84, 140, 24);
    MakeLabel(hwnd_, L"Port", 430, 86, 36, 20);
    camPort_ = MakeEdit(hwnd_, IDC_CAM_PORT, 468, 84, 60, 24);
    camTransport_ = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 540, 84, 120, 120, hwnd_,
                                  reinterpret_cast<HMENU>(IDC_CAM_TRANS), inst_, nullptr);
    SendMessageW(camTransport_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"RTSP TCP"));
    SendMessageW(camTransport_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"RTSP UDP"));
    SendMessageW(camTransport_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"TCP"));
    SendMessageW(camTransport_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"UDP"));
    SendMessageW(camTransport_, CB_SETCURSEL, 0, 0);
    CreateWindowW(L"BUTTON", L"Add Camera", WS_CHILD | WS_VISIBLE, 672, 82, 110, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_ADD), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Start All", WS_CHILD | WS_VISIBLE, 792, 82, 80, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_START), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Stop All", WS_CHILD | WS_VISIBLE, 878, 82, 76, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_STOP), inst_, nullptr);

    status_ = CreateWindowW(L"STATIC", L"Ready", WS_CHILD | WS_VISIBLE, 16, 120, 930, 22, hwnd_,
                            reinterpret_cast<HMENU>(IDC_STATUS), inst_, nullptr);

    list_ = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL, 16, 148,
                          930, 220, hwnd_, reinterpret_cast<HMENU>(IDC_LIST), inst_, nullptr);
    ListView_SetExtendedListViewStyle(list_, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = const_cast<wchar_t*>(L"ID");
    col.cx = 50;
    ListView_InsertColumn(list_, 0, &col);
    col.pszText = const_cast<wchar_t*>(L"Name");
    col.cx = 140;
    ListView_InsertColumn(list_, 1, &col);
    col.pszText = const_cast<wchar_t*>(L"Host");
    col.cx = 160;
    ListView_InsertColumn(list_, 2, &col);
    col.pszText = const_cast<wchar_t*>(L"Port");
    col.cx = 70;
    ListView_InsertColumn(list_, 3, &col);
    col.pszText = const_cast<wchar_t*>(L"Transport");
    col.cx = 100;
    ListView_InsertColumn(list_, 4, &col);
    col.pszText = const_cast<wchar_t*>(L"Main / Sub");
    col.cx = 360;
    ListView_InsertColumn(list_, 5, &col);

    log_ = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                                           ES_READONLY,
                         16, 380, 930, 240, hwnd_, reinterpret_cast<HMENU>(IDC_LOG), inst_, nullptr);

    auto& cfg = app_->Config();
    SetEdit(host_, cfg.mysql.host);
    SetEdit(port_, std::to_string(cfg.mysql.port));
    SetEdit(user_, cfg.mysql.user);
    SetEdit(pass_, cfg.mysql.password);
    SetEdit(recordRoot_, cfg.recordRoot);
    SetEdit(splitEdit_, std::to_string(cfg.splitSeconds));
    SetEdit(camPort_, "554");
    SetTimer(hwnd_, IDT_STATUS, 500, nullptr);
}

void MainWindow::Layout() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - 32;
    if (list_) MoveWindow(list_, 16, 148, w, 220, TRUE);
    if (log_) MoveWindow(log_, 16, 380, w, rc.bottom - 396, TRUE);
}

void MainWindow::AppendLog(const std::string& line) {
    if (!log_) return;
    std::wstring w = Utf8ToWide(line + "\r\n");
    int len = GetWindowTextLengthW(log_);
    SendMessageW(log_, EM_SETSEL, len, len);
    SendMessageW(log_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(w.c_str()));
}

void MainWindow::RefreshStatus() {
    if (status_) SetWindowTextW(status_, Utf8ToWide(app_->StatusText()).c_str());
}

void MainWindow::RefreshCameraList() {
    ListView_DeleteAllItems(list_);
    auto cams = app_->Cameras();
    int i = 0;
    for (const auto& c : cams) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        std::wstring id = std::to_wstring(c.id);
        item.pszText = id.data();
        ListView_InsertItem(list_, &item);
        std::wstring name = Utf8ToWide(c.name);
        std::wstring host = Utf8ToWide(c.host);
        std::wstring port = std::to_wstring(c.port);
        ListView_SetItemText(list_, i, 1, name.data());
        ListView_SetItemText(list_, i, 2, host.data());
        ListView_SetItemText(list_, i, 3, port.data());
        const wchar_t* tr = L"RTSP TCP";
        if (c.transport == Transport::RtspUdp) tr = L"RTSP UDP";
        else if (c.transport == Transport::Tcp) tr = L"TCP";
        else if (c.transport == Transport::Udp) tr = L"UDP";
        ListView_SetItemText(list_, i, 4, const_cast<wchar_t*>(tr));
        std::wstring paths = Utf8ToWide(c.mainPath + " | " + c.subPath);
        ListView_SetItemText(list_, i, 5, paths.data());
        ++i;
    }
}

MysqlConfig MainWindow::ReadMysqlFromUi() const {
    MysqlConfig cfg = app_->Config().mysql;
    cfg.host = EditText(host_);
    cfg.port = static_cast<uint16_t>(atoi(EditText(port_).c_str()));
    cfg.user = EditText(user_);
    cfg.password = EditText(pass_);
    return cfg;
}

void MainWindow::OnConnectMysql() {
    app_->Config().recordRoot = EditText(recordRoot_);
    app_->Config().splitSeconds = atoi(EditText(splitEdit_).c_str());
    std::string err;
    if (!app_->ConnectMysql(ReadMysqlFromUi(), err)) {
        MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"MySQL", MB_ICONERROR);
        return;
    }
    AppendLog("MySQL connected and schema ready.");
    RefreshStatus();
}

void MainWindow::OnAddCamera() {
    CameraInfo cam;
    cam.name = EditText(camName_);
    cam.host = EditText(camHost_);
    cam.port = static_cast<uint16_t>(atoi(EditText(camPort_).c_str()));
    int sel = static_cast<int>(SendMessageW(camTransport_, CB_GETCURSEL, 0, 0));
    if (sel == 1) cam.transport = Transport::RtspUdp;
    else if (sel == 2) cam.transport = Transport::Tcp;
    else if (sel == 3) cam.transport = Transport::Udp;
    else cam.transport = Transport::RtspTcp;
    if (cam.name.empty() || cam.host.empty()) {
        MessageBoxW(hwnd_, L"Camera name and host are required.", L"Camera", MB_ICONWARNING);
        return;
    }
    std::string err;
    if (!app_->AddCamera(cam, err)) {
        MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"Camera", MB_ICONERROR);
        return;
    }
    RefreshCameraList();
}

void MainWindow::OnStart() {
    app_->Config().recordRoot = EditText(recordRoot_);
    app_->Config().splitSeconds = atoi(EditText(splitEdit_).c_str());
    if (!app_->StartAll()) {
        MessageBoxW(hwnd_, L"Failed to start cameras or stream port.", L"Start", MB_ICONERROR);
        return;
    }
    AppendLog("Capture, recording and streaming started.");
}

void MainWindow::OnStop() {
    app_->StopAll();
    AppendLog("All camera sessions stopped.");
}

LRESULT MainWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            BuildControls();
            return 0;
        case WM_SIZE:
            Layout();
            return 0;
        case WM_TIMER:
            RefreshStatus();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_CONNECT: OnConnectMysql(); break;
                case IDC_LOAD: {
                    std::string err;
                    if (!app_->LoadCamerasFromDb(err)) MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"Load", MB_ICONERROR);
                    else RefreshCameraList();
                    break;
                }
                case IDC_ADD: OnAddCamera(); break;
                case IDC_START: OnStart(); break;
                case IDC_STOP: OnStop(); break;
            }
            return 0;
        case WM_APP + 1: {
            auto* line = reinterpret_cast<std::string*>(lp);
            if (line) {
                AppendLog(*line);
                delete line;
            }
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd_, IDT_STATUS);
            app_->Shutdown();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace cms
