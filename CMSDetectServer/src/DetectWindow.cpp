#include "DetectWindow.h"
#include "cms/Config.h"

#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

namespace cms {
namespace {
enum {
    IDC_HOST = 201, IDC_PORT, IDC_USER, IDC_PASS, IDC_CONNECT,
    IDC_YOLO, IDC_OSNET, IDC_BATCH, IDC_GPU, IDC_LOAD, IDC_START, IDC_STOP, IDC_LOG, IDC_TUBES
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

DetectWindow::DetectWindow(DetectEngine* engine) : engine_(engine) { LoadDetectConfig("cms_detect.ini", cfg_); }

bool DetectWindow::Create(HINSTANCE inst) {
    inst_ = inst;
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"CMSDetectServerWnd";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    hwnd_ = CreateWindowW(wc.lpszClassName, L"CMS Detect Server - YOLO26s / OSNet / Re-ID",
                          WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 980, 680, nullptr, nullptr, inst, this);
    return hwnd_ != nullptr;
}

int DetectWindow::Run() {
    ShowWindow(hwnd_, SW_SHOW);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK DetectWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DetectWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<DetectWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<DetectWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

void DetectWindow::Build() {
    CreateWindowW(L"STATIC", L"MySQL IP", WS_CHILD | WS_VISIBLE, 16, 16, 70, 20, hwnd_, nullptr, inst_, nullptr);
    host_ = Edit(hwnd_, IDC_HOST, 90, 14, 140, 24);
    CreateWindowW(L"STATIC", L"Port", WS_CHILD | WS_VISIBLE, 240, 16, 36, 20, hwnd_, nullptr, inst_, nullptr);
    port_ = Edit(hwnd_, IDC_PORT, 278, 14, 60, 24);
    CreateWindowW(L"STATIC", L"User", WS_CHILD | WS_VISIBLE, 350, 16, 40, 20, hwnd_, nullptr, inst_, nullptr);
    user_ = Edit(hwnd_, IDC_USER, 392, 14, 110, 24);
    CreateWindowW(L"STATIC", L"Password", WS_CHILD | WS_VISIBLE, 512, 16, 70, 20, hwnd_, nullptr, inst_, nullptr);
    pass_ = Edit(hwnd_, IDC_PASS, 584, 14, 120, 24, true);
    CreateWindowW(L"BUTTON", L"Connect MySQL", WS_CHILD | WS_VISIBLE, 716, 12, 120, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_CONNECT), inst_, nullptr);

    CreateWindowW(L"STATIC", L"YOLO26s", WS_CHILD | WS_VISIBLE, 16, 52, 70, 20, hwnd_, nullptr, inst_, nullptr);
    yolo_ = Edit(hwnd_, IDC_YOLO, 90, 50, 300, 24);
    CreateWindowW(L"STATIC", L"OSNet", WS_CHILD | WS_VISIBLE, 404, 52, 50, 20, hwnd_, nullptr, inst_, nullptr);
    osnet_ = Edit(hwnd_, IDC_OSNET, 456, 50, 280, 24);
    CreateWindowW(L"STATIC", L"Batch", WS_CHILD | WS_VISIBLE, 746, 52, 44, 20, hwnd_, nullptr, inst_, nullptr);
    batch_ = Edit(hwnd_, IDC_BATCH, 792, 50, 40, 24);
    gpu_ = CreateWindowW(L"BUTTON", L"Use GPU", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 844, 50, 90, 24, hwnd_,
                         reinterpret_cast<HMENU>(IDC_GPU), inst_, nullptr);

    CreateWindowW(L"BUTTON", L"Load Models", WS_CHILD | WS_VISIBLE, 16, 86, 110, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_LOAD), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Start Detect", WS_CHILD | WS_VISIBLE, 136, 86, 110, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_START), inst_, nullptr);
    CreateWindowW(L"BUTTON", L"Stop", WS_CHILD | WS_VISIBLE, 256, 86, 80, 28, hwnd_,
                  reinterpret_cast<HMENU>(IDC_STOP), inst_, nullptr);

    tubes_ = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT, 16, 126, 930, 220, hwnd_,
                           reinterpret_cast<HMENU>(IDC_TUBES), inst_, nullptr);
    ListView_SetExtendedListViewStyle(tubes_, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    const wchar_t* names[] = {L"Track", L"Class", L"Start", L"End", L"Samples", L"Person"};
    int widths[] = {70, 120, 120, 120, 90, 90};
    for (int i = 0; i < 6; ++i) {
        col.pszText = const_cast<wchar_t*>(names[i]);
        col.cx = widths[i];
        ListView_InsertColumn(tubes_, i, &col);
    }

    log_ = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                         16, 358, 930, 260, hwnd_, reinterpret_cast<HMENU>(IDC_LOG), inst_, nullptr);

