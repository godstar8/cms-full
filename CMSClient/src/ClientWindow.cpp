#include "ClientWindow.h"
#include "cms/Protocol.h"
#include "cms/Log.h"

#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

namespace cms {
namespace {
enum {
    IDC_HOST = 301, IDC_PORT, IDC_USER, IDC_PASS, IDC_CONNECT, IDC_LOAD,
    IDC_SERVER, IDC_SPORT, IDC_STREAM, IDC_PLAY, IDC_STOP, IDC_LIST, IDC_STATUS, IDC_VIDEO
};

std::string Text(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring w(n, L'\0');
    GetWindowTextW(h, w.data(), n + 1);
    return WideToUtf8(w);
}
void SetText(HWND h, const std::string& s) { SetWindowTextW(h, Utf8ToWide(s).c_str()); }
HWND Edit(HWND p, int id, int x, int y, int w, int h, bool pw = false) {
    DWORD st = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | (pw ? ES_PASSWORD : 0);
    return CreateWindowW(L"EDIT", L"", st, x, y, w, h, p, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
}
}  // namespace

bool ClientWindow::Create(HINSTANCE inst) {
    inst_ = inst;
    LoadClientConfig("cms_client.ini", cfg_);
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"CMSClientWnd";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    hwnd_ = CreateWindowW(wc.lpszClassName, L"CMS Client", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 720,
                          nullptr, nullptr, inst, this);
    return hwnd_ != nullptr;
}

int ClientWindow::Run() {
    ShowWindow(hwnd_, SW_SHOW);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK ClientWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ClientWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<ClientWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ClientWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

void ClientWindow::Build() {
    CreateWindowW(L"STATIC", L"MySQL IP", WS_CHILD | WS_VISIBLE, 16, 16, 70, 20, hwnd_, nullptr, inst_, nullptr);
    host_ = Edit(hwnd_, IDC_HOST, 90, 14, 130, 24);
    CreateWindowW(L"STATIC", L"Port", WS_CHILD | WS_VISIBLE, 228, 16, 36, 20, hwnd_, nullptr, inst_, nullptr);
    port_ = Edit(hwnd_, IDC_PORT, 266, 14, 56, 24);
    CreateWindowW(L"STATIC", L"User", WS_CHILD | WS_VISIBLE, 330, 16, 40, 20, hwnd_, nullptr, inst_, nullptr);
    user_ = Edit(hwnd_, IDC_USER, 372, 14, 100, 24);
    CreateWindowW(L"STATIC", L"Password", WS_CHILD | WS_VISIBLE, 480, 16, 70, 20, hwnd_, nullptr, inst_, nullptr);
    pass_ = Edit(hwnd_, IDC_PASS, 552, 14, 110, 24, true);
    CreateWindowW(L"BUTTON", L"Connect MySQL", WS_CHILD | WS_VISIBLE, 674, 12, 120, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_CONNECT), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Load Cameras", WS_CHILD | WS_VISIBLE, 804, 12, 110, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_LOAD), inst_, nullptr);

    CreateWindowW(L"STATIC", L"Server", WS_CHILD | WS_VISIBLE, 16, 52, 50, 20, hwnd_, nullptr, inst_, nullptr);
    server_ = Edit(hwnd_, IDC_SERVER, 70, 50, 130, 24);
    CreateWindowW(L"STATIC", L"Stream port", WS_CHILD | WS_VISIBLE, 210, 52, 80, 20, hwnd_, nullptr, inst_, nullptr);
    sport_ = Edit(hwnd_, IDC_SPORT, 294, 50, 60, 24);
    streamBox_ = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 368, 50, 120, 80, hwnd_,
                               reinterpret_cast<HMENU>(IDC_STREAM), inst_, nullptr);
    SendMessageW(streamBox_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Sub stream"));
    SendMessageW(streamBox_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Main stream"));
    SendMessageW(streamBox_, CB_SETCURSEL, cfg_.preferredStream == StreamType::Main ? 1 : 0, 0);
    CreateWindowW(L"BUTTON", L"Live View", WS_CHILD | WS_VISIBLE, 500, 48, 90, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_PLAY), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Stop", WS_CHILD | WS_VISIBLE, 598, 48, 70, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_STOP), inst_, nullptr);

    list_ = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL, 16, 90, 280,
                          560, hwnd_, reinterpret_cast<HMENU>(IDC_LIST), inst_, nullptr);
    ListView_SetExtendedListViewStyle(list_, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = const_cast<wchar_t*>(L"ID");
    col.cx = 40;
    ListView_InsertColumn(list_, 0, &col);
    col.pszText = const_cast<wchar_t*>(L"Name");
    col.cx = 100;
    ListView_InsertColumn(list_, 1, &col);
    col.pszText = const_cast<wchar_t*>(L"Host");
    col.cx = 120;
    ListView_InsertColumn(list_, 2, &col);

    video_ = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | SS_OWNERDRAW, 310, 90, 750, 520, hwnd_,
                           reinterpret_cast<HMENU>(IDC_VIDEO), inst_, nullptr);
    status_ = CreateWindowW(L"STATIC", L"Idle", WS_CHILD | WS_VISIBLE, 310, 620, 750, 24, hwnd_,
                            reinterpret_cast<HMENU>(IDC_STATUS), inst_, nullptr);

    SetText(host_, cfg_.mysql.host);
    SetText(port_, std::to_string(cfg_.mysql.port));
    SetText(user_, cfg_.mysql.user);
    SetText(pass_, cfg_.mysql.password);
    SetText(server_, cfg_.serverHost);
    SetText(sport_, std::to_string(cfg_.streamPort));
    SetTimer(hwnd_, 1, 40, nullptr);
}

MysqlConfig ClientWindow::ReadMysql() const {
    MysqlConfig c = cfg_.mysql;
    c.host = Text(host_);
    c.port = static_cast<uint16_t>(atoi(Text(port_).c_str()));
    c.user = Text(user_);
    c.password = Text(pass_);
    return c;
}

void ClientWindow::ConnectMysql() {
    cfg_.mysql = ReadMysql();
    std::string err;
    if (!db_.Connect(cfg_.mysql, err) || !db_.EnsureSchema(err)) {
        MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"MySQL", MB_ICONERROR);
        return;
    }
    SaveClientConfig("cms_client.ini", cfg_);
    SetWindowTextW(status_, L"MySQL connected");
}

void ClientWindow::LoadCameras() {
    std::vector<MysqlRow> rows;
    std::string err;
    if (!db_.QueryRows("SELECT id,name,host FROM cameras WHERE enabled=1", rows, err)) {
        MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"Cameras", MB_ICONERROR);
        return;
    }
    ListView_DeleteAllItems(list_);
    int i = 0;
    for (const auto& r : rows) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        std::wstring id = Utf8ToWide(r.at("id"));
        item.pszText = id.data();
        ListView_InsertItem(list_, &item);
        std::wstring name = Utf8ToWide(r.at("name"));
        std::wstring host = Utf8ToWide(r.at("host"));
        ListView_SetItemText(list_, i, 1, name.data());
        ListView_SetItemText(list_, i, 2, host.data());
        ++i;
    }
}

