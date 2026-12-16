#include "TextDialog.h"
#include "DpiHelper.h"
#include <gdiplus.h>
#include <string>
#include <vector>
#include <algorithm>
#include <windowsx.h>
#include <commctrl.h> // For Trackbar

#pragma comment(lib, "Comctl32.lib")

using namespace Gdiplus;

static TextDialogResult *g_pResult = nullptr;
static HFONT g_hTextDlgFont = NULL;

static COLORREF GetContrastTextColor(COLORREF bg) {
    int r = GetRValue(bg);
    int g = GetGValue(bg);
    int b = GetBValue(bg);
    double lum = 0.299 * r + 0.587 * g + 0.114 * b;
    return (lum > 128.0) ? RGB(0, 0, 0) : RGB(255, 255, 255);
}

void TextDialog::LayoutControls(HWND hwnd, UINT dpi) {
    if (g_hTextDlgFont) {
        DeleteObject(g_hTextDlgFont);
        g_hTextDlgFont = NULL;
    }
    g_hTextDlgFont = DpiHelper::CreateUiFont(dpi, 9, FW_NORMAL);

    auto S = [dpi](int v) { return DpiHelper::Scale(v, dpi); };

    // 1. Edit Box (Left Top)
    SetWindowPos(GetDlgItem(hwnd, IDC_EDIT_TEXT), NULL, S(20), S(20), S(340), S(150), SWP_NOZORDER);

    // 2. Settings Row 1
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_FILL),       NULL, S(20),  S(186), S(106), S(32), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_COLOR),      NULL, S(136), S(186), S(106), S(32), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_TEXT_COLOR), NULL, S(252), S(186), S(108), S(32), SWP_NOZORDER);

    // Settings Row 2
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_STYLE),   NULL, S(20),  S(232), S(120), S(32), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_SIZE),    NULL, S(150), S(239), S(68),  S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_SLIDER_SIZE), NULL, S(220), S(232), S(140), S(32), SWP_NOZORDER);

    // 3. Preview GroupBox (Right Side)
    SetWindowPos(GetDlgItem(hwnd, IDC_PREVIEW_BOX), NULL, S(380), S(14), S(380), S(320), SWP_NOZORDER);

    // 4. OK / Cancel (Bottom)
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_OK),     NULL, S(260), S(354), S(120), S(36), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_CANCEL), NULL, S(400), S(354), S(120), S(36), SWP_NOZORDER);

    DpiHelper::ApplyFontToChildren(hwnd, g_hTextDlgFont);
}

bool TextDialog::Show(HWND parent, int targetX, int targetY,
                      TextDialogResult &result) {
    g_pResult = &result;

    // Register Dialog Class if not already
    WNDCLASS wc = {0};
    if (!GetClassInfo(GetModuleHandle(NULL), L"GravityTextDialog", &wc)) {
        wc.lpfnWndProc = TextDialog::DlgProc;
        wc.hInstance = GetModuleHandle(NULL);
        wc.lpszClassName = L"GravityTextDialog";
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClass(&wc);
    }

    HMONITOR hMon = MonitorFromPoint({ targetX, targetY }, MONITOR_DEFAULTTONEAREST);
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;
    int w = 0, h = 0;
    DpiHelper::AdjustWindowSizeForClient(DpiHelper::Scale(780, dpi), DpiHelper::Scale(410, dpi), style, exStyle, dpi, w, h);

    // Center around target (center of selection) and clamp to monitor work area
    int x = targetX - w / 2;
    int y = targetY - h / 2;
    DpiHelper::ClampToMonitorWorkArea(x, y, w, h, hMon);

    HWND hwnd = CreateWindowEx(
        exStyle, L"GravityTextDialog", L"Add Text",
        style, x, y, w, h, parent, NULL,
        GetModuleHandle(NULL), NULL);

    if (!hwnd)
        return false;

    // Message Loop for Modal Behavior
    EnableWindow(parent, FALSE);
    MSG msg;
    bool running = true;
    while (running && GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_QUIT) {
            running = false;
        }
        if (!IsWindow(hwnd))
            running = false;

        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);

    return result.confirmed;
}

