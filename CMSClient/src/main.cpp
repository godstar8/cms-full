#include "ClientWindow.h"
#include "cms/Net.h"

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    cms::NetInit();
    cms::ClientWindow wnd;
    if (!wnd.Create(inst)) return 1;
    int rc = wnd.Run();
    cms::NetShutdown();
    return rc;
}
