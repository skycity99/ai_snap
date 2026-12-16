#include "DelayDialog.h"
#include "DpiHelper.h"
#include <commctrl.h>
#include <string>

static int* g_pSeconds = nullptr;
static bool g_confirmed = false;
static HFONT g_hDelayFont = NULL;

void DelayDialog::LayoutControls(HWND hwnd, UINT dpi) {
    if (g_hDelayFont) {
        DeleteObject(g_hDelayFont);
        g_hDelayFont = NULL;
    }
    g_hDelayFont = DpiHelper::CreateUiFont(dpi, 9, FW_NORMAL);

    auto S = [dpi](int v) { return DpiHelper::Scale(v, dpi); };

    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_PROMPT), NULL, S(20), S(18), S(280), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_EDIT_SECONDS), NULL, S(20), S(46), S(60), S(26), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_SLIDER_SECONDS), NULL, S(92), S(44), S(208), S(32), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_OK), NULL, S(68), S(96), S(86), S(32), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_CANCEL), NULL, S(168), S(96), S(86), S(32), SWP_NOZORDER);

    DpiHelper::ApplyFontToChildren(hwnd, g_hDelayFont);
}

bool DelayDialog::Show(HWND parent, int& seconds) {
    g_pSeconds = &seconds;
    g_confirmed = false;
    *g_pSeconds = 3; // Default

    WNDCLASS wc = { 0 };
    if (!GetClassInfo(GetModuleHandle(NULL), L"GravityDelayDialog", &wc)) {
        wc.lpfnWndProc = DelayDialog::DlgProc;
        wc.hInstance = GetModuleHandle(NULL);
        wc.lpszClassName = L"GravityDelayDialog";
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClass(&wc);
    }

    HMONITOR hMon = parent ? MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST) : NULL;
    if (!hMon) {
        POINT pt = { 0, 0 };
        GetCursorPos(&pt);
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    }
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;
    int w = 0, h = 0;
    DpiHelper::AdjustWindowSizeForClient(DpiHelper::Scale(320, dpi), DpiHelper::Scale(145, dpi), style, exStyle, dpi, w, h);

    // Center on parent or monitor work area
    RECT rcParent = { 0 };
    if (parent && IsWindowVisible(parent)) {
        GetWindowRect(parent, &rcParent);
    } else {
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfo(hMon, &mi)) {
            rcParent = mi.rcWork;
        }
    }
    int x = rcParent.left + (rcParent.right - rcParent.left - w) / 2;
    int y = rcParent.top + (rcParent.bottom - rcParent.top - h) / 2;
    DpiHelper::ClampToMonitorWorkArea(x, y, w, h, hMon);

    HWND hwnd = CreateWindowEx(
        exStyle, L"GravityDelayDialog", L"Delay Capture",
        style,
        x, y, w, h,
        parent, NULL, GetModuleHandle(NULL), NULL
    );

    if (!hwnd) return false;

    EnableWindow(parent, FALSE);
    MSG msg;
    bool running = true;
    while (running && GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_QUIT) {
            running = false;
        }
        if (!IsWindow(hwnd)) running = false;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);

    return g_confirmed;
}

LRESULT CALLBACK DelayDialog::DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    if (uMsg == WM_CREATE) {
        CreateWindow(L"STATIC", L"Enter delay in seconds:", WS_CHILD | WS_VISIBLE,
            0, 0, 100, 20, hwnd, (HMENU)IDC_LBL_PROMPT, GetModuleHandle(NULL), NULL);

        HWND hEdit = CreateWindow(L"EDIT", L"3", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER | ES_CENTER,
            0, 0, 60, 25, hwnd, (HMENU)IDC_EDIT_SECONDS, GetModuleHandle(NULL), NULL);
        SendMessage(hEdit, EM_SETLIMITTEXT, 2, 0);

        HWND hSlider = CreateWindow(TRACKBAR_CLASS, L"Trackbar Control",
            WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS | TBS_ENABLESELRANGE,
            0, 0, 180, 30, hwnd, (HMENU)IDC_SLIDER_SECONDS, GetModuleHandle(NULL), NULL);

        SendMessage(hSlider, TBM_SETRANGE, (WPARAM)TRUE, (LPARAM)MAKELONG(1, 30));
        SendMessage(hSlider, TBM_SETPOS, (WPARAM)TRUE, (LPARAM)*g_pSeconds);

        CreateWindow(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            0, 0, 80, 30, hwnd, (HMENU)IDC_BTN_OK, GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 80, 30, hwnd, (HMENU)IDC_BTN_CANCEL, GetModuleHandle(NULL), NULL);

        LayoutControls(hwnd, DpiHelper::GetWindowDpi(hwnd));
        SetFocus(hEdit);
        return 0;
    }

    if (uMsg == WM_DPICHANGED) {
        UINT newDpi = HIWORD(wp);
        const RECT* prcNew = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, NULL,
            prcNew->left, prcNew->top,
            prcNew->right - prcNew->left,
            prcNew->bottom - prcNew->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutControls(hwnd, newDpi);
        return 0;
    }

    if (uMsg == WM_HSCROLL) {
        HWND hSlider = (HWND)lp;
        if (hSlider == GetDlgItem(hwnd, IDC_SLIDER_SECONDS)) {
            int pos = (int)SendMessage(hSlider, TBM_GETPOS, 0, 0);
            wchar_t buf[10];
            _itow_s(pos, buf, 10);
            SetDlgItemText(hwnd, IDC_EDIT_SECONDS, buf);
        }
        return 0;
    }

    if (uMsg == WM_COMMAND) {
        int id = LOWORD(wp);
        int code = HIWORD(wp);

        if (id == IDC_EDIT_SECONDS && code == EN_CHANGE) {
            wchar_t buf[10];
            GetDlgItemText(hwnd, IDC_EDIT_SECONDS, buf, 10);
            int val = _wtoi(buf);
            if (val < 1) val = 1;
            if (val > 30) val = 30;
            SendDlgItemMessage(hwnd, IDC_SLIDER_SECONDS, TBM_SETPOS, TRUE, val);
        }

        if (id == IDC_BTN_OK) {
            wchar_t buf[10];
            GetDlgItemText(hwnd, IDC_EDIT_SECONDS, buf, 10);
            *g_pSeconds = _wtoi(buf);
            if (*g_pSeconds < 1) *g_pSeconds = 1;
            g_confirmed = true;
            DestroyWindow(hwnd);
        } else if (id == IDC_BTN_CANCEL) {
            g_confirmed = false;
            DestroyWindow(hwnd);
        }
        return 0;
    }

    if (uMsg == WM_CLOSE) {
        g_confirmed = false;
        DestroyWindow(hwnd);
        return 0;
    }

    if (uMsg == WM_DESTROY) {
        if (g_hDelayFont) {
            DeleteObject(g_hDelayFont);
            g_hDelayFont = NULL;
        }
        return 0;
    }

    return DefWindowProc(hwnd, uMsg, wp, lp);
}