// Helper to draw preview into offscreen buffer of size (boxW x boxH)
static void DrawPreview(HDC hdc, int boxW, int boxH,
                        const TextDialogResult &res, UINT dpi) {
    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    // Draw Preview Box Background
    SolidBrush bg(Color(255, 200, 200, 200));
    g.FillRectangle(&bg, 0, 0, boxW, boxH);

    // Calculate Center of Preview Box
    int cx = boxW / 2;
    int cy = boxH / 2;

    FontFamily fontFamily(L"Segoe UI");
    Font font(&fontFamily, (REAL)res.fontSize, FontStyleBold, UnitPoint);

    // Measure
    std::wstring txt = res.text.empty() ? L"Preview" : res.text;
    RectF bound;
    g.MeasureString(txt.c_str(), -1, &font, PointF(0, 0), &bound);

    REAL pad = DpiHelper::ScaleF(20.0f, dpi);
    REAL w = bound.Width + pad;
    REAL h = bound.Height + pad;

    float previewW = (float)boxW;
    float previewH = (float)boxH;
    float scale = 1.0f;

    if (w > previewW || h > previewH) {
        float sx = previewW / w;
        float sy = previewH / h;
        scale = (std::min)(sx, sy) * 0.9f; // 10% padding
    }

    // Apply Transform
    Matrix mx;
    mx.Translate((REAL)cx, (REAL)cy);
    mx.Scale(scale, scale);
    mx.Translate(-(REAL)cx, -(REAL)cy);
    g.SetTransform(&mx);

    RectF rect(cx - w / 2.0f, cy - h / 2.0f, w, h);

    // Draw Shape Background
    if (res.bgFill == 1) {
        SolidBrush sbg(Color(128, 255, 255, 255));
        g.FillRectangle(&sbg, rect);
    } else if (res.bgFill == 2) {
        SolidBrush sbg(Color(128, 0, 0, 0));
        g.FillRectangle(&sbg, rect);
    }

    // Draw Shape Border
    Color c;
    c.SetFromCOLORREF(res.color);
    if (res.borderStyle != 3) { // 3 is None
        Pen pen(c, DpiHelper::ScaleF(3.0f, dpi));
        DashStyle ds = DashStyleSolid;
        if (res.borderStyle == 1)
            ds = DashStyleDash;
        else if (res.borderStyle == 2)
            ds = DashStyleDot;
        pen.SetDashStyle(ds);
        g.DrawRectangle(&pen, rect);
    }

    // Draw Shape Text
    Color tc;
    tc.SetFromCOLORREF(res.textColor);
    SolidBrush textBrush(tc);
    StringFormat format;
    format.SetAlignment(StringAlignmentCenter);
    format.SetLineAlignment(StringAlignmentCenter);
    g.DrawString(txt.c_str(), -1, &font, rect, &format, &textBrush);

    g.ResetTransform();
}

