#include "RecordingToolbar.h"
#include "DpiHelper.h"
#include <windowsx.h>
#include <gdiplus.h>
#include <sstream>
#include <iomanip>
#include <algorithm>

using namespace Gdiplus;

RecordingToolbar::RecordingToolbar(HINSTANCE hInstance)
    : m_hInstance(hInstance), m_hwnd(NULL), m_hoveredBtn(-1), m_isDragging(false),
      m_tracking(false), m_isPaused(false), m_durationMs(0), m_fileSizeBytes(0)
{
    m_lastMouse = { 0, 0 };
}

RecordingToolbar::~RecordingToolbar() {
    if (m_hwnd) DestroyWindow(m_hwnd);
}

void RecordingToolbar::GetScaledSize(UINT dpi, int& outW, int& outH) {
    outW = DpiHelper::Scale(280, dpi);
    outH = DpiHelper::Scale(48, dpi);
}

bool RecordingToolbar::Create() {
    WNDCLASS wc = { 0 };
    if (!GetClassInfo(m_hInstance, L"GravityRecordingToolbar", &wc)) {
        wc.lpfnWndProc = RecordingToolbar::WindowProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = L"GravityRecordingToolbar";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
        RegisterClass(&wc);
    }

    POINT pt = { 0, 0 };
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);

    int w = 0, h = 0;
    GetScaledSize(dpi, w, h);

    int x = 0, y = 0;
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfo(hMon, &mi)) {
        x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
        y = mi.rcWork.top + DpiHelper::Scale(12, dpi);
    } else {
        int scrW = GetSystemMetrics(SM_CXSCREEN);
        x = (scrW - w) / 2;
        y = DpiHelper::Scale(50, dpi);
    }

    m_hwnd = CreateWindowEx(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        L"GravityRecordingToolbar", L"Recording",
        WS_POPUP,
        x, y, w, h,
        NULL, NULL, m_hInstance, this
    );

    if (!m_hwnd) return false;

    SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);

    // CRITICAL: Exclude from Capture (WDA_EXCLUDEFROMCAPTURE = 0x00000011)
    SetWindowDisplayAffinity(m_hwnd, 0x00000011);

    return true;
}

void RecordingToolbar::Show() {
    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);
}

void RecordingToolbar::Hide() {
    ShowWindow(m_hwnd, SW_HIDE);
}

void RecordingToolbar::UpdateStatus(long long durationMs, long long fileSizeBytes) {
    if (m_durationMs != durationMs || m_fileSizeBytes != fileSizeBytes) {
        m_durationMs = durationMs;
        m_fileSizeBytes = fileSizeBytes;
        InvalidateRect(m_hwnd, NULL, FALSE);
    }
}