void ClientWindow::StartLive() {
    StopLive();
    int sel = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
    if (sel < 0) {
        MessageBoxW(hwnd_, L"Select a camera first.", L"Live", MB_ICONWARNING);
        return;
    }
    wchar_t idBuf[32]{};
    ListView_GetItemText(list_, sel, 0, idBuf, 32);
    uint32_t cameraId = static_cast<uint32_t>(_wtoi(idBuf));
    cfg_.serverHost = Text(server_);
    cfg_.streamPort = static_cast<uint16_t>(atoi(Text(sport_).c_str()));
    StreamType stream = SendMessageW(streamBox_, CB_GETCURSEL, 0, 0) == 1 ? StreamType::Main : StreamType::Sub;
    cfg_.preferredStream = stream;

    if (!sock_.Connect(cfg_.serverHost, cfg_.streamPort, 4000)) {
        MessageBoxW(hwnd_, L"Cannot connect to CMS Main Server.", L"Live", MB_ICONERROR);
        return;
    }
    sock_.SetNoDelay(true);
    sock_.SetTimeout(8000, 3000);
    if (!SendClientRequest(sock_, cameraId, stream)) {
        sock_.Close();
        return;
    }
    decoder_.Open(Codec::H264);
    live_ = true;
    recvTh_ = std::thread([this] { RecvLoop(); });
    SetWindowTextW(status_, L"Live view started");
}

