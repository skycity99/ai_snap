#include "PromptDialog.h"
#include "DpiHelper.h"
#include <gdiplus.h>

using namespace Gdiplus;

static int g_choice = 0; // 0:Cancel, 1:Save, 2:Copy
static HFONT g_hPromptFont = NULL;

void PromptDialog::LayoutControls(HWND hwnd, UINT dpi) {
    if (g_hPromptFont) {
        DeleteObject(g_hPromptFont);
        g_hPromptFont = NULL;
    }
    g_hPromptFont = DpiHelper::CreateUiFont(dpi, 9, FW_NORMAL);

    auto S = [dpi](int v) { return DpiHelper::Scale(v, dpi); };

    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_PROMPT), NULL, S(15), S(20), S(360), S(22), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_SAVE),   NULL, S(16), S(60), S(130), S(40), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_COPY),   NULL, S(156), S(60), S(104), S(40), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_CANCEL), NULL, S(270), S(60), S(104), S(40), SWP_NOZORDER);

    DpiHelper::ApplyFontToChildren(hwnd, g_hPromptFont);
}

int PromptDialog::Show(HWND parent, int x, int y) {
    g_choice = 0;

    WNDCLASS wc = { 0 };
    if (!GetClassInfo(GetModuleHandle(NULL), L"GravityPromptDialog", &wc)) {
        wc.lpfnWndProc = PromptDialog::DlgProc;
        wc.hInstance = GetModuleHandle(NULL);
        wc.lpszClassName = L"GravityPromptDialog";
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClass(&wc);
    }

    HMONITOR hMon = MonitorFromPoint({ x, y }, MONITOR_DEFAULTTONEAREST);
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;
    int w = 0, h = 0;
    DpiHelper::AdjustWindowSizeForClient(DpiHelper::Scale(390, dpi), DpiHelper::Scale(125, dpi), style, exStyle, dpi, w, h);

    // Center at target x,y and clamp to monitor work area
    int dx = x - w / 2;
    int dy = y - h / 2;
    DpiHelper::ClampToMonitorWorkArea(dx, dy, w, h, hMon);

    HWND hwnd = CreateWindowEx(
        exStyle, L"GravityPromptDialog", L"Capture Finished",
        style,
        dx, dy, w, h,
        parent, NULL, GetModuleHandle(NULL), NULL
    );

    if (!hwnd) return 0;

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

    return g_choice;
}

