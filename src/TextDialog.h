#pragma once
#include <windows.h>
#include <string>
#include <commdlg.h>
#include "Shape.h"

// Dialog Result Structure
struct TextDialogResult {
    std::wstring text;
    int fontSize = 24; // 12, 24, 48, 72
    int bgFill = 0; // 0, 1, 2
    int borderStyle = 0; // 0:Solid, 1:Dash, 2:Dot, 3:None
    COLORREF color = RGB(255, 0, 0);       // Border Color
    COLORREF textColor = RGB(0, 0, 0);     // Text Color
    bool confirmed = false;
};

class TextDialog {
public:
    static bool Show(HWND parent, int x, int y, TextDialogResult& result);

private:
    static LRESULT CALLBACK DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    static void LayoutControls(HWND hwnd, UINT dpi);

    // UI IDs
    static const int IDC_EDIT_TEXT = 101;
    static const int IDC_BTN_FILL = 102;
    static const int IDC_BTN_COLOR = 103; // Border Color
    static const int IDC_BTN_TEXT_COLOR = 110; // New Text Color Button
    static const int IDC_SLIDER_SIZE = 104; // New Slider
    static const int IDC_BTN_STYLE = 105;
    static const int IDC_BTN_OK = 106;
    static const int IDC_BTN_CANCEL = 107;
    static const int IDC_PREVIEW_BOX = 108; // New Preview
    static const int IDC_LBL_SIZE = 109;
};