void ClientWindow::StopLive() {
    live_ = false;
    sock_.Close();
    if (recvTh_.joinable()) recvTh_.join();
    decoder_.Close();
}

void ClientWindow::RecvLoop() {
    // Keep a 400 ms jitter buffer so playback delay stays inside 400-500 ms.
    std::vector<MediaPacket> jitter;
    uint64_t firstCapture = 0;
    bool primed = false;
    while (live_) {
        MediaPacket pkt;
        if (!RecvMediaPacket(sock_, pkt)) break;
        if (!pkt.IsVideo()) continue;
        if (firstCapture == 0) firstCapture = pkt.captureMs ? pkt.captureMs : NowMs();
        jitter.push_back(std::move(pkt));
        if (!primed) {
            uint64_t now = NowMs();
            uint64_t oldest = jitter.front().captureMs ? jitter.front().captureMs : firstCapture;
            if (now > oldest && now - oldest < 400) continue;
            primed = true;
        }
        while (!jitter.empty()) {
            MediaPacket& cur = jitter.front();
            uint64_t now = NowMs();
            if (cur.captureMs && now > cur.captureMs) delayMs_ = static_cast<int>(now - cur.captureMs);
            if (delayMs_ > 500 && cur.IsVideo() && !cur.IsKeyframe() && jitter.size() > 2) {
                jitter.erase(jitter.begin());
                continue;
            }
            std::vector<VideoFrame> frames;
            decoder_.Decode(cur.payload.data(), cur.payload.size(), cur.ptsMs, frames);
            if (!frames.empty()) {
                std::lock_guard<std::mutex> lock(frameMu_);
                latest_ = std::move(frames.back());
            }
            jitter.erase(jitter.begin());
            if (delayMs_ < 400) break;
        }
    }
}

void ClientWindow::PaintVideo(HDC hdc) {
    RECT rc{};
    GetClientRect(video_, &rc);
    VideoFrame frame;
    {
        std::lock_guard<std::mutex> lock(frameMu_);
        frame = latest_;
    }
    if (frame.bgra.empty()) {
        FillRect(hdc, &rc, reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return;
    }
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = frame.width;
    bmi.bmiHeader.biHeight = -frame.height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(hdc, HALFTONE);
    StretchDIBits(hdc, 0, 0, rc.right, rc.bottom, 0, 0, frame.width, frame.height, frame.bgra.data(), &bmi,
                  DIB_RGB_COLORS, SRCCOPY);
}

LRESULT ClientWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            Build();
            return 0;
        case WM_TIMER: {
            InvalidateRect(video_, nullptr, FALSE);
            wchar_t buf[128];
            swprintf_s(buf, L"Live delay: %d ms (target 400-500 ms)", delayMs_);
            if (live_) SetWindowTextW(status_, buf);
            return 0;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis && dis->CtlID == IDC_VIDEO) {
                PaintVideo(dis->hDC);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_CONNECT: ConnectMysql(); break;
                case IDC_LOAD: LoadCameras(); break;
                case IDC_PLAY: StartLive(); break;
                case IDC_STOP: StopLive(); SetWindowTextW(status_, L"Stopped"); break;
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd_, 1);
            StopLive();
            db_.Close();
            SaveClientConfig("cms_client.ini", cfg_);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace cms
