#pragma once
#include <windows.h>

class DelayDialog {
public:
    static bool Show(HWND parent, int& seconds);

private:
    static LRESULT CALLBACK DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    static void LayoutControls(HWND hwnd, UINT dpi);

    // UI IDs
    static const int IDC_LBL_PROMPT = 200;
    static const int IDC_EDIT_SECONDS = 201;
    static const int IDC_BTN_OK = 202;
    static const int IDC_BTN_CANCEL = 203;
    static const int IDC_SLIDER_SECONDS = 204;
};
