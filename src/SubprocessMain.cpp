// CEF subprocess host.
//
// Chromium's renderer, GPU and utility processes are separate executables. CEF
// launches this helper (browser_subprocess_path) for each of them, and the very
// first thing it does is hand control back to Chromium via CefExecuteProcess.

#include <windows.h>

#include "include/cef_app.h"

int APIENTRY wWinMain (HINSTANCE, HINSTANCE, LPWSTR, int)
{
    CefMainArgs mainArgs (GetModuleHandleW (nullptr));

    // No custom CefApp is needed in subprocesses: CefExecuteProcess returns -1
    // in the browser process and runs the subprocess loop otherwise.
    CefRefPtr<CefApp> app;

    return CefExecuteProcess (mainArgs, app, nullptr);
}