LRESULT CALLBACK TextDialog::DlgProc(HWND hwnd, UINT uMsg, WPARAM wp,
                                     LPARAM lp) {
    if (uMsg == WM_CREATE) {
        INITCOMMONCONTROLSEX icex;
        icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
        icex.dwICC = ICC_BAR_CLASSES;
        InitCommonControlsEx(&icex);

        // 1. Edit Box (Left Top)
        CreateWindow(L"EDIT", g_pResult->text.c_str(),
                     WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE |
                         ES_AUTOVSCROLL | ES_LEFT,
                     0, 0, 340, 150, hwnd, (HMENU)IDC_EDIT_TEXT,
                     GetModuleHandle(NULL), NULL);

        // 2. Settings
        const wchar_t *fillLabels[] = {L"Fill: Trans", L"Fill: White", L"Fill: Black"};
        int fillIdx = (g_pResult->bgFill >= 0 && g_pResult->bgFill <= 2) ? g_pResult->bgFill : 0;
        CreateWindow(L"BUTTON", fillLabels[fillIdx],
                     WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 100, 30, hwnd,
                     (HMENU)IDC_BTN_FILL, GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Border Color",
                     WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW,
                     0, 0, 100, 30, hwnd, (HMENU)IDC_BTN_COLOR,
                     GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Text Color",
                     WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW,
                     0, 0, 100, 30, hwnd, (HMENU)IDC_BTN_TEXT_COLOR,
                     GetModuleHandle(NULL), NULL);

        const wchar_t *styleLabels[] = {L"Style: Solid", L"Style: Dash", L"Style: Dot", L"Style: None"};
        int styleIdx = (g_pResult->borderStyle >= 0 && g_pResult->borderStyle <= 3) ? g_pResult->borderStyle : 0;
        CreateWindow(L"BUTTON", styleLabels[styleIdx],
                     WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 120, 30, hwnd,
                     (HMENU)IDC_BTN_STYLE, GetModuleHandle(NULL), NULL);

        std::wstring sizeLbl = L"Size: " + std::to_wstring(g_pResult->fontSize);
        CreateWindow(L"STATIC", sizeLbl.c_str(), WS_CHILD | WS_VISIBLE, 0, 0, 60,
                     20, hwnd, (HMENU)IDC_LBL_SIZE, GetModuleHandle(NULL), NULL);

        HWND hSlider = CreateWindow(
            TRACKBAR_CLASS, L"Trackbar Control",
            WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS | TBS_ENABLESELRANGE, 0, 0, 140,
            30, hwnd, (HMENU)IDC_SLIDER_SIZE, GetModuleHandle(NULL), NULL);

        SendMessage(hSlider, TBM_SETRANGE, (WPARAM)TRUE,
                    (LPARAM)MAKELONG(8, 100)); // Min 8, Max 100
        SendMessage(hSlider, TBM_SETPAGESIZE, 0, (LPARAM)10);
        SendMessage(hSlider, TBM_SETPOS, (WPARAM)TRUE, (LPARAM)g_pResult->fontSize);

        // 3. Preview Box (Right Side)
        CreateWindow(L"BUTTON", L"Preview", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                     0, 0, 380, 320, hwnd, (HMENU)IDC_PREVIEW_BOX,
                     GetModuleHandle(NULL), NULL);

        // 4. OK/Cancel (Bottom)
        CreateWindow(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                     0, 0, 120, 36, hwnd, (HMENU)IDC_BTN_OK,
                     GetModuleHandle(NULL), NULL);

        CreateWindow(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                     0, 0, 120, 36, hwnd, (HMENU)IDC_BTN_CANCEL,
                     GetModuleHandle(NULL), NULL);

        LayoutControls(hwnd, DpiHelper::GetWindowDpi(hwnd));
        SetFocus(GetDlgItem(hwnd, IDC_EDIT_TEXT));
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

    if (uMsg == WM_HSCROLL) {
        HWND hSliderPos = (HWND)lp;
        if (GetDlgCtrlID(hSliderPos) == IDC_SLIDER_SIZE) {
            int pos = (int)SendMessage(hSliderPos, TBM_GETPOS, 0, 0);
            g_pResult->fontSize = pos;
            std::wstring s = L"Size: " + std::to_wstring(pos);
            SetDlgItemText(hwnd, IDC_LBL_SIZE, s.c_str());
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    if (uMsg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        UINT dpi = DpiHelper::GetWindowDpi(hwnd);
        auto S = [dpi](int v) { return DpiHelper::Scale(v, dpi); };

        // Content area inside Preview GroupBox (380, 14, 380, 320)
        RECT rc;
        rc.left = S(392);
        rc.top = S(36);
        rc.right = S(748);
        rc.bottom = S(322);

        int boxW = rc.right - rc.left;
        int boxH = rc.bottom - rc.top;
        if (boxW > 0 && boxH > 0) {
            HDC hdcMem = CreateCompatibleDC(hdc);
            HBITMAP hbmMem = CreateCompatibleBitmap(hdc, boxW, boxH);
            HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbmMem);

            DrawPreview(hdcMem, boxW, boxH, *g_pResult, dpi);
            BitBlt(hdc, rc.left, rc.top, boxW, boxH, hdcMem, 0, 0, SRCCOPY);

            SelectObject(hdcMem, hbmOld);
            DeleteObject(hbmMem);
            DeleteDC(hdcMem);
        }

        EndPaint(hwnd, &ps);
        return 0;
    }

    if (uMsg == WM_COMMAND) {
        int id = LOWORD(wp);
        int code = HIWORD(wp);

        if (id == IDC_EDIT_TEXT && code == EN_CHANGE) {
            int len = GetWindowTextLength(GetDlgItem(hwnd, IDC_EDIT_TEXT));
            std::vector<wchar_t> buf(len + 1);
            GetWindowText(GetDlgItem(hwnd, IDC_EDIT_TEXT), buf.data(), len + 1);
            g_pResult->text = buf.data();
            InvalidateRect(hwnd, NULL, FALSE);
        }

        if (id == IDC_BTN_OK) {
            int len = GetWindowTextLength(GetDlgItem(hwnd, IDC_EDIT_TEXT));
            std::vector<wchar_t> buf(len + 1);
            GetWindowText(GetDlgItem(hwnd, IDC_EDIT_TEXT), buf.data(), len + 1);
            g_pResult->text = buf.data();
            g_pResult->confirmed = true;
            DestroyWindow(hwnd);
        } else if (id == IDC_BTN_CANCEL) {
            g_pResult->confirmed = false;
            DestroyWindow(hwnd);
        } else if (id == IDC_BTN_FILL) {
            g_pResult->bgFill = (g_pResult->bgFill + 1) % 3;
            const wchar_t *labels[] = {L"Fill: Trans", L"Fill: White",
                                       L"Fill: Black"};
            SetWindowText((HWND)lp, labels[g_pResult->bgFill]);
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (id == IDC_BTN_COLOR) {
            CHOOSECOLOR cc = {0};
            static COLORREF customColors[16] = {0};
            cc.lStructSize = sizeof(cc);
            cc.hwndOwner = hwnd;
            cc.lpCustColors = customColors;
            cc.rgbResult = g_pResult->color;
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColor(&cc)) {
                g_pResult->color = cc.rgbResult;
                InvalidateRect(hwnd, NULL, FALSE);
                InvalidateRect((HWND)lp, NULL, TRUE);
            }
        } else if (id == IDC_BTN_TEXT_COLOR) {
            CHOOSECOLOR cc = {0};
            static COLORREF customColorsT[16] = {0};
            cc.lStructSize = sizeof(cc);
            cc.hwndOwner = hwnd;
            cc.lpCustColors = customColorsT;
            cc.rgbResult = g_pResult->textColor;
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColor(&cc)) {
                g_pResult->textColor = cc.rgbResult;
                InvalidateRect(hwnd, NULL, FALSE);
                InvalidateRect((HWND)lp, NULL, TRUE);
            }
        } else if (id == IDC_BTN_STYLE) {
            g_pResult->borderStyle = (g_pResult->borderStyle + 1) % 4;
            const wchar_t *labels[] = {L"Style: Solid", L"Style: Dash", L"Style: Dot",
                                       L"Style: None"};
            SetWindowText((HWND)lp, labels[g_pResult->borderStyle]);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    if (uMsg == WM_DRAWITEM) {
        LPDRAWITEMSTRUCT pDis = (LPDRAWITEMSTRUCT)lp;
        UINT dpi = DpiHelper::GetWindowDpi(hwnd);

        auto DrawSwatchButton = [&](COLORREF fillCol, const wchar_t* label) {
            HBRUSH br = CreateSolidBrush(fillCol);
            FillRect(pDis->hDC, &pDis->rcItem, br);
            DeleteObject(br);

            if (pDis->itemState & ODS_SELECTED) {
                DrawEdge(pDis->hDC, &pDis->rcItem, EDGE_SUNKEN, BF_RECT);
            } else {
                FrameRect(pDis->hDC, &pDis->rcItem, (HBRUSH)GetStockObject(BLACK_BRUSH));
            }

            if (pDis->itemState & ODS_FOCUS) {
                RECT rcFocus = pDis->rcItem;
                int pad = DpiHelper::Scale(3, dpi);
                InflateRect(&rcFocus, -pad, -pad);
                DrawFocusRect(pDis->hDC, &rcFocus);
            }

            HFONT hFontUse = g_hTextDlgFont ? g_hTextDlgFont : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HFONT hOldFont = (HFONT)SelectObject(pDis->hDC, hFontUse);

            SetBkMode(pDis->hDC, TRANSPARENT);
            SetTextColor(pDis->hDC, GetContrastTextColor(fillCol));
            DrawText(pDis->hDC, label, -1, &pDis->rcItem,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            SelectObject(pDis->hDC, hOldFont);
        };

        if (pDis->CtlID == IDC_BTN_COLOR) {
            DrawSwatchButton(g_pResult->color, L"Border Color");
            return TRUE;
        }
        if (pDis->CtlID == IDC_BTN_TEXT_COLOR) {
            DrawSwatchButton(g_pResult->textColor, L"Text Color");
            return TRUE;
        }
    }

    if (uMsg == WM_CLOSE) {
        g_pResult->confirmed = false;
        DestroyWindow(hwnd);
        return 0;
    }

    if (uMsg == WM_DESTROY) {
        if (g_hTextDlgFont) {
            DeleteObject(g_hTextDlgFont);
            g_hTextDlgFont = NULL;
        }
        return 0;
    }

    return DefWindowProc(hwnd, uMsg, wp, lp);
}