void RecordingToolbar::SetPosition(int x, int y) {
    if (m_hwnd) {
        SetWindowPos(m_hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void RecordingToolbar::PositionOnMonitor(HMONITOR hMon, int desiredCenterX, int desiredTopY) {
    if (!m_hwnd) return;
    if (!hMon) {
        POINT pt = { desiredCenterX, desiredTopY };
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    }
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);
    int w = 0, h = 0;
    GetScaledSize(dpi, w, h);

    int x = desiredCenterX - w / 2;
    int y = desiredTopY;
    DpiHelper::ClampToMonitorWorkArea(x, y, w, h, hMon);

    SetWindowPos(m_hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

void RecordingToolbar::SetCallbacks(std::function<void()> onPause, std::function<void()> onResume, std::function<void()> onStop) {
    m_onPause = onPause;
    m_onResume = onResume;
    m_onStop = onStop;
}

void RecordingToolbar::SetPaused(bool paused) {
    m_isPaused = paused;
    InvalidateRect(m_hwnd, NULL, FALSE);
}

void RecordingToolbar::GetButtonRects(RECT& r1, RECT& r2) const {
    RECT rc = { 0 };
    GetClientRect(m_hwnd, &rc);
    UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);

    int btnSize = DpiHelper::Scale(30, dpi);
    int btnGap = DpiHelper::Scale(8, dpi);
    int padRight = DpiHelper::Scale(10, dpi);

    int top = (rc.bottom - btnSize) / 2;
    int x2 = rc.right - padRight - btnSize;
    int x1 = x2 - btnGap - btnSize;

    r1 = { x1, top, x1 + btnSize, top + btnSize };
    r2 = { x2, top, x2 + btnSize, top + btnSize };
}

std::wstring RecordingToolbar::FormatDuration(long long ms) {
    long long totalSec = ms / 1000;
    long long h = totalSec / 3600;
    long long m = (totalSec % 3600) / 60;
    long long s = totalSec % 60;
    std::wstringstream ss;
    ss << std::setfill(L'0') << std::setw(2) << h << L":"
       << std::setfill(L'0') << std::setw(2) << m << L":"
       << std::setfill(L'0') << std::setw(2) << s;
    return ss.str();
}

std::wstring RecordingToolbar::FormatSize(long long bytes) {
    if (bytes < 0) bytes = 0;
    std::wstringstream ss;
    if (bytes < 1024LL * 1024LL) {
        long long kb = bytes / 1024LL;
        ss << kb << L" KB";
    } else {
        double mb = (double)bytes / (1024.0 * 1024.0);
        ss << std::fixed << std::setprecision(1) << mb << L" MB";
    }
    return ss.str();
}

LRESULT CALLBACK RecordingToolbar::WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    RecordingToolbar* pThis = NULL;
    if (uMsg == WM_NCCREATE) {
        CREATESTRUCT* pCreate = (CREATESTRUCT*)lp;
        pThis = (RecordingToolbar*)pCreate->lpCreateParams;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
    } else {
        pThis = (RecordingToolbar*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
    }

    if (pThis) {
        switch (uMsg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            pThis->OnPaint(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT* prcNew = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, NULL,
                prcNew->left, prcNew->top,
                prcNew->right - prcNew->left,
                prcNew->bottom - prcNew->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN:
            pThis->OnLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONUP:
            pThis->OnLButtonUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSEMOVE:
            pThis->OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSELEAVE:
            pThis->m_tracking = false;
            pThis->m_hoveredBtn = -1;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        }
    }
    return DefWindowProc(hwnd, uMsg, wp, lp);
}

void RecordingToolbar::OnPaint(HDC hdc) {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    int w = rc.right;
    int h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);

    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbmMem = CreateCompatibleBitmap(hdc, w, h);
    HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbmMem);

    Graphics g(hdcMem);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    // Background
    SolidBrush bgBrush(Color(245, 30, 30, 34));
    g.FillRectangle(&bgBrush, 0, 0, w, h);

    float borderW = DpiHelper::ScaleF(1.0f, dpi);
    Pen borderPen(Color(110, 255, 255, 255), borderW);
    g.DrawRectangle(&borderPen, 0.0f, 0.0f, (REAL)(w - 1), (REAL)(h - 1));

    RECT rcBtn1 = { 0 }, rcBtn2 = { 0 };
    GetButtonRects(rcBtn1, rcBtn2);

    int padLeft = DpiHelper::Scale(14, dpi);
    int textGap = DpiHelper::Scale(8, dpi);
    int textW = (std::max)(0L, rcBtn1.left - padLeft - textGap);

    // Text: Time | Size
    FontFamily fontFamily(L"Segoe UI");
    Font font(&fontFamily, DpiHelper::ScaleF(13.5f, dpi), FontStyleRegular, UnitPixel);
    SolidBrush textBrush(Color(255, 255, 255, 255));

    std::wstring timeStr = FormatDuration(m_durationMs);
    std::wstring sizeStr = FormatSize(m_fileSizeBytes);
    std::wstring fullText = timeStr + L"  |  " + sizeStr;

    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentNear);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);

    RectF textRect((REAL)padLeft, 0.0f, (REAL)textW, (REAL)h);
    g.DrawString(fullText.c_str(), -1, &font, textRect, &fmt, &textBrush);

    // Hover effect
    SolidBrush hoverBrush(Color(80, 255, 255, 255));

    // Btn 1: Pause/Resume
    RectF r1((REAL)rcBtn1.left, (REAL)rcBtn1.top,
             (REAL)(rcBtn1.right - rcBtn1.left), (REAL)(rcBtn1.bottom - rcBtn1.top));
    if (m_hoveredBtn == 0) g.FillRectangle(&hoverBrush, r1);

    if (m_isPaused) {
        // Play Icon (Resume)
        SolidBrush iconBrush(Color(255, 80, 220, 100));
        PointF pts[] = {
            PointF(r1.X + r1.Width * 0.34f, r1.Y + r1.Height * 0.25f),
            PointF(r1.X + r1.Width * 0.74f, r1.Y + r1.Height * 0.50f),
            PointF(r1.X + r1.Width * 0.34f, r1.Y + r1.Height * 0.75f)
        };
        g.FillPolygon(&iconBrush, pts, 3);
    } else {
        // Pause Icon
        SolidBrush iconBrush(Color(255, 255, 200, 40));
        float barW = r1.Width * 0.14f;
        float barH = r1.Height * 0.48f;
        float barY = r1.Y + (r1.Height - barH) * 0.5f;
        g.FillRectangle(&iconBrush, r1.X + r1.Width * 0.30f, barY, barW, barH);
        g.FillRectangle(&iconBrush, r1.X + r1.Width * 0.56f, barY, barW, barH);
    }

    // Btn 2: Stop
    RectF r2((REAL)rcBtn2.left, (REAL)rcBtn2.top,
             (REAL)(rcBtn2.right - rcBtn2.left), (REAL)(rcBtn2.bottom - rcBtn2.top));
    if (m_hoveredBtn == 1) g.FillRectangle(&hoverBrush, r2);

    SolidBrush stopBrush(Color(255, 240, 70, 70));
    float sqSize = r2.Width * 0.46f;
    g.FillRectangle(&stopBrush,
        r2.X + (r2.Width - sqSize) * 0.5f,
        r2.Y + (r2.Height - sqSize) * 0.5f,
        sqSize, sqSize);

    BitBlt(hdc, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
}

void RecordingToolbar::OnLButtonDown(int x, int y) {
    RECT r1 = { 0 }, r2 = { 0 };
    GetButtonRects(r1, r2);
    POINT pt = { x, y };

    if (!PtInRect(&r1, pt) && !PtInRect(&r2, pt)) {
        m_isDragging = true;
        m_lastMouse = pt;
        SetCapture(m_hwnd);
    }
}

void RecordingToolbar::OnLButtonUp(int x, int y) {
    if (m_isDragging) {
        m_isDragging = false;
        ReleaseCapture();
        return;
    }

    RECT r1 = { 0 }, r2 = { 0 };
    GetButtonRects(r1, r2);
    POINT pt = { x, y };

    if (PtInRect(&r1, pt)) {
        if (m_isPaused) {
            if (m_onResume) m_onResume();
            m_isPaused = false;
        } else {
            if (m_onPause) m_onPause();
            m_isPaused = true;
        }
        InvalidateRect(m_hwnd, NULL, FALSE);
    } else if (PtInRect(&r2, pt)) {
        if (m_onStop) m_onStop();
    }
}

void RecordingToolbar::OnMouseMove(int x, int y) {
    if (!m_tracking) {
        TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, m_hwnd, 0 };
        TrackMouseEvent(&tme);
        m_tracking = true;
    }

    if (m_isDragging) {
        POINT ptScr;
        GetCursorPos(&ptScr);
        SetWindowPos(m_hwnd, NULL, ptScr.x - m_lastMouse.x, ptScr.y - m_lastMouse.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }

    RECT r1 = { 0 }, r2 = { 0 };
    GetButtonRects(r1, r2);
    POINT pt = { x, y };

    int oldHover = m_hoveredBtn;
    m_hoveredBtn = -1;

    if (PtInRect(&r1, pt)) {
        m_hoveredBtn = 0;
    } else if (PtInRect(&r2, pt)) {
        m_hoveredBtn = 1;
    }

    if (oldHover != m_hoveredBtn) {
        InvalidateRect(m_hwnd, NULL, FALSE);
    }
}
