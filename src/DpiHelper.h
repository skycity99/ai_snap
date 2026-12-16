#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <algorithm>

namespace DpiHelper {

inline void EnablePerMonitorDpiAwareness() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        auto pSetCtx = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
            GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
        if (pSetCtx) {
            if (pSetCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
                return;
            }
            if (pSetCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE)) {
                return;
            }
        }
    }
    SetProcessDPIAware();
}

inline UINT GetSystemDefaultDpi() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        using GetDpiForSystemFn = UINT(WINAPI*)();
        auto pGetSys = reinterpret_cast<GetDpiForSystemFn>(
            GetProcAddress(hUser32, "GetDpiForSystem"));
        if (pGetSys) {
            UINT dpi = pGetSys();
            if (dpi > 0) return dpi;
        }
    }
    HDC hdc = GetDC(NULL);
    UINT dpi = 96;
    if (hdc) {
        int logY = GetDeviceCaps(hdc, LOGPIXELSY);
        if (logY > 0) dpi = static_cast<UINT>(logY);
        ReleaseDC(NULL, hdc);
    }
    return dpi;
}

inline UINT GetWindowDpi(HWND hwnd) {
    if (hwnd && IsWindow(hwnd)) {
        HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
        if (hUser32) {
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            auto pGetWin = reinterpret_cast<GetDpiForWindowFn>(
                GetProcAddress(hUser32, "GetDpiForWindow"));
            if (pGetWin) {
                UINT dpi = pGetWin(hwnd);
                if (dpi > 0) return dpi;
            }
        }
    }
    return GetSystemDefaultDpi();
}

inline UINT GetMonitorDpi(HMONITOR hMon) {
    if (hMon) {
        HMODULE hShcore = LoadLibraryW(L"Shcore.dll");
        if (hShcore) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            auto pGetMon = reinterpret_cast<GetDpiForMonitorFn>(
                GetProcAddress(hShcore, "GetDpiForMonitor"));
            if (pGetMon) {
                UINT dpiX = 96, dpiY = 96;
                // MDT_EFFECTIVE_DPI = 0
                if (SUCCEEDED(pGetMon(hMon, 0, &dpiX, &dpiY)) && dpiX > 0) {
                    FreeLibrary(hShcore);
                    return dpiX;
                }
            }
            FreeLibrary(hShcore);
        }
    }
    return GetSystemDefaultDpi();
}

inline UINT GetPointDpi(POINT pt) {
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    return GetMonitorDpi(hMon);
}

inline int Scale(int value, UINT dpi) {
    return MulDiv(value, static_cast<int>(dpi), 96);
}

inline float ScaleF(float value, UINT dpi) {
    return value * (static_cast<float>(dpi) / 96.0f);
}

inline HFONT CreateUiFont(UINT dpi, int pointSize = 9, int weight = FW_NORMAL) {
    return CreateFontW(
        -MulDiv(pointSize, static_cast<int>(dpi), 72),
        0, 0, 0,
        weight,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS,
        L"Segoe UI"
    );
}

inline void ApplyFontToChildren(HWND hwnd, HFONT hFont) {
    if (!hwnd || !hFont) return;
    EnumChildWindows(hwnd, [](HWND hChild, LPARAM lParam) -> BOOL {
        SendMessageW(hChild, WM_SETFONT, static_cast<WPARAM>(lParam), TRUE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(hFont));
}

inline void AdjustWindowSizeForClient(int clientW, int clientH, DWORD style, DWORD exStyle, UINT dpi, int& outW, int& outH) {
    RECT rc = { 0, 0, clientW, clientH };
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    bool adjusted = false;
    if (hUser32) {
        using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        auto pAdjDpi = reinterpret_cast<AdjustWindowRectExForDpiFn>(
            GetProcAddress(hUser32, "AdjustWindowRectExForDpi"));
        if (pAdjDpi && pAdjDpi(&rc, style, FALSE, exStyle, dpi)) {
            adjusted = true;
        }
    }
    if (!adjusted) {
        AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    }
    outW = rc.right - rc.left;
    outH = rc.bottom - rc.top;
}

inline void ClampToMonitorWorkArea(int& x, int& y, int w, int h, HMONITOR hMon) {
    if (!hMon) {
        RECT rc = { x, y, x + w, y + h };
        hMon = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfoW(hMon, &mi)) {
        if (w >= mi.rcWork.right - mi.rcWork.left) {
            x = mi.rcWork.left;
        } else {
            if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
            if (x < mi.rcWork.left) x = mi.rcWork.left;
        }
        if (h >= mi.rcWork.bottom - mi.rcWork.top) {
            y = mi.rcWork.top;
        } else {
            if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;
            if (y < mi.rcWork.top) y = mi.rcWork.top;
        }
    }
}

} // namespace DpiHelper