    SetText(host_, cfg_.mysql.host);
    SetText(port_, std::to_string(cfg_.mysql.port));
    SetText(user_, cfg_.mysql.user);
    SetText(pass_, cfg_.mysql.password);
    SetText(yolo_, cfg_.yoloModel);
    SetText(osnet_, cfg_.osnetModel);
    SetText(batch_, std::to_string(cfg_.batchSize));
    SendMessageW(gpu_, BM_SETCHECK, cfg_.useGpu ? BST_CHECKED : BST_UNCHECKED, 0);
}

void DetectWindow::Append(const std::string& line) {
    std::wstring w = Utf8ToWide(line + "\r\n");
    int len = GetWindowTextLengthW(log_);
    SendMessageW(log_, EM_SETSEL, len, len);
    SendMessageW(log_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(w.c_str()));

    ListView_DeleteAllItems(tubes_);
    int i = 0;
    for (const auto& t : engine_->LastTubes()) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        std::wstring track = std::to_wstring(t.trackId);
        item.pszText = track.data();
        ListView_InsertItem(tubes_, &item);
        std::wstring cls = Utf8ToWide(t.className);
        std::wstring st = std::to_wstring(t.startMs);
        std::wstring en = std::to_wstring(t.endMs);
        std::wstring sm = std::to_wstring(t.samples.size());
        std::wstring pid = std::to_wstring(t.personId);
        ListView_SetItemText(tubes_, i, 1, cls.data());
        ListView_SetItemText(tubes_, i, 2, st.data());
        ListView_SetItemText(tubes_, i, 3, en.data());
        ListView_SetItemText(tubes_, i, 4, sm.data());
        ListView_SetItemText(tubes_, i, 5, pid.data());
        ++i;
    }
}

MysqlConfig DetectWindow::ReadMysql() const {
    MysqlConfig c = cfg_.mysql;
    c.host = Text(host_);
    c.port = static_cast<uint16_t>(atoi(Text(port_).c_str()));
    c.user = Text(user_);
    c.password = Text(pass_);
    return c;
}

LRESULT DetectWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            Build();
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_CONNECT: {
                    std::string err;
                    cfg_.mysql = ReadMysql();
                    if (!engine_->ConnectMysql(cfg_.mysql, err)) MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"MySQL", MB_ICONERROR);
                    else Append("MySQL connected.");
                    SaveDetectConfig("cms_detect.ini", cfg_);
                    break;
                }
                case IDC_LOAD: {
                    cfg_.yoloModel = Text(yolo_);
                    cfg_.osnetModel = Text(osnet_);
                    cfg_.batchSize = std::max(1, atoi(Text(batch_).c_str()));
                    cfg_.useGpu = SendMessageW(gpu_, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    std::string err;
                    if (!engine_->LoadModels(cfg_, err)) MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"Models", MB_ICONERROR);
                    else Append(cfg_.useGpu ? "Models loaded on GPU (CPU fallback if CUDA is missing)." : "Models loaded on CPU.");
                    SaveDetectConfig("cms_detect.ini", cfg_);
                    break;
                }
                case IDC_START:
                    engine_->Start([this](const std::string& s) {
                        PostMessageW(hwnd_, WM_APP + 2, 0, reinterpret_cast<LPARAM>(new std::string(s)));
                    });
                    Append("Detection worker started.");
                    break;
                case IDC_STOP:
                    engine_->Stop();
                    Append("Detection worker stopped.");
                    break;
            }
            return 0;
        case WM_APP + 2: {
            auto* s = reinterpret_cast<std::string*>(lp);
            if (s) {
                Append(*s);
                delete s;
            }
            return 0;
        }
        case WM_DESTROY:
            engine_->Stop();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace cms
