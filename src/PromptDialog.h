#pragma once
#include <windows.h>

class PromptDialog {
public:
    // Returns 0: Cancel, 1: Save (Yes), 2: Copy (No)
    static int Show(HWND parent, int x, int y);

private:
    static LRESULT CALLBACK DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    static void LayoutControls(HWND hwnd, UINT dpi);

    // UI IDs
    static const int IDC_LBL_PROMPT = 300;
    static const int IDC_BTN_SAVE = 301;
    static const int IDC_BTN_COPY = 302;
    static const int IDC_BTN_CANCEL = 303;
};
