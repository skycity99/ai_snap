#include "CountdownOverlay.h"
#include "DpiHelper.h"
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <string>

using namespace Gdiplus;

CountdownOverlay::CountdownOverlay(HINSTANCE hInstance)
    : m_hInstance(hInstance),
      m_hwnd(NULL),
      m_active(false),
      m_startTick(0),
      m_totalMs(0),
      m_dpi(96),
      m_width(164),
      m_height(164)
{
}

CountdownOverlay::~CountdownOverlay() {
    StopInternal();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = NULL;
    }
}

bool CountdownOverlay::Create() {
    WNDCLASS wc = { 0 };
    if (!GetClassInfo(m_hInstance, L"GravityCountdownOverlay", &wc)) {
        wc.lpfnWndProc = CountdownOverlay::WindowProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = L"GravityCountdownOverlay";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClass(&wc);
    }

    m_hwnd = CreateWindowEx(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        L"GravityCountdownOverlay", L"Countdown",
        WS_POPUP,
        0, 0, m_width, m_height,
        NULL, NULL, m_hInstance, this
    );

    if (!m_hwnd) return false;

    // Exclude HUD from screen captures (WDA_EXCLUDEFROMCAPTURE = 0x00000011)
    SetWindowDisplayAffinity(m_hwnd, 0x00000011);
    return true;
}

void CountdownOverlay::StopInternal() {
    if (m_hwnd) {
        KillTimer(m_hwnd, ID_TIMER_TICK);
        UnregisterHotKey(m_hwnd, ID_HOTKEY_ESC);
        ShowWindow(m_hwnd, SW_HIDE);
    }
    m_active = false;
}

void CountdownOverlay::Start(int seconds,
                             const std::wstring& modeLabel,
                             HMONITOR hMon,
                             std::function<void()> onFinished,
                             std::function<void()> onCancelled) {
    if (!m_hwnd) return;

    // Clean up any previous countdown
    StopInternal();

    if (!hMon) {
        POINT pt = { 0, 0 };
        GetCursorPos(&pt);
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    }

    m_dpi = DpiHelper::GetMonitorDpi(hMon);
    m_width = DpiHelper::Scale(164, m_dpi);
    m_height = DpiHelper::Scale(164, m_dpi);
    m_modeLabel = modeLabel;
    m_onFinished = std::move(onFinished);
    m_onCancelled = std::move(onCancelled);

    int x = 0, y = 0;
    MONITORINFO mi = { sizeof(mi) };
    int margin = DpiHelper::Scale(24, m_dpi);
    if (GetMonitorInfo(hMon, &mi)) {
        x = mi.rcWork.right - m_width - margin;
        y = mi.rcWork.bottom - m_height - margin;
    } else {
        x = GetSystemMetrics(SM_CXSCREEN) - m_width - margin;
        y = GetSystemMetrics(SM_CYSCREEN) - m_height - margin;
    }
    DpiHelper::ClampToMonitorWorkArea(x, y, m_width, m_height, hMon);

    m_totalMs = static_cast<ULONGLONG>((std::max)(1, seconds)) * 1000ULL;
    m_startTick = GetTickCount64();
    m_active = true;

    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, m_width, m_height, SWP_NOACTIVATE);
    RegisterHotKey(m_hwnd, ID_HOTKEY_ESC, 0, VK_ESCAPE);

    Render();
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    SetTimer(m_hwnd, ID_TIMER_TICK, 33, NULL);
}

void CountdownOverlay::Cancel() {
    if (!m_active) return;
    StopInternal();
    auto cb = std::move(m_onCancelled);
    m_onFinished = nullptr;
    m_onCancelled = nullptr;
    if (cb) cb();
}

void CountdownOverlay::OnTimer() {
    if (!m_active) return;
    ULONGLONG elapsed = GetTickCount64() - m_startTick;
    if (elapsed >= m_totalMs) {
        StopInternal();
        auto cb = std::move(m_onFinished);
        m_onFinished = nullptr;
        m_onCancelled = nullptr;
        if (cb) cb();
        return;
    }
    Render();
}

