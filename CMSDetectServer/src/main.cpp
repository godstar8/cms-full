#include "DetectWindow.h"
#include "DetectEngine.h"
#include "cms/Log.h"
#include "cms/Net.h"

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    cms::NetInit();
    cms::SetLogFile("cms_detect_server.log");
    cms::DetectEngine engine;
    cms::DetectWindow wnd(&engine);
    if (!wnd.Create(inst)) return 1;
    int rc = wnd.Run();
    cms::NetShutdown();
    return rc;
}