LRESULT CALLBACK PromptDialog::DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    if (uMsg == WM_CREATE) {
        CreateWindow(L"STATIC", L"What do you want to do?", WS_CHILD | WS_VISIBLE | SS_CENTER,
            0, 0, 100, 20, hwnd, (HMENU)IDC_LBL_PROMPT, GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Save to File", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW,
            0, 0, 130, 40, hwnd, (HMENU)IDC_BTN_SAVE, GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Copy", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW,
            0, 0, 100, 40, hwnd, (HMENU)IDC_BTN_COPY, GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW,
            0, 0, 100, 40, hwnd, (HMENU)IDC_BTN_CANCEL, GetModuleHandle(NULL), NULL);

        LayoutControls(hwnd, DpiHelper::GetWindowDpi(hwnd));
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
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    }

    if (uMsg == WM_DRAWITEM) {
        LPDRAWITEMSTRUCT pDis = (LPDRAWITEMSTRUCT)lp;
        UINT dpi = DpiHelper::GetWindowDpi(hwnd);
        float s = DpiHelper::ScaleF(1.0f, dpi);

        // Background
        FillRect(pDis->hDC, &pDis->rcItem, (HBRUSH)(COLOR_BTNFACE + 1));

        RECT rcItem = pDis->rcItem;
        if (pDis->itemState & ODS_SELECTED) {
            DrawEdge(pDis->hDC, &rcItem, EDGE_SUNKEN, BF_RECT);
            OffsetRect(&rcItem, DpiHelper::Scale(1, dpi), DpiHelper::Scale(1, dpi));
        } else {
            DrawEdge(pDis->hDC, &rcItem, EDGE_RAISED, BF_RECT);
        }

        if (pDis->itemState & ODS_FOCUS) {
            RECT rcFocus = rcItem;
            int pad = DpiHelper::Scale(3, dpi);
            InflateRect(&rcFocus, -pad, -pad);
            DrawFocusRect(pDis->hDC, &rcFocus);
        }

        HFONT hFontUse = g_hPromptFont ? g_hPromptFont : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT hOldFont = (HFONT)SelectObject(pDis->hDC, hFontUse);

        wchar_t txt[32] = { 0 };
        GetWindowText((HWND)pDis->hwndItem, txt, 32);

        SIZE sz = { 0 };
        GetTextExtentPoint32(pDis->hDC, txt, (int)wcslen(txt), &sz);

        int iconSize = DpiHelper::Scale(16, dpi);
        int gap = DpiHelper::Scale(6, dpi);
        int contentW = iconSize + gap + sz.cx;

        int startX = rcItem.left + (rcItem.right - rcItem.left - contentW) / 2;
        int cy = rcItem.top + (rcItem.bottom - rcItem.top) / 2;

        float ix = (REAL)startX;
        float iy = (REAL)(cy - iconSize / 2);

        {
            Graphics g(pDis->hDC);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            Pen pen(Color(255, 50, 50, 55), DpiHelper::ScaleF(1.6f, dpi));
            pen.SetStartCap(LineCapRound);
            pen.SetEndCap(LineCapRound);

            if (pDis->CtlID == IDC_BTN_SAVE) {
                // Save tray + down arrow
                g.DrawLine(&pen, ix + 8.0f * s, iy + 1.5f * s, ix + 8.0f * s, iy + 10.5f * s);
                g.DrawLine(&pen, ix + 4.5f * s, iy + 7.0f * s, ix + 8.0f * s, iy + 10.5f * s);
                g.DrawLine(&pen, ix + 11.5f * s, iy + 7.0f * s, ix + 8.0f * s, iy + 10.5f * s);
                g.DrawLine(&pen, ix + 2.0f * s, iy + 10.5f * s, ix + 2.0f * s, iy + 14.0f * s);
                g.DrawLine(&pen, ix + 2.0f * s, iy + 14.0f * s, ix + 14.0f * s, iy + 14.0f * s);
                g.DrawLine(&pen, ix + 14.0f * s, iy + 14.0f * s, ix + 14.0f * s, iy + 10.5f * s);
            } else if (pDis->CtlID == IDC_BTN_COPY) {
                // Dual overlapping rectangles
                g.DrawRectangle(&pen, ix + 5.0f * s, iy + 1.5f * s, 9.0f * s, 10.5f * s);
                SolidBrush fill(Color(255, 240, 240, 240));
                g.FillRectangle(&fill, ix + 1.5f * s, iy + 4.5f * s, 9.0f * s, 10.5f * s);
                g.DrawRectangle(&pen, ix + 1.5f * s, iy + 4.5f * s, 9.0f * s, 10.5f * s);
            } else if (pDis->CtlID == IDC_BTN_CANCEL) {
                // Crisp X
                g.DrawLine(&pen, ix + 2.5f * s, iy + 2.5f * s, ix + 13.5f * s, iy + 13.5f * s);
                g.DrawLine(&pen, ix + 13.5f * s, iy + 2.5f * s, ix + 2.5f * s, iy + 13.5f * s);
            }
        }

        SetBkMode(pDis->hDC, TRANSPARENT);
        SetTextColor(pDis->hDC, GetSysColor(COLOR_BTNTEXT));
        TextOut(pDis->hDC, startX + iconSize + gap, cy - sz.cy / 2, txt, (int)wcslen(txt));

        SelectObject(pDis->hDC, hOldFont);
        return TRUE;
    }

    if (uMsg == WM_COMMAND) {
        int id = LOWORD(wp);
        if (id == IDC_BTN_SAVE) {
            g_choice = 1;
            DestroyWindow(hwnd);
        } else if (id == IDC_BTN_COPY) {
            g_choice = 2;
            DestroyWindow(hwnd);
        } else if (id == IDC_BTN_CANCEL) {
            g_choice = 0;
            DestroyWindow(hwnd);
        }
        return 0;
    }

    if (uMsg == WM_CLOSE) {
        g_choice = 0;
        DestroyWindow(hwnd);
        return 0;
    }

    if (uMsg == WM_DESTROY) {
        if (g_hPromptFont) {
            DeleteObject(g_hPromptFont);
            g_hPromptFont = NULL;
        }
        return 0;
    }

    return DefWindowProc(hwnd, uMsg, wp, lp);
}