void CountdownOverlay::Render() {
    if (!m_hwnd || m_width <= 0 || m_height <= 0) return;

    ULONGLONG elapsed = GetTickCount64() - m_startTick;
    ULONGLONG remainingMs = (elapsed < m_totalMs) ? (m_totalMs - elapsed) : 0;
    float fraction = (m_totalMs > 0)
        ? (static_cast<float>(remainingMs) / static_cast<float>(m_totalMs))
        : 0.0f;
    fraction = (std::max)(0.0f, (std::min)(1.0f, fraction));
    int displaySec = (remainingMs > 0) ? static_cast<int>((remainingMs + 999) / 1000) : 0;

    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = m_width;
    bmi.bmiHeader.biHeight = -m_height; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pBits = nullptr;
    HBITMAP hbm = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &pBits, NULL, 0);
    if (!hbm) {
        DeleteDC(hdcMem);
        ReleaseDC(NULL, hdcScreen);
        return;
    }

    HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbm);

    {
        Graphics g(hdcMem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.Clear(Color(0, 0, 0, 0));

        float s = DpiHelper::ScaleF(1.0f, m_dpi);
        float pad = 6.0f * s;
        RectF circleRect(pad, pad, (REAL)m_width - pad * 2.0f, (REAL)m_height - pad * 2.0f);

        // Soft outer shadow
        RectF shadowRect = circleRect;
        shadowRect.Inflate(2.0f * s, 2.0f * s);
        SolidBrush shadowBrush(Color(55, 0, 0, 0));
        g.FillEllipse(&shadowBrush, shadowRect);

        // Dark translucent circular HUD backdrop
        SolidBrush bgBrush(Color(225, 22, 24, 30));
        g.FillEllipse(&bgBrush, circleRect);

        // Subtle outer border
        Pen outerBorder(Color(65, 255, 255, 255), 1.2f * s);
        g.DrawEllipse(&outerBorder, circleRect);

        // Progress ring track & active arc
        float ringInset = 11.0f * s;
        RectF ringRect = circleRect;
        ringRect.Inflate(-ringInset, -ringInset);

        float strokeW = 6.0f * s;
        Pen trackPen(Color(48, 255, 255, 255), strokeW);
        g.DrawEllipse(&trackPen, ringRect);

        if (fraction > 0.002f) {
            Pen arcPen(Color(255, 64, 172, 255), strokeW);
            arcPen.SetStartCap(LineCapRound);
            arcPen.SetEndCap(LineCapRound);
            g.DrawArc(&arcPen, ringRect, -90.0f, 360.0f * fraction);
        }

        // Large countdown digit
        FontFamily fontFamily(L"Segoe UI");
        StringFormat fmt;
        fmt.SetAlignment(StringAlignmentCenter);
        fmt.SetLineAlignment(StringAlignmentCenter);

        std::wstring numStr = std::to_wstring(displaySec);
        Font numFont(&fontFamily, 50.0f * s, FontStyleBold, UnitPixel);
        SolidBrush numBrush(Color(255, 255, 255, 255));
        RectF numRect(circleRect.X, circleRect.Y + circleRect.Height * 0.16f,
                      circleRect.Width, circleRect.Height * 0.44f);
        g.DrawString(numStr.c_str(), -1, &numFont, numRect, &fmt, &numBrush);

        // Mode label
        if (!m_modeLabel.empty()) {
            Font modeFont(&fontFamily, 12.5f * s, FontStyleBold, UnitPixel);
            SolidBrush modeBrush(Color(235, 215, 225, 240));
            RectF modeRect(circleRect.X, circleRect.Y + circleRect.Height * 0.60f,
                           circleRect.Width, circleRect.Height * 0.16f);
            g.DrawString(m_modeLabel.c_str(), -1, &modeFont, modeRect, &fmt, &modeBrush);
        }

        // ESC cancel hint
        Font hintFont(&fontFamily, 10.5f * s, FontStyleRegular, UnitPixel);
        SolidBrush hintBrush(Color(175, 180, 188, 200));
        RectF hintRect(circleRect.X, circleRect.Y + circleRect.Height * 0.74f,
                       circleRect.Width, circleRect.Height * 0.13f);
        g.DrawString(L"ESC 取消", -1, &hintFont, hintRect, &fmt, &hintBrush);
    }

    RECT rcWin = { 0 };
    GetWindowRect(m_hwnd, &rcWin);
    POINT ptDst = { rcWin.left, rcWin.top };
    SIZE sz = { m_width, m_height };
    POINT ptSrc = { 0, 0 };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

    UpdateLayeredWindow(m_hwnd, hdcScreen, &ptDst, &sz, hdcMem, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
}

LRESULT CALLBACK CountdownOverlay::WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    CountdownOverlay* pThis = NULL;
    if (uMsg == WM_NCCREATE) {
        CREATESTRUCT* pCreate = (CREATESTRUCT*)lp;
        pThis = (CountdownOverlay*)pCreate->lpCreateParams;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
    } else {
        pThis = (CountdownOverlay*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
    }

    if (pThis) {
        switch (uMsg) {
        case WM_TIMER:
            if (wp == ID_TIMER_TICK) {
                pThis->OnTimer();
                return 0;
            }
            break;
        case WM_HOTKEY:
            if (wp == ID_HOTKEY_ESC) {
                pThis->Cancel();
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        }
    }
    return DefWindowProc(hwnd, uMsg, wp, lp);
}
