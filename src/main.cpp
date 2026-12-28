#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h> // Tooltips
#include <gdiplus.h>
#include <iostream>
#include <vector>
#include <algorithm>

#pragma comment (lib, "Gdiplus.lib")
#pragma comment (lib, "User32.lib")
#pragma comment (lib, "Gdi32.lib")
#pragma comment (lib, "Comdlg32.lib")
#pragma comment (lib, "Shell32.lib")
#pragma comment (lib, "Comctl32.lib") // CommCtrl

using namespace Gdiplus;

#include "Shape.h"
#include "TextDialog.h"
#include "DelayDialog.h"
#include "PromptDialog.h"
#include "ScreenRecorder.h"
#include "RecordingToolbar.h"
#include "RecordingConfigDialog.h"
#include "CountdownOverlay.h"
#include "PinnedWindow.h"
#include "DpiHelper.h"
#include "resource.h"

ScreenRecorder g_recorder;
RecordingToolbar* g_pRecToolbar = nullptr;
CountdownOverlay* g_pCountdown = nullptr;
std::vector<Gdiplus::Image*> g_toolbarIcons;
Gdiplus::Image* g_miniDockIcon = nullptr;
bool g_smallToolbarMode = true;
bool g_autoDockTop = true;
bool g_isTopDocked = false;
bool g_isCollapsedToIcon = false;

// --- GDI+ Rounded Rectangle Helpers ---

static void AddRoundedRectPath(GraphicsPath& path, const RectF& rect, REAL radius) {
    if (radius <= 0.5f) {
        path.AddRectangle(rect);
        return;
    }
    REAL maxR = (std::min)(rect.Width, rect.Height) * 0.5f;
    REAL r = (std::min)(radius, maxR);
    REAL d = r * 2.0f;
    path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

static void FillRoundedRect(Graphics& g, const Brush* brush, const RectF& rect, REAL radius) {
    GraphicsPath path;
    AddRoundedRectPath(path, rect, radius);
    g.FillPath(brush, &path);
}

static void DrawRoundedRect(Graphics& g, const Pen* pen, const RectF& rect, REAL radius) {
    GraphicsPath path;
    AddRoundedRectPath(path, rect, radius);
    g.DrawPath(pen, &path);
}

// --- OverlayWindow Declaration ---

class OverlayWindow {
public:
    OverlayWindow(HINSTANCE hInstance);
    ~OverlayWindow();

    bool Create();
    void Show();
    void Hide();
    bool IsVisible() const { return m_hwnd && IsWindowVisible(m_hwnd); }
    
    void SetMainWindow(HWND hwnd) { m_hMainWindow = hwnd; }
    void StartFullscreen();
    void StartRecordingSelection();
    void StartRecordingFullscreenSelection();
    void UpdateOverlayForRecording(bool enable, const RECT& region);
    
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);

private:
    void OnPaint(HDC hdc);
    void OnMouseMove(int x, int y);
    void OnMouseDown(int x, int y);
    void OnMouseUp(int x, int y);
    void OnKeyDown(UINT vkCode);
    
    void CaptureScreen();
    void RefreshVirtualScreenBounds();
    UINT GetSelectionMonitorDpi() const;
    RECT GetSmartToolbarRect();
    RectF GetToolbarButtonRect(int index, const RECT& tbRect, UINT monDpi) const;
    int HitTestToolbarButton(int x, int y, const RECT& tbRect, UINT monDpi) const;
    POINT GetDominantMonitorCenter();
    HBITMAP CaptureAnnotatedBitmap(int selLeft, int selTop, int w, int h) const;

private:
    HINSTANCE m_hInstance;
    HWND m_hwnd;
    Gdiplus::Bitmap* m_screenBitmap;
    
    RECT m_selectionRect;
    bool m_isSelecting;
    bool m_selectionFinished;
    
    // Annotation State
    ToolType m_currentTool;
    std::vector<Shape*> m_shapes;
    std::vector<Shape*> m_redoShapes;
    Shape* m_currentShape; // The shape currently being drawn

    // Drawing Properties
    Color m_currentColor;
    float m_currentWidth;
    DashStyle m_currentStyle;
    COLORREF m_customColors[16]; // For ChooseColor dialog

    // Optimization: Cached Background (Screen + Dim) & Persistent Back Buffer
    HBITMAP m_hbmCachedBackground;
    HBITMAP m_hbmBackBuffer;
    int m_backBufferW;
    int m_backBufferH;

    // UI State
    int m_hoveredButtonIndex;
    
    // Dragging Logic
    Shape* m_draggingShape;
    Point m_lastMousePos;

    int m_virtualScreenX;
    int m_virtualScreenY;
    int m_virtualScreenWidth;
    int m_virtualScreenHeight;
    
    HWND m_hMainWindow;
    enum Mode {
        MODE_NONE,
        MODE_SCREENSHOT_REGION,
        MODE_SCREENSHOT_FULLSCREEN,
        MODE_RECORD_REGION,
        MODE_RECORD_FULLSCREEN,
        MODE_RECORDING_ACTIVE // New Mode for Dimmer
    };
    Mode m_mode;
};

// --- Global Variables ---
#include <fstream>

static void OverlayLog(const std::string& msg) {
    static int s_enabled = -1;
    if (s_enabled == -1) {
        wchar_t buf[8] = { 0 };
        DWORD len = GetEnvironmentVariableW(L"GRAVITY_DEBUG_LOG", buf, _countof(buf));
        s_enabled = (len == 1 && buf[0] == L'1') ? 1 : 0;
    }
    if (s_enabled != 1) return;

    std::ofstream os("overlay_debug.txt", std::ios::app);
    os << msg << std::endl;
}

// Global Variables:
ULONG_PTR gdiplusToken;
OverlayWindow* g_pOverlay = nullptr;

// Tray Icon
#define WM_TRAYICON (WM_USER + 1)
#define ID_TRAY_ICON 1
#define ID_CTX_SHOW 1001
#define ID_CTX_ABOUT 1002
#define ID_CTX_EXIT 1003
#define ID_CTX_PIN_SHOW 1004
#define ID_CTX_PIN_HIDE 1005
#define ID_CTX_PIN_UNCLICK 1006
#define ID_CTX_PIN_CLOSE_ALL 1007
#define ID_CTX_SMALL_ICONS 1008
#define ID_CTX_AUTO_DOCK_TOP 1009
#define IDT_TOOLBAR_COLLAPSE 3001

NOTIFYICONDATA nid = {};

// --- Helper Functions ---
int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT  num = 0;          // number of image encoders
    UINT  size = 0;         // size of the image encoder array in bytes

    GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;  // Failure

    ImageCodecInfo* pImageCodecInfo = (ImageCodecInfo*)(malloc(size));
    if (pImageCodecInfo == NULL) return -1;  // Failure

    GetImageEncoders(num, size, pImageCodecInfo);

    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            free(pImageCodecInfo);
            return j;  // Success
        }
    }

    free(pImageCodecInfo);
    return -1;  // Failure
}

// Hook to center the dialog
static POINT g_saveDlgCenter = { 0, 0 };

UINT_PTR CALLBACK SaveFileHookProc(HWND hdlg, UINT uiMsg, WPARAM wParam, LPARAM lParam) {
    if (uiMsg == WM_INITDIALOG) {
        // hdlg is the child dialog. The parent is the actual "Save As" window.
        HWND hParent = GetParent(hdlg);
        if (hParent) {
            RECT rc;
            GetWindowRect(hParent, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            
            // If we have a valid center point
            if (g_saveDlgCenter.x != 0 || g_saveDlgCenter.y != 0) {
                 int x = g_saveDlgCenter.x - w / 2;
                 int y = g_saveDlgCenter.y - h / 2;
                 
                 // SMART POSITIONING LOGIC
                 // 1. Determine intended rect
                 RECT targetRc = { x, y, x + w, y + h };
                 
                 // 2. Find Best Monitor (Nearest to the intended rect)
                 HMONITOR hMon = MonitorFromRect(&targetRc, MONITOR_DEFAULTTONEAREST);
                 
                 // 3. Get Monitor Work Area
                 MONITORINFO mi = { sizeof(mi) };
                 if (GetMonitorInfo(hMon, &mi)) {
                     // 4. Clamp to Work Area
                     if (targetRc.right > mi.rcWork.right) {
                         x = mi.rcWork.right - w;
                     }
                     if (targetRc.left < mi.rcWork.left) {
                         x = mi.rcWork.left;
                     }
                     if (targetRc.bottom > mi.rcWork.bottom) {
                         y = mi.rcWork.bottom - h;
                     }
                     if (targetRc.top < mi.rcWork.top) {
                         y = mi.rcWork.top;
                     }
                 }
                 
                 SetWindowPos(hParent, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
        }
    }
    return 0;
}

bool SaveFileDialog(HWND hwnd, std::wstring& path, int centerX = 0, int centerY = 0) {
    OPENFILENAME ofn;
    wchar_t szFile[260] = { 0 };

    g_saveDlgCenter.x = centerX;
    g_saveDlgCenter.y = centerY;

    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = L"JPEG Image (*.jpg)\0*.jpg\0PNG Image (*.png)\0*.png\0Bitmap Image (*.bmp)\0*.bmp\0All Files (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_ENABLEHOOK | OFN_EXPLORER;
    ofn.lpfnHook = SaveFileHookProc;
    ofn.lpstrDefExt = L"jpg"; 

    if (GetSaveFileName(&ofn) == TRUE) {
        path = ofn.lpstrFile;
        return true;
    }
    return false;
}

// --- OverlayWindow Implementation ---

OverlayWindow::OverlayWindow(HINSTANCE hInstance) 
    : m_hInstance(hInstance), m_hwnd(NULL), m_screenBitmap(NULL),
      m_isSelecting(false), m_selectionFinished(false),
      m_currentTool(TOOL_NONE), m_currentShape(NULL),
      m_currentColor(Color(255, 255, 0, 0)), // Default Red
      m_currentWidth(3.0f),
      m_currentStyle(DashStyleSolid),
      m_hbmCachedBackground(NULL),
      m_hbmBackBuffer(NULL),
      m_backBufferW(0),
      m_backBufferH(0),
      m_hoveredButtonIndex(-1),
      m_draggingShape(NULL),
      m_lastMousePos(0, 0),
      m_hMainWindow(NULL),
      m_mode(MODE_NONE)
{
    m_selectionRect = { 0, 0, 0, 0 };
    m_virtualScreenX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    m_virtualScreenY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    m_virtualScreenWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    m_virtualScreenHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    
    // Initialize Custom Colors (10 Presets roughly matching standard palette)
    m_customColors[0] = RGB(255, 0, 0);       // Red
    m_customColors[1] = RGB(255, 128, 0);     // Orange
    m_customColors[2] = RGB(255, 255, 0);     // Yellow
    m_customColors[3] = RGB(0, 255, 0);       // Green
    m_customColors[4] = RGB(0, 255, 255);     // Cyan
    m_customColors[5] = RGB(0, 0, 255);       // Blue
    m_customColors[6] = RGB(128, 0, 255);     // Purple
    m_customColors[7] = RGB(255, 0, 128);     // Pink
    m_customColors[8] = RGB(0, 0, 0);         // Black
    m_customColors[9] = RGB(255, 255, 255);   // White
    
    // Fill rest with white
    for(int i=10; i<16; i++) m_customColors[i] = RGB(255, 255, 255);
}

OverlayWindow::~OverlayWindow() {
    if (m_screenBitmap) delete m_screenBitmap;
    if (m_hbmCachedBackground) DeleteObject(m_hbmCachedBackground);
    if (m_hbmBackBuffer) DeleteObject(m_hbmBackBuffer);
    for (auto* s : m_shapes) delete s;
    m_shapes.clear();
    for (auto* s : m_redoShapes) delete s;
    m_redoShapes.clear();
    if (m_currentShape) delete m_currentShape;
}

bool OverlayWindow::Create() {
    WNDCLASS wc = { };
    wc.lpfnWndProc = OverlayWindow::WindowProc;
    wc.hInstance = m_hInstance;
    wc.lpszClassName = L"GravityOverlayWindow";
    wc.hCursor = LoadCursor(NULL, IDC_CROSS);
    RegisterClass(&wc);
    
    m_hwnd = CreateWindowEx(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"GravityOverlayWindow", L"Overlay", WS_POPUP, 
        m_virtualScreenX, m_virtualScreenY, m_virtualScreenWidth, m_virtualScreenHeight,
        NULL, NULL, m_hInstance, this
    );
    return (m_hwnd != NULL);
}

void OverlayWindow::RefreshVirtualScreenBounds() {
    m_virtualScreenX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    m_virtualScreenY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    m_virtualScreenWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    m_virtualScreenHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (m_hwnd) {
        SetWindowPos(m_hwnd, HWND_TOPMOST,
            m_virtualScreenX, m_virtualScreenY,
            m_virtualScreenWidth, m_virtualScreenHeight,
            SWP_NOACTIVATE);
    }
}

void OverlayWindow::Show() {
    RefreshVirtualScreenBounds();

    // Reset state BEFORE showing to prevent ghosting of previous selection
    UpdateOverlayForRecording(false, {0,0,0,0});
    m_isSelecting = false;
    m_selectionFinished = false;
    m_selectionRect = { 0, 0, 0, 0 };
    m_currentTool = TOOL_NONE;
    m_mode = MODE_SCREENSHOT_REGION; 
    
    if (m_currentShape) { delete m_currentShape; m_currentShape = NULL; }
    for (auto* s : m_shapes) delete s;
    m_shapes.clear();
    for (auto* s : m_redoShapes) delete s;
    m_redoShapes.clear();
    
    if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
    if (m_hbmBackBuffer) {
        DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = NULL;
        m_backBufferW = 0;
        m_backBufferH = 0;
    }

    CaptureScreen();
    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);
    SetForegroundWindow(m_hwnd);
    SetFocus(m_hwnd);

    InvalidateRect(m_hwnd, NULL, FALSE);
}

void OverlayWindow::Hide() {
    UpdateOverlayForRecording(false, {0,0,0,0}); // Ensure reset
    ShowWindow(m_hwnd, SW_HIDE);
    if (m_screenBitmap) {
        delete m_screenBitmap;
        m_screenBitmap = NULL;
    }
    if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
    if (m_hbmBackBuffer) {
        DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = NULL;
        m_backBufferW = 0;
        m_backBufferH = 0;
    }
    
    // Clear Shapes to prevent ghosting on next show
    for (auto* s : m_shapes) delete s;
    m_shapes.clear();
    for (auto* s : m_redoShapes) delete s;
    m_redoShapes.clear();
    if (m_currentShape) { delete m_currentShape; m_currentShape = NULL; }

    if (m_hMainWindow) {
        ShowWindow(m_hMainWindow, SW_SHOW);
    }
}

void OverlayWindow::StartFullscreen() {
    Show();
    if (m_hMainWindow) ShowWindow(m_hMainWindow, SW_HIDE); // Ensure hidden
    
    m_mode = MODE_SCREENSHOT_FULLSCREEN;
    m_isSelecting = true;
    m_selectionFinished = false;
    m_selectionFinished = false;

    // Initial Selection: Center Screen
    POINT pt;
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfo(hMon, &mi)) {
        m_selectionRect.left = mi.rcMonitor.left - m_virtualScreenX;
        m_selectionRect.top = mi.rcMonitor.top - m_virtualScreenY;
        m_selectionRect.right = mi.rcMonitor.right - m_virtualScreenX;
        m_selectionRect.bottom = mi.rcMonitor.bottom - m_virtualScreenY;
    }

    InvalidateRect(m_hwnd, NULL, FALSE);
}

void OverlayWindow::StartRecordingSelection() {
    Show();
    if (m_hMainWindow) ShowWindow(m_hMainWindow, SW_HIDE);
    
    m_mode = MODE_RECORD_REGION;
    m_isSelecting = false; // Fix: Don't start selecting until Mouse Down
    m_selectionFinished = false;
    // Don't auto-select. Let user drag.
}

void OverlayWindow::StartRecordingFullscreenSelection() {
    Show();
    if (m_hMainWindow) ShowWindow(m_hMainWindow, SW_HIDE);
    
    OverlayLog("StartRecordingFullscreenSelection Called");
    m_mode = MODE_RECORD_FULLSCREEN;
    m_isSelecting = true;
    m_selectionFinished = false;
    
    // Initial Selection: Center Screen
    POINT pt;
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfo(hMon, &mi)) {
        m_selectionRect.left = mi.rcMonitor.left - m_virtualScreenX;
        m_selectionRect.top = mi.rcMonitor.top - m_virtualScreenY;
        m_selectionRect.right = mi.rcMonitor.right - m_virtualScreenX;
        m_selectionRect.bottom = mi.rcMonitor.bottom - m_virtualScreenY;
    }
    InvalidateRect(m_hwnd, NULL, FALSE);
}

void OverlayWindow::UpdateOverlayForRecording(bool enable, const RECT& region) {
    if (enable) {
        // 1. Exclude from Capture
        SetWindowDisplayAffinity(m_hwnd, WDA_EXCLUDEFROMCAPTURE);

        // 2. Set to Layered + Transparent (Click-Through)
        SetWindowLong(m_hwnd, GWL_EXSTYLE, GetWindowLong(m_hwnd, GWL_EXSTYLE) | WS_EX_LAYERED | WS_EX_TRANSPARENT);
        
        // 3. Set Alpha (Semi-transparent black)
        // 100 roughly 40% opacity. 0 = Transparent, 255 = Opaque
        SetLayeredWindowAttributes(m_hwnd, 0, 100, LWA_ALPHA);

        // 4. Create Region (Full Screen XOR Recording Rect)
        // This makes the "Recording Hole" truly transparent (no window there)
        HRGN hRgnFull = CreateRectRgn(0, 0, m_virtualScreenWidth, m_virtualScreenHeight);
        
        // Adjust region to Client Coordinates (relative to virtual screen top-left)
        // The 'region' passed in is Screen Coordinates?
        // Let's assume input 'region' is SCREEN coordinates.
        int rX = region.left - m_virtualScreenX;
        int rY = region.top - m_virtualScreenY;
        int rW = region.right - region.left;
        int rH = region.bottom - region.top;
        
        HRGN hRgnHole = CreateRectRgn(rX, rY, rX + rW, rY + rH);
        
        // Combine: Full MINUS Hole
        CombineRgn(hRgnFull, hRgnFull, hRgnHole, RGN_DIFF);
        
        SetWindowRgn(m_hwnd, hRgnFull, TRUE);
        
        DeleteObject(hRgnHole);
        // Note: SetWindowRgn takes ownership of hRgnFull, so don't delete it.
        
        m_mode = MODE_RECORDING_ACTIVE;
        InvalidateRect(m_hwnd, NULL, FALSE);
    } else {
        // RESET
        SetWindowRgn(m_hwnd, NULL, TRUE);
        SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA); // Opaque
        SetWindowLong(m_hwnd, GWL_EXSTYLE, GetWindowLong(m_hwnd, GWL_EXSTYLE) & ~(WS_EX_LAYERED | WS_EX_TRANSPARENT)); // Remove Layered/Transparent
        SetWindowDisplayAffinity(m_hwnd, WDA_NONE);
        
        // Don't change mode here, caller does.
    }
}

void OverlayWindow::CaptureScreen() {
    if (m_screenBitmap) delete m_screenBitmap;

    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbmScreen = CreateCompatibleBitmap(hdcScreen, m_virtualScreenWidth, m_virtualScreenHeight);

    SelectObject(hdcMem, (HGDIOBJ)hbmScreen);
    
    BitBlt(hdcMem, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight, 
           hdcScreen, m_virtualScreenX, m_virtualScreenY, SRCCOPY);

    m_screenBitmap = Gdiplus::Bitmap::FromHBITMAP(hbmScreen, NULL);

    DeleteObject((HGDIOBJ)hbmScreen);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
}



UINT OverlayWindow::GetSelectionMonitorDpi() const {
    int selLeft = (std::min)(m_selectionRect.left, m_selectionRect.right) + m_virtualScreenX;
    int selTop = (std::min)(m_selectionRect.top, m_selectionRect.bottom) + m_virtualScreenY;
    int selRight = (std::max)(m_selectionRect.left, m_selectionRect.right) + m_virtualScreenX;
    int selBottom = (std::max)(m_selectionRect.top, m_selectionRect.bottom) + m_virtualScreenY;

    HMONITOR hMon = NULL;
    if (selRight > selLeft && selBottom > selTop) {
        RECT rcSel = { selLeft, selTop, selRight, selBottom };
        hMon = MonitorFromRect(&rcSel, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT pt = { 0, 0 };
        GetCursorPos(&pt);
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    }
    return DpiHelper::GetMonitorDpi(hMon);
}

RectF OverlayWindow::GetToolbarButtonRect(int index, const RECT& tbRect, UINT monDpi) const {
    int padX = DpiHelper::Scale(6, monDpi);
    int padY = DpiHelper::Scale(5, monDpi);
    int btnW = DpiHelper::Scale(38, monDpi);
    int btnH = DpiHelper::Scale(34, monDpi);
    int divW = DpiHelper::Scale(9, monDpi);

    int groupsBefore = 0;
    if (index > 4) groupsBefore++; // After Arrow
    if (index > 7) groupsBefore++; // After Style
    if (index > 9) groupsBefore++; // After Redo

    float x = (REAL)(tbRect.left + padX + index * btnW + groupsBefore * divW);
    float y = (REAL)(tbRect.top + padY);
    return RectF(x, y, (REAL)btnW, (REAL)btnH);
}

int OverlayWindow::HitTestToolbarButton(int x, int y, const RECT& tbRect, UINT monDpi) const {
    for (int i = 0; i < 14; ++i) {
        RectF r = GetToolbarButtonRect(i, tbRect, monDpi);
        if ((REAL)x >= r.X && (REAL)x < r.X + r.Width &&
            (REAL)y >= r.Y && (REAL)y < r.Y + r.Height) {
            return i;
        }
    }
    return -1;
}

RECT OverlayWindow::GetSmartToolbarRect() {
    UINT monDpi = GetSelectionMonitorDpi();
    int btnCount = 14;
    int padX = DpiHelper::Scale(6, monDpi);
    int padY = DpiHelper::Scale(5, monDpi);
    int btnW = DpiHelper::Scale(38, monDpi);
    int btnH = DpiHelper::Scale(34, monDpi);
    int divW = DpiHelper::Scale(9, monDpi);
    int tbW = padX * 2 + btnCount * btnW + 3 * divW;
    int tbH = padY * 2 + btnH;
    int gap = DpiHelper::Scale(10, monDpi);

    // Selection in Screen Coordinates
    int selLeft = (std::min)(m_selectionRect.left, m_selectionRect.right) + m_virtualScreenX;
    int selTop = (std::min)(m_selectionRect.top, m_selectionRect.bottom) + m_virtualScreenY;
    int selRight = (std::max)(m_selectionRect.left, m_selectionRect.right) + m_virtualScreenX;
    int selBottom = (std::max)(m_selectionRect.top, m_selectionRect.bottom) + m_virtualScreenY;
    
    RECT rcSel = { selLeft, selTop, selRight, selBottom };

    // Use MONITOR_DEFAULTTONEAREST to find the monitor with largest intersection
    HMONITOR hMon = MonitorFromRect(&rcSel, MONITOR_DEFAULTTONEAREST);
    
    MONITORINFO mi = { sizeof(mi) };
    RECT rcWork = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    
    if (GetMonitorInfo(hMon, &mi)) {
        rcWork = mi.rcWork;
    }

    // Default Position: Bottom Right of selection
    int tbScreenX = selRight - tbW;
    int tbScreenY = selBottom + gap;

    // 1. Vertical Logic: Check if it fits below
    if (tbScreenY + tbH > rcWork.bottom) {
        // Fits above?
        tbScreenY = selTop - tbH - gap;
        if (tbScreenY < rcWork.top) {
            // Force Inside (Bottom Align)
            tbScreenY = rcWork.bottom - tbH;
        }
    } else if (tbScreenY < rcWork.top) {
         tbScreenY = rcWork.top;
    }

    // 2. Horizontal Logic: Clamp to Monitor Work Area
    if (tbScreenX + tbW > rcWork.right) {
        tbScreenX = rcWork.right - tbW;
    }
    if (tbScreenX < rcWork.left) {
        tbScreenX = rcWork.left;
    }

    // Convert back to Client Coordinates (Relative to Virtual Screen TopLeft)
    return { tbScreenX - m_virtualScreenX, tbScreenY - m_virtualScreenY, 
             tbScreenX - m_virtualScreenX + tbW, tbScreenY - m_virtualScreenY + tbH };
}

HBITMAP OverlayWindow::CaptureAnnotatedBitmap(int selLeft, int selTop, int w, int h) const {
    if (w <= 0 || h <= 0) return NULL;
    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbmClip = CreateCompatibleBitmap(hdcScreen, w, h);
    if (hbmClip) {
        HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbmClip);
        {
            Graphics g(hdcMem);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            if (m_screenBitmap) {
                g.DrawImage(m_screenBitmap, 0, 0, selLeft, selTop, w, h, UnitPixel);
            }
            g.TranslateTransform((REAL)-selLeft, (REAL)-selTop);
            for (const auto* shape : m_shapes) {
                const_cast<Shape*>(shape)->Draw(g);
            }
        }
        SelectObject(hdcMem, hbmOld);
    }
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
    return hbmClip;
}

POINT OverlayWindow::GetDominantMonitorCenter() {
    // 1. Get Selection in Screen Coords
    RECT screenSel;
    screenSel.left = (std::min)(m_selectionRect.left, m_selectionRect.right) + m_virtualScreenX;
    screenSel.top = (std::min)(m_selectionRect.top, m_selectionRect.bottom) + m_virtualScreenY;
    screenSel.right = (std::max)(m_selectionRect.left, m_selectionRect.right) + m_virtualScreenX;
    screenSel.bottom = (std::max)(m_selectionRect.top, m_selectionRect.bottom) + m_virtualScreenY;

    // 2. Find Dominant Monitor
    HMONITOR hMon = MonitorFromRect(&screenSel, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfo(hMon, &mi)) {
        // 3. Return Center of Work Area
        return { (mi.rcWork.left + mi.rcWork.right) / 2, (mi.rcWork.top + mi.rcWork.bottom) / 2 };
    }
    
    // Fallback: Center of selection
    return { (screenSel.left + screenSel.right) / 2, (screenSel.top + screenSel.bottom) / 2 };
}

LRESULT CALLBACK OverlayWindow::WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    OverlayWindow* pThis = NULL;
    if (uMsg == WM_NCCREATE) {
        CREATESTRUCT* pCreate = (CREATESTRUCT*)lp;
        pThis = (OverlayWindow*)pCreate->lpCreateParams;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
    } else {
        pThis = (OverlayWindow*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
    }

    if (pThis) {
        switch (uMsg) {
        case WM_PAINT:
            {
                PAINTSTRUCT ps;
                HDC hdc = BeginPaint(hwnd, &ps);
                pThis->OnPaint(hdc);
                EndPaint(hwnd, &ps);
            }
            return 0;
        case WM_MOUSEMOVE:
            pThis->OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONDOWN:
            pThis->OnMouseDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_LBUTTONUP:
            pThis->OnMouseUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_KEYDOWN:
            pThis->OnKeyDown((UINT)wp);
            return 0;
        case WM_ERASEBKGND:
             return 1;
        }
    }
    return DefWindowProc(hwnd, uMsg, wp, lp);
}

void OverlayWindow::OnPaint(HDC hdc) {
    if (m_virtualScreenWidth <= 0 || m_virtualScreenHeight <= 0) return;

    // Persistent Double Buffering
    HDC hdcMem = CreateCompatibleDC(hdc);
    if (!m_hbmBackBuffer || m_backBufferW != m_virtualScreenWidth || m_backBufferH != m_virtualScreenHeight) {
        if (m_hbmBackBuffer) DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = CreateCompatibleBitmap(hdc, m_virtualScreenWidth, m_virtualScreenHeight);
        m_backBufferW = m_virtualScreenWidth;
        m_backBufferH = m_virtualScreenHeight;
    }
    HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, m_hbmBackBuffer);

    UINT monDpi = GetSelectionMonitorDpi();

    if (m_mode == MODE_RECORDING_ACTIVE) {
        // DIMMER MODE
        Graphics graphics(hdcMem);
        SolidBrush blackBrush(Color(255, 0, 0, 0));
        graphics.FillRectangle(&blackBrush, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight);

        int x = (std::min)(m_selectionRect.left, m_selectionRect.right);
        int y = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
        int w = abs(m_selectionRect.right - m_selectionRect.left);
        int h = abs(m_selectionRect.bottom - m_selectionRect.top);

        int off = DpiHelper::Scale(2, monDpi);
        Pen whitePen(Color(255, 255, 255, 255), DpiHelper::ScaleF(4.0f, monDpi));
        graphics.DrawRectangle(&whitePen, x - off, y - off, w + off * 2, h + off * 2);

        Pen dashPen(Color(255, 255, 0, 0), DpiHelper::ScaleF(2.0f, monDpi));
        dashPen.SetDashStyle(DashStyleDash);
        graphics.DrawRectangle(&dashPen, x - off, y - off, w + off * 2, h + off * 2);
    }
    else if (m_selectionFinished && m_hbmCachedBackground) {
        // Fast Blit from Cache !
        HDC hdcCache = CreateCompatibleDC(hdc);
        HBITMAP hbmCacheOld = (HBITMAP)SelectObject(hdcCache, m_hbmCachedBackground);
        
        BitBlt(hdcMem, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight, hdcCache, 0, 0, SRCCOPY);
        
        SelectObject(hdcCache, hbmCacheOld);
        DeleteDC(hdcCache);
    } else {
        // Slow Rendering Logic (Construction of the background)
        Graphics graphics(hdcMem);
        graphics.SetSmoothingMode(SmoothingModeAntiAlias);

        if (m_screenBitmap) {
            graphics.DrawImage(m_screenBitmap, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight);
        } else {
            SolidBrush redBrush(Color(255, 255, 0, 0));
            graphics.FillRectangle(&redBrush, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight);
        }

        Region region(Rect(0, 0, m_virtualScreenWidth, m_virtualScreenHeight));
        
        if (m_isSelecting || m_selectionFinished) {
            int x = (std::min)(m_selectionRect.left, m_selectionRect.right);
            int y = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
            int w = abs(m_selectionRect.right - m_selectionRect.left);
            int h = abs(m_selectionRect.bottom - m_selectionRect.top);
            region.Exclude(Rect(x, y, w, h));
        }

        SolidBrush dimBrush(Color(100, 0, 0, 0));
        graphics.FillRegion(&dimBrush, &region);

        if (m_isSelecting || m_selectionFinished) {
            int x = (std::min)(m_selectionRect.left, m_selectionRect.right);
            int y = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
            int w = abs(m_selectionRect.right - m_selectionRect.left);
            int h = abs(m_selectionRect.bottom - m_selectionRect.top);
            
            // Thicker border for better visibility (especially in Fullscreen/Monitor Select mode)
            Pen whitePen(Color(255, 255, 255, 255), DpiHelper::ScaleF(4.0f, monDpi));
            graphics.DrawRectangle(&whitePen, x, y, w, h);
            
            // Red dashed line on top
            Pen dashPen(Color(255, 255, 0, 0), DpiHelper::ScaleF(2.5f, monDpi));
            dashPen.SetDashStyle(DashStyleDash);
            graphics.DrawRectangle(&dashPen, x, y, w, h);
        }
        
        // If we just finished selecting, we should create the cache now for next time!
        if (m_selectionFinished && !m_hbmCachedBackground) {
             m_hbmCachedBackground = CreateCompatibleBitmap(hdc, m_virtualScreenWidth, m_virtualScreenHeight);
             HDC hdcBC = CreateCompatibleDC(hdc);
             HBITMAP hbmBCOld = (HBITMAP)SelectObject(hdcBC, m_hbmCachedBackground);
             BitBlt(hdcBC, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight, hdcMem, 0, 0, SRCCOPY);
             SelectObject(hdcBC, hbmBCOld);
             DeleteDC(hdcBC);
        }
    }

    // Now Draw Shapes & UI on top (Dynamic Elements)
    {
    Graphics graphics(hdcMem);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    // Selection Size Badge while actively dragging
    if (m_isSelecting && m_mode != MODE_RECORDING_ACTIVE) {
        int sx = (std::min)(m_selectionRect.left, m_selectionRect.right);
        int sy = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
        int sw = abs(m_selectionRect.right - m_selectionRect.left);
        int sh = abs(m_selectionRect.bottom - m_selectionRect.top);
        if (sw > 0 || sh > 0) {
            wchar_t dimBuf[64];
            swprintf_s(dimBuf, L"%d x %d", sw, sh);
            FontFamily ff(L"Segoe UI");
            Font dimFont(&ff, DpiHelper::ScaleF(12.0f, monDpi), FontStyleBold, UnitPixel);
            RectF bound;
            graphics.MeasureString(dimBuf, -1, &dimFont, PointF(0, 0), &bound);
            float padX = DpiHelper::ScaleF(8.0f, monDpi);
            float padY = DpiHelper::ScaleF(4.0f, monDpi);
            float badgeW = bound.Width + padX * 2;
            float badgeH = bound.Height + padY * 2;
            float badgeX = (REAL)sx;
            float badgeY = (REAL)sy - badgeH - DpiHelper::ScaleF(6.0f, monDpi);
            if (badgeY < 4.0f) {
                badgeY = (REAL)sy + DpiHelper::ScaleF(6.0f, monDpi);
            }
            if (badgeX + badgeW > (REAL)m_virtualScreenWidth - 4.0f) {
                badgeX = (REAL)m_virtualScreenWidth - badgeW - 4.0f;
            }
            if (badgeX < 4.0f) badgeX = 4.0f;

            SolidBrush badgeBg(Color(225, 24, 26, 32));
            RectF badgeRect(badgeX, badgeY, badgeW, badgeH);
            FillRoundedRect(graphics, &badgeBg, badgeRect, DpiHelper::ScaleF(6.0f, monDpi));
            Pen badgeBorder(Color(70, 255, 255, 255), DpiHelper::ScaleF(1.0f, monDpi));
            DrawRoundedRect(graphics, &badgeBorder, badgeRect, DpiHelper::ScaleF(6.0f, monDpi));
            SolidBrush badgeText(Color(255, 255, 255, 255));
            graphics.DrawString(dimBuf, -1, &dimFont, PointF(badgeX + padX, badgeY + padY), &badgeText);
        }
    }
    
    // 4. Draw Existing Shapes
    if (m_selectionFinished) {
         int x = (std::min)(m_selectionRect.left, m_selectionRect.right);
        int y = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
        int w = abs(m_selectionRect.right - m_selectionRect.left);
        int h = abs(m_selectionRect.bottom - m_selectionRect.top);
        
        graphics.SetClip(Rect(x, y, w, h));
        
        for (const auto* shape : m_shapes) {
            const_cast<Shape*>(shape)->Draw(graphics);
        }
        if (m_currentShape) {
            m_currentShape->Draw(graphics);
        }
        
        graphics.ResetClip();
    }

    // 5. Draw Toolbar
    bool showToolbar = m_selectionFinished && (m_mode == MODE_SCREENSHOT_REGION || m_mode == MODE_SCREENSHOT_FULLSCREEN);
    
    if (showToolbar) {
        int btnCount = 14;

        RECT tbRect = GetSmartToolbarRect();
        int tbX = tbRect.left;
        int tbY = tbRect.top;
        int tbW = tbRect.right - tbRect.left;
        int tbH = tbRect.bottom - tbRect.top;

        float s = DpiHelper::ScaleF(1.0f, monDpi);
        float cardRadius = 10.0f * s;
        float btnRadius = 6.0f * s;
        RectF cardRect((REAL)tbX, (REAL)tbY, (REAL)tbW, (REAL)tbH);

        // Soft multi-layer drop shadow
        for (int layer = 3; layer >= 1; --layer) {
            RectF shRect = cardRect;
            shRect.Offset(0.0f, (REAL)layer * 1.5f * s);
            shRect.Inflate((REAL)layer * 1.2f * s, (REAL)layer * 1.2f * s);
            SolidBrush shBrush(Color((BYTE)(18 - layer * 4), 0, 0, 0));
            FillRoundedRect(graphics, &shBrush, shRect, cardRadius + layer * s);
        }

        // Modern floating card backdrop & subtle border
        SolidBrush tbBg(Color(252, 252, 252, 254));
        FillRoundedRect(graphics, &tbBg, cardRect, cardRadius);

        Pen tbBorder(Color(255, 212, 218, 226), 1.0f * s);
        DrawRoundedRect(graphics, &tbBorder, cardRect, cardRadius);

        FontFamily fontFamily(L"Segoe UI");
        Font tipFont(&fontFamily, DpiHelper::ScaleF(12.5f, monDpi), FontStyleRegular, UnitPixel);

        SolidBrush activeBrush(Color(34, 0, 120, 212));
        Pen activeBorder(Color(115, 0, 120, 212), 1.0f * s);
        SolidBrush hoverBrush(Color(255, 236, 240, 246));
        SolidBrush saveHoverBrush(Color(30, 16, 124, 16));
        SolidBrush closeHoverBrush(Color(255, 232, 17, 35));

        Color baseIconColor(255, 55, 60, 68);
        Color activeIconColor(255, 0, 103, 192);
        Color disabledIconColor(255, 192, 197, 205);
        Color saveHoverIconColor(255, 16, 124, 16);

        Pen divPen(Color(255, 224, 228, 235), 1.0f * s);
        int divPad = DpiHelper::Scale(9, monDpi);
        int divW = DpiHelper::Scale(9, monDpi);

        auto DrawBtn = [&](int index, bool active, bool disabled) {
            RectF rect = GetToolbarButtonRect(index, tbRect, monDpi);
            bool hovered = (index == m_hoveredButtonIndex && !disabled);

            // Button Pill Background
            if (active) {
                FillRoundedRect(graphics, &activeBrush, rect, btnRadius);
                DrawRoundedRect(graphics, &activeBorder, rect, btnRadius);
            } else if (hovered) {
                if (index == 13) {
                    FillRoundedRect(graphics, &closeHoverBrush, rect, btnRadius);
                } else if (index == 11) {
                    FillRoundedRect(graphics, &saveHoverBrush, rect, btnRadius);
                } else {
                    FillRoundedRect(graphics, &hoverBrush, rect, btnRadius);
                }
            }

            // Determine Icon Color
            Color fg = baseIconColor;
            if (disabled) fg = disabledIconColor;
            else if (active) fg = activeIconColor;
            else if (hovered && index == 13) fg = Color(255, 255, 255, 255);
            else if (hovered && index == 11) fg = saveHoverIconColor;
            else if (hovered && index == 12) fg = activeIconColor;

            Pen iconPen(fg, 1.8f * s);
            iconPen.SetStartCap(LineCapRound);
            iconPen.SetEndCap(LineCapRound);
            iconPen.SetLineJoin(LineJoinRound);

            float cx = rect.X + rect.Width * 0.5f;
            float cy = rect.Y + rect.Height * 0.5f;

            if (index == 0) { // Rect
                DrawRoundedRect(graphics, &iconPen, RectF(cx - 8.0f * s, cy - 6.0f * s, 16.0f * s, 12.0f * s), 2.0f * s);
            } else if (index == 1) { // Oval
                graphics.DrawEllipse(&iconPen, cx - 8.0f * s, cy - 7.0f * s, 16.0f * s, 14.0f * s);
            } else if (index == 2) { // Text - "T"
                Font f2(&fontFamily, 17.5f * s, FontStyleBold, UnitPixel);
                SolidBrush b2(fg);
                StringFormat fmt;
                fmt.SetAlignment(StringAlignmentCenter);
                fmt.SetLineAlignment(StringAlignmentCenter);
                graphics.DrawString(L"T", -1, &f2, PointF(cx, cy + 0.5f * s), &fmt, &b2);
            } else if (index == 3) { // Pen (Sleek 45-deg pencil)
                PointF body[] = {
                    PointF(cx + 3.5f * s, cy - 7.5f * s),
                    PointF(cx + 7.5f * s, cy - 3.5f * s),
                    PointF(cx - 2.5f * s, cy + 6.5f * s),
                    PointF(cx - 7.5f * s, cy + 7.5f * s),
                    PointF(cx - 6.5f * s, cy + 2.5f * s)
                };
                graphics.DrawPolygon(&iconPen, body, 5);
                graphics.DrawLine(&iconPen, cx + 1.2f * s, cy - 5.2f * s, cx + 5.2f * s, cy - 1.2f * s);
            } else if (index == 4) { // Arrow (Crisp vector chevron)
                graphics.DrawLine(&iconPen, cx - 6.5f * s, cy + 6.5f * s, cx + 6.5f * s, cy - 6.5f * s);
                PointF head[] = {
                    PointF(cx + 0.5f * s, cy - 6.5f * s),
                    PointF(cx + 6.5f * s, cy - 6.5f * s),
                    PointF(cx + 6.5f * s, cy - 0.5f * s)
                };
                graphics.DrawLines(&iconPen, head, 3);
            } else if (index == 5) { // Color (Circular swatch with ring)
                float d = 16.0f * s;
                RectF swatch(cx - d * 0.5f, cy - d * 0.5f, d, d);
                SolidBrush colorBrush(m_currentColor);
                graphics.FillEllipse(&colorBrush, swatch);
                Pen innerRing(Color(220, 255, 255, 255), 1.5f * s);
                RectF inner = swatch;
                inner.Inflate(-1.2f * s, -1.2f * s);
                graphics.DrawEllipse(&innerRing, inner);
                Pen outerRing(Color(255, 140, 146, 156), 1.3f * s);
                graphics.DrawEllipse(&outerRing, swatch);
            } else if (index == 6) { // Size (Guide ring + scaled dot)
                float ringD = 18.0f * s;
                Pen guidePen(Color(255, 198, 204, 214), 1.2f * s);
                graphics.DrawEllipse(&guidePen, cx - ringD * 0.5f, cy - ringD * 0.5f, ringD, ringD);
                float dotD = 7.5f * s;
                if (m_currentWidth <= 1.5f) dotD = 4.5f * s;
                else if (m_currentWidth >= 7.5f) dotD = 13.5f * s;
                else if (m_currentWidth >= 4.5f) dotD = 10.5f * s;
                SolidBrush dotBrush(fg);
                graphics.FillEllipse(&dotBrush, cx - dotD * 0.5f, cy - dotD * 0.5f, dotD, dotD);
            } else if (index == 7) { // Style
                Pen stylePen(fg, 2.2f * s);
                stylePen.SetStartCap(LineCapRound);
                stylePen.SetEndCap(LineCapRound);
                if (m_currentStyle == DashStyleDash) {
                    REAL pat[] = { 3.0f, 2.2f };
                    stylePen.SetDashPattern(pat, 2);
                } else if (m_currentStyle == DashStyleDot) {
                    REAL pat[] = { 0.8f, 2.2f };
                    stylePen.SetDashPattern(pat, 2);
                } else {
                    stylePen.SetDashStyle(DashStyleSolid);
                }
                graphics.DrawLine(&stylePen, cx - 9.0f * s, cy, cx + 9.0f * s, cy);
            } else if (index == 8) { // Undo (Curved return arrow left)
                graphics.DrawArc(&iconPen, cx - 2.0f * s, cy - 3.0f * s, 9.5f * s, 9.5f * s, -90.0f, 180.0f);
                graphics.DrawLine(&iconPen, cx + 2.8f * s, cy + 6.5f * s, cx - 4.0f * s, cy + 6.5f * s);
                graphics.DrawLine(&iconPen, cx + 2.8f * s, cy - 3.0f * s, cx - 6.0f * s, cy - 3.0f * s);
                PointF head[] = {
                    PointF(cx - 2.0f * s, cy - 7.0f * s),
                    PointF(cx - 6.0f * s, cy - 3.0f * s),
                    PointF(cx - 2.0f * s, cy + 1.0f * s)
                };
                graphics.DrawLines(&iconPen, head, 3);
            } else if (index == 9) { // Redo (Curved return arrow right)
                graphics.DrawArc(&iconPen, cx - 7.5f * s, cy - 3.0f * s, 9.5f * s, 9.5f * s, 90.0f, 180.0f);
                graphics.DrawLine(&iconPen, cx - 2.8f * s, cy + 6.5f * s, cx + 4.0f * s, cy + 6.5f * s);
                graphics.DrawLine(&iconPen, cx - 2.8f * s, cy - 3.0f * s, cx + 6.0f * s, cy - 3.0f * s);
                PointF head[] = {
                    PointF(cx + 2.0f * s, cy - 7.0f * s),
                    PointF(cx + 6.0f * s, cy - 3.0f * s),
                    PointF(cx + 2.0f * s, cy + 1.0f * s)
                };
                graphics.DrawLines(&iconPen, head, 3);
            } else if (index == 10) { // Copy
                DrawRoundedRect(graphics, &iconPen, RectF(cx - 6.0f * s, cy - 6.5f * s, 9.0f * s, 11.0f * s), 1.8f * s);
                SolidBrush maskBrush(hovered ? Color(255, 236, 240, 246) : Color(252, 252, 252, 254));
                RectF front(cx - 2.5f * s, cy - 3.0f * s, 9.0f * s, 11.0f * s);
                FillRoundedRect(graphics, &maskBrush, front, 1.8f * s);
                DrawRoundedRect(graphics, &iconPen, front, 1.8f * s);
            } else if (index == 11) { // Save
                graphics.DrawLine(&iconPen, cx, cy - 6.5f * s, cx, cy + 3.0f * s);
                PointF arrow[] = {
                    PointF(cx - 3.5f * s, cy - 0.5f * s),
                    PointF(cx, cy + 3.2f * s),
                    PointF(cx + 3.5f * s, cy - 0.5f * s)
                };
                graphics.DrawLines(&iconPen, arrow, 3);
                PointF tray[] = {
                    PointF(cx - 6.5f * s, cy + 2.5f * s),
                    PointF(cx - 6.5f * s, cy + 6.5f * s),
                    PointF(cx + 6.5f * s, cy + 6.5f * s),
                    PointF(cx + 6.5f * s, cy + 2.5f * s)
                };
                graphics.DrawLines(&iconPen, tray, 4);
            } else if (index == 12) { // Window (Pin & Copy)
                // Pin / Floating window icon
                DrawRoundedRect(graphics, &iconPen, RectF(cx - 6.5f * s, cy - 5.5f * s, 13.0f * s, 11.0f * s), 2.0f * s);
                graphics.DrawLine(&iconPen, cx - 6.0f * s, cy - 2.0f * s, cx + 6.0f * s, cy - 2.0f * s);
                SolidBrush pinDot(fg);
                graphics.FillEllipse(&pinDot, cx - 1.5f * s, cy + 0.5f * s, 3.0f * s, 3.0f * s);
                graphics.DrawLine(&iconPen, cx, cy + 2.0f * s, cx, cy + 7.0f * s);
            } else if (index == 13) { // Close
                graphics.DrawLine(&iconPen, cx - 5.5f * s, cy - 5.5f * s, cx + 5.5f * s, cy + 5.5f * s);
                graphics.DrawLine(&iconPen, cx + 5.5f * s, cy - 5.5f * s, cx - 5.5f * s, cy + 5.5f * s);
            }

            // Group Dividers only after index 4, 7, 9
            if (index == 4 || index == 7 || index == 9) {
                float divX = rect.X + rect.Width + divW * 0.5f;
                graphics.DrawLine(&divPen, divX, (REAL)(tbY + divPad), divX, (REAL)(tbY + tbH - divPad));
            }
        };

        DrawBtn(0, m_currentTool == TOOL_RECT, false);
        DrawBtn(1, m_currentTool == TOOL_CIRCLE, false);
        DrawBtn(2, false, false);
        DrawBtn(3, m_currentTool == TOOL_PEN, false);
        DrawBtn(4, m_currentTool == TOOL_ARROW, false);
        DrawBtn(5, false, false);
        DrawBtn(6, false, false);
        DrawBtn(7, false, false);
        DrawBtn(8, false, m_shapes.empty());
        DrawBtn(9, false, m_redoShapes.empty());
        DrawBtn(10, false, false);
        DrawBtn(11, false, false);
        DrawBtn(12, false, false);
        DrawBtn(13, false, false);

        // Draw Rounded Tooltip
        if (m_hoveredButtonIndex >= 0 && m_hoveredButtonIndex < btnCount) {
            const WCHAR* tips[] = { L"Rectangle", L"Oval", L"Text", L"Pen", L"Arrow", L"Color", L"Size", L"Style", L"Undo", L"Redo", L"Copy", L"Save", L"Window (Pin & Copy)", L"Close" };
            const WCHAR* text = tips[m_hoveredButtonIndex];

            RectF bound;
            graphics.MeasureString(text, -1, &tipFont, PointF(0, 0), &bound);

            RectF btnRect = GetToolbarButtonRect(m_hoveredButtonIndex, tbRect, monDpi);
            float padTipX = DpiHelper::ScaleF(9.0f, monDpi);
            float padTipY = DpiHelper::ScaleF(4.0f, monDpi);
            float gapTip = DpiHelper::ScaleF(7.0f, monDpi);
            float tipW = bound.Width + padTipX * 2.0f;
            float tipH = bound.Height + padTipY * 2.0f;
            float tipX = btnRect.X + (btnRect.Width - tipW) * 0.5f;
            float tipY = tbY - tipH - gapTip;

            RECT rcTbScreen = { tbX + m_virtualScreenX, tbY + m_virtualScreenY, tbX + tbW + m_virtualScreenX, tbY + tbH + m_virtualScreenY };
            HMONITOR hMon = MonitorFromRect(&rcTbScreen, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi = { sizeof(mi) };
            if (GetMonitorInfo(hMon, &mi)) {
                float workLeft = (REAL)(mi.rcWork.left - m_virtualScreenX);
                float workTop = (REAL)(mi.rcWork.top - m_virtualScreenY);
                float workRight = (REAL)(mi.rcWork.right - m_virtualScreenX);
                if (tipY < workTop) {
                    tipY = tbY + tbH + gapTip;
                }
                if (tipX + tipW > workRight) tipX = workRight - tipW;
                if (tipX < workLeft) tipX = workLeft;
            }

            RectF tipRect(tipX, tipY, tipW, tipH);
            SolidBrush tipBg(Color(238, 28, 30, 36));
            FillRoundedRect(graphics, &tipBg, tipRect, DpiHelper::ScaleF(6.0f, monDpi));
            Pen tipBorder(Color(65, 255, 255, 255), 1.0f * s);
            DrawRoundedRect(graphics, &tipBorder, tipRect, DpiHelper::ScaleF(6.0f, monDpi));

            SolidBrush tipText(Color(255, 255, 255, 255));
            graphics.DrawString(text, -1, &tipFont, PointF(tipX + padTipX, tipY + padTipY), &tipText);
        }
    }
    } // Flush GDI+ Graphics before BitBlt & DeleteDC

    // Final Blit
    BitBlt(hdc, 0, 0, m_virtualScreenWidth, m_virtualScreenHeight, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, hbmOld);
    DeleteDC(hdcMem);
}

void OverlayWindow::OnMouseDown(int x, int y) {
    if (m_mode == MODE_SCREENSHOT_FULLSCREEN) {
        // CONFIRM SELECTION -> ASK USER (CLIPBOARD or SAVE) -> EXIT
        
        int selLeft = (std::min)(m_selectionRect.left, m_selectionRect.right);
        int selTop = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
        int w = abs(m_selectionRect.right - m_selectionRect.left);
        int h = abs(m_selectionRect.bottom - m_selectionRect.top);
        
        if (w > 0 && h > 0) {
            // Ask user: Save to File? using Custom Prompt
            POINT ptCenter = GetDominantMonitorCenter();
            int choice = PromptDialog::Show(m_hwnd, ptCenter.x, ptCenter.y); // Center dialog on monitor
            
            if (choice == 0) { // Cancel
                Hide(); // Abort
                return;
            }
            
            // Generate Bitmap (Only if not cancelled)
            HDC hdcScreen = GetDC(NULL);
            HDC hdcMem = CreateCompatibleDC(hdcScreen);
            HBITMAP hbmClip = CreateCompatibleBitmap(hdcScreen, w, h);
            HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbmClip);

            {
                Graphics g(hdcMem);
                if (m_screenBitmap) {
                    g.DrawImage(m_screenBitmap, 0, 0, selLeft, selTop, w, h, UnitPixel);
                }
            }
            SelectObject(hdcMem, hbmOld);

            bool keepBitmap = false;
            if (choice == 1) { // SAVE TO FILE
                std::wstring path;
                POINT ptCenter = GetDominantMonitorCenter();
                if (SaveFileDialog(m_hwnd, path, ptCenter.x, ptCenter.y)) {
                    CLSID encoderClsid;
                    std::wstring ext = L"jpg";
                    size_t pos = path.find_last_of(L".");
                    if (pos != std::wstring::npos) ext = path.substr(pos + 1);
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

                    if (ext == L"png") GetEncoderClsid(L"image/png", &encoderClsid);
                    else if (ext == L"bmp") GetEncoderClsid(L"image/bmp", &encoderClsid);
                    else GetEncoderClsid(L"image/jpeg", &encoderClsid);

                    Bitmap bmp(hbmClip, NULL);
                    bmp.Save(path.c_str(), &encoderClsid, NULL);
                    Hide();
                }
            } else if (choice == 2) { // COPY TO CLIPBOARD
                if (OpenClipboard(m_hwnd)) {
                    EmptyClipboard();
                    if (SetClipboardData(CF_BITMAP, hbmClip) != NULL) {
                        keepBitmap = true;
                    }
                    CloseClipboard();
                }
                Hide();
            }

            if (!keepBitmap) {
                DeleteObject(hbmClip);
            }
            DeleteDC(hdcMem);
            ReleaseDC(NULL, hdcScreen);
        }
        return;
    }

    if (m_selectionFinished) {
        // Toolbar Logic
        int btnCount = 14;
        RECT tbRect = GetSmartToolbarRect();
        int tbX = tbRect.left;
        int tbY = tbRect.top;
        int tbW = tbRect.right - tbRect.left;
        int tbH = tbRect.bottom - tbRect.top;
        
        // Determine selection bounds for hit testing vs selection reset
        int selLeft = (std::min)(m_selectionRect.left, m_selectionRect.right);
        int selTop = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
        int selRight = (std::max)(m_selectionRect.left, m_selectionRect.right);
        int selBottom = (std::max)(m_selectionRect.top, m_selectionRect.bottom);

        // Check Toolbar Clicks
        if (x >= tbX && x < tbX + tbW && y >= tbY && y < tbY + tbH) {
            UINT monDpi = GetSelectionMonitorDpi();
            int btnIndex = HitTestToolbarButton(x, y, tbRect, monDpi);
            if (btnIndex < 0) return;
            
            if (btnIndex == 0) { // RECT
                m_currentTool = (m_currentTool == TOOL_RECT) ? TOOL_NONE : TOOL_RECT;
                InvalidateRect(m_hwnd, NULL, FALSE);
            } else if (btnIndex == 1) { // CIRCLE (OVAL)
                m_currentTool = (m_currentTool == TOOL_CIRCLE) ? TOOL_NONE : TOOL_CIRCLE;
                InvalidateRect(m_hwnd, NULL, FALSE);
            } else if (btnIndex == 2) { // TEXT TOOL
                 TextDialogResult res;
                 res.color = m_currentColor.ToCOLORREF();
                 res.textColor = m_currentColor.ToCOLORREF(); // Default to current tool color
                 
                 // Center on selection (screen coordinates for dialog positioning)
                 int cx = selLeft + (selRight - selLeft)/2;
                 int cy = selTop + (selBottom - selTop)/2;
                 
                 if (TextDialog::Show(m_hwnd, cx + m_virtualScreenX, cy + m_virtualScreenY, res)) {
                     // Create ShapeText
                     auto* s = new ShapeText();
                     s->text = res.text;
                     s->color.SetFromCOLORREF(res.color);
                     s->textColor.SetFromCOLORREF(res.textColor);
                     s->fontSize = res.fontSize;
                     s->bgFill = res.bgFill;
                     if (res.borderStyle == 0) s->style = DashStyleSolid;
                     else if (res.borderStyle == 1) s->style = DashStyleDash;
                     else if (res.borderStyle == 2) s->style = DashStyleDot;
                     else s->style = DashStyleCustom; 
                     
                     // Calculate precise size
                     UINT monDpi = GetSelectionMonitorDpi();
                     HDC hdc = GetDC(m_hwnd);
                     Graphics g(hdc);
                     FontFamily fontFamily(L"Segoe UI");
                     Font font(&fontFamily, (REAL)res.fontSize, FontStyleBold, UnitPoint);
                     RectF bound;
                     g.MeasureString(res.text.c_str(), -1, &font, PointF(0,0), &bound);
                     ReleaseDC(m_hwnd, hdc);

                     int pad = DpiHelper::Scale(20, monDpi);
                     int estW = (int)bound.Width + pad;
                     int estH = (int)bound.Height + pad;
                     
                     s->rect = Rect(cx - estW/2, cy - estH/2, estW, estH);
                     
                     m_shapes.push_back(s);
                     if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
    if (m_hbmBackBuffer) {
        DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = NULL;
        m_backBufferW = 0;
        m_backBufferH = 0;
    }
                     InvalidateRect(m_hwnd, NULL, FALSE);
                 }
            } else if (btnIndex == 3) { // PEN
                m_currentTool = (m_currentTool == TOOL_PEN) ? TOOL_NONE : TOOL_PEN;
                InvalidateRect(m_hwnd, NULL, FALSE);
            } else if (btnIndex == 4) { // ARROW
                m_currentTool = (m_currentTool == TOOL_ARROW) ? TOOL_NONE : TOOL_ARROW;
                InvalidateRect(m_hwnd, NULL, FALSE);
            } else if (btnIndex == 5) { // COLOR
                struct HookData {
                    int x, y;
                };
                
                // Center on current selection in screen coordinates
                int selLeft2 = (std::min)(m_selectionRect.left, m_selectionRect.right);
                int selTop2 = (std::min)(m_selectionRect.top, m_selectionRect.bottom);
                int w = abs(m_selectionRect.right - m_selectionRect.left);
                int h = abs(m_selectionRect.bottom - m_selectionRect.top);
                
                int cx = selLeft2 + w/2 + m_virtualScreenX;
                int cy = selTop2 + h/2 + m_virtualScreenY;
                
                HookData hd = { cx, cy };
                
                auto CCHookProc = [](HWND hDlg, UINT uMsg, WPARAM wp, LPARAM lp) -> UINT_PTR {
                    if (uMsg == WM_INITDIALOG) {
                        CHOOSECOLOR* pCC = (CHOOSECOLOR*)lp;
                        HookData* pData = (HookData*)pCC->lCustData;
                        RECT rc = { 0 };
                        GetWindowRect(hDlg, &rc);
                        int dlgW = rc.right - rc.left;
                        int dlgH = rc.bottom - rc.top;
                        int dx = pData->x - dlgW / 2;
                        int dy = pData->y - dlgH / 2;
                        HMONITOR hMon = MonitorFromPoint({ pData->x, pData->y }, MONITOR_DEFAULTTONEAREST);
                        DpiHelper::ClampToMonitorWorkArea(dx, dy, dlgW, dlgH, hMon);
                        SetWindowPos(hDlg, NULL, dx, dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
                        return TRUE;
                    }
                    return 0;
                };
            
                CHOOSECOLOR cc = { 0 };
                cc.lStructSize = sizeof(cc);
                cc.hwndOwner = m_hwnd;
                cc.lpCustColors = m_customColors;
                cc.rgbResult = m_currentColor.ToCOLORREF();
                cc.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ENABLEHOOK;
                cc.lpfnHook = CCHookProc;
                cc.lCustData = (LPARAM)&hd;
                
                if (ChooseColor(&cc)) {
                    m_currentColor.SetFromCOLORREF(cc.rgbResult);
                    InvalidateRect(m_hwnd, NULL, FALSE);
                }
            } else if (btnIndex == 6) { // SIZE 
                if (m_currentWidth == 3.0f) m_currentWidth = 5.0f;
                else if (m_currentWidth == 5.0f) m_currentWidth = 8.0f;
                else if (m_currentWidth == 8.0f) m_currentWidth = 1.0f;
                else m_currentWidth = 3.0f;
                InvalidateRect(m_hwnd, NULL, FALSE);
            } else if (btnIndex == 7) { // STYLE
                if (m_currentStyle == DashStyleSolid) m_currentStyle = DashStyleDash;
                else if (m_currentStyle == DashStyleDash) m_currentStyle = DashStyleDot;
                else m_currentStyle = DashStyleSolid;
                InvalidateRect(m_hwnd, NULL, FALSE);
            } else if (btnIndex == 8) { // UNDO
                 if (!m_shapes.empty()) {
                    m_redoShapes.push_back(m_shapes.back());
                    m_shapes.pop_back();
                    if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
    if (m_hbmBackBuffer) {
        DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = NULL;
        m_backBufferW = 0;
        m_backBufferH = 0;
    }
                    InvalidateRect(m_hwnd, NULL, FALSE);
                }
            } else if (btnIndex == 9) { // REDO
                if (!m_redoShapes.empty()) {
                    m_shapes.push_back(m_redoShapes.back());
                    m_redoShapes.pop_back();
                    if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
    if (m_hbmBackBuffer) {
        DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = NULL;
        m_backBufferW = 0;
        m_backBufferH = 0;
    }
                    InvalidateRect(m_hwnd, NULL, FALSE);
                }
            } else if (btnIndex == 10) { // COPY
                int w = selRight - selLeft;
                int h = selBottom - selTop;
                if (w > 0 && h > 0) {
                    HBITMAP hbmClip = CaptureAnnotatedBitmap(selLeft, selTop, w, h);
                    if (hbmClip) {
                        bool keepBitmap = false;
                        if (OpenClipboard(m_hwnd)) {
                            EmptyClipboard();
                            if (SetClipboardData(CF_BITMAP, hbmClip) != NULL) {
                                keepBitmap = true;
                            }
                            CloseClipboard();
                        }
                        if (!keepBitmap) DeleteObject(hbmClip);
                    }
                    Hide();
                }
            } else if (btnIndex == 11) { // SAVE
                int w = selRight - selLeft;
                int h = selBottom - selTop;
                if (w > 0 && h > 0) {
                    std::wstring path;
                    POINT ptCenter = GetDominantMonitorCenter();
                    if (SaveFileDialog(m_hwnd, path, ptCenter.x, ptCenter.y)) {
                        HBITMAP hbmClip = CaptureAnnotatedBitmap(selLeft, selTop, w, h);
                        if (hbmClip) {
                            CLSID encoderClsid;
                            std::wstring ext = L"jpg";
                            size_t pos = path.find_last_of(L".");
                            if (pos != std::wstring::npos) ext = path.substr(pos + 1);
                            std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

                            if (ext == L"png") GetEncoderClsid(L"image/png", &encoderClsid);
                            else if (ext == L"bmp") GetEncoderClsid(L"image/bmp", &encoderClsid);
                            else GetEncoderClsid(L"image/jpeg", &encoderClsid);

                            {
                                Bitmap bmp(hbmClip, NULL);
                                bmp.Save(path.c_str(), &encoderClsid, NULL);
                            }
                            DeleteObject(hbmClip);
                        }
                        Hide();
                    }
                }
            } else if (btnIndex == 12) { // WINDOW (Pin & Copy)
                int w = selRight - selLeft;
                int h = selBottom - selTop;
                if (w > 0 && h > 0) {
                    HBITMAP hbmClip = CaptureAnnotatedBitmap(selLeft, selTop, w, h);
                    if (hbmClip) {
                        RECT rcScreen = {
                            selLeft + m_virtualScreenX,
                            selTop + m_virtualScreenY,
                            selRight + m_virtualScreenX,
                            selBottom + m_virtualScreenY
                        };
                        PinnedWindowManager::Create(m_hInstance, hbmClip, rcScreen);

                        bool keepBitmap = false;
                        if (OpenClipboard(m_hwnd)) {
                            EmptyClipboard();
                            if (SetClipboardData(CF_BITMAP, hbmClip) != NULL) {
                                keepBitmap = true;
                            }
                            CloseClipboard();
                        }
                        if (!keepBitmap) DeleteObject(hbmClip);
                    }
                    Hide();
                }
            } else if (btnIndex == 13) { // CLOSE
                Hide();
            }
            return;
        }

        // --- Drawing Logic ---
        if (m_currentTool != TOOL_NONE) {
            if (x >= selLeft && x <= selRight && y >= selTop && y <= selBottom) {
                // Clear redo stack when drawing new shape
                for(auto* s : m_redoShapes) delete s;
                m_redoShapes.clear();

                if (m_currentTool == TOOL_RECT) {
                    auto* s = new ShapeRect();
                    s->rect = Rect(x, y, 0, 0);
                    s->color = m_currentColor;
                    s->width = m_currentWidth;
                    s->style = m_currentStyle;
                    m_currentShape = s;
                } else if (m_currentTool == TOOL_CIRCLE) {
                    auto* s = new ShapeCircle();
                    s->rect = Rect(x, y, 0, 0);
                    s->color = m_currentColor;
                    s->width = m_currentWidth;
                    s->style = m_currentStyle;
                    m_currentShape = s;
                } else if (m_currentTool == TOOL_PEN) {
                    auto* s = new ShapePen();
                    s->points.push_back(Point(x, y));
                    s->points.push_back(Point(x, y)); 
                    s->color = m_currentColor;
                    s->width = m_currentWidth;
                    s->style = m_currentStyle;
                    m_currentShape = s;
                } else if (m_currentTool == TOOL_ARROW) {
                    auto* s = new ShapeArrow();
                    s->start = Point(x, y);
                    s->end = Point(x, y);
                    s->color = m_currentColor;
                    s->width = m_currentWidth;
                    s->style = m_currentStyle;
                    m_currentShape = s;
                }
                InvalidateRect(m_hwnd, NULL, FALSE);
                return;
            }
        }
        
        // --- Dragging Logic ---
        for (auto it = m_shapes.rbegin(); it != m_shapes.rend(); ++it) {
            Shape* s = *it;
            if (s->Contains(x, y)) {
                // HIT! Start drag
                m_draggingShape = s;
                m_lastMousePos = Point(x, y);
                if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
    if (m_hbmBackBuffer) {
        DeleteObject(m_hbmBackBuffer);
        m_hbmBackBuffer = NULL;
        m_backBufferW = 0;
        m_backBufferH = 0;
    }
                return;
            }
        }

        // --- Reset Selection Check ---
        // Only reset if clicked OUTSIDE the selection rect (on the dimmed area)
        // If clicked inside but missed a shape, just do nothing (don't destroy work)
        bool inside = (x >= selLeft && x <= selRight && y >= selTop && y <= selBottom);
        if (inside) {
            return;
        }

        // Clicked Outside -> Reset Selection
        m_selectionFinished = false;
        m_currentTool = TOOL_NONE;
        
        // Clear background cache to allow new selection to draw dynamically
        if (m_hbmCachedBackground) {
            DeleteObject(m_hbmCachedBackground);
            m_hbmCachedBackground = NULL;
        }
    }

    if (m_mode == MODE_SCREENSHOT_FULLSCREEN || m_mode == MODE_RECORD_FULLSCREEN) {
        return; 
    }

    m_isSelecting = true;
    m_selectionRect.left = x;
    m_selectionRect.top = y;
    m_selectionRect.right = x;
    m_selectionRect.bottom = y;
    InvalidateRect(m_hwnd, NULL, FALSE);
}

void OverlayWindow::OnMouseMove(int x, int y) {
    if (m_mode == MODE_SCREENSHOT_FULLSCREEN || m_mode == MODE_RECORD_FULLSCREEN) {
        // We need SCREEN coordinates for MonitorFromPoint
        // x, y are CLIENT coordinates relative to m_virtualScreenX, m_virtualScreenY
        POINT ptScreen;
        ptScreen.x = x + m_virtualScreenX;
        ptScreen.y = y + m_virtualScreenY;
        
        HMONITOR hMon = MonitorFromPoint(ptScreen, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfo(hMon, &mi)) {
            // Update selection rect to match monitor
            // Note: m_selectionRect is used by OnPaint. OnPaint uses m_virtualScreenX offsets? 
            // Let's check OnPaint. 
            // OnPaint:
            //   region.Exclude(Rect(x,y,w,h)) -> x,y are CLIENT coordinates relative to OverlayWindow (0,0)
            //   OverlayWindow is positioned at m_virtualScreenX/Y.
            //   Wait, BitBlt uses m_virtualScreenX/Y as source.
            //   But DrawImage(m_screenBitmap, 0, 0) draws the whole virtual screen at 0,0 of the window.
            //   So coordinate system INSIDE OnPaint is Virtual Screen Relative (0,0 = top-left of virtual screen).
            //   m_selectionRect should store coordinates relative to Virtual Screen Top-Left?
            //   Let's check OnMouseDown:
            //   m_selectionRect.left = x; (x is client coord).
            //   So yes, m_selectionRect is in CLIENT coordinates.
            
            // Convert Monitor Rect (Screen) to Client
            int newLeft = mi.rcMonitor.left - m_virtualScreenX;
            int newTop = mi.rcMonitor.top - m_virtualScreenY;
            int newRight = mi.rcMonitor.right - m_virtualScreenX;
            int newBottom = mi.rcMonitor.bottom - m_virtualScreenY;
            
            if (m_selectionRect.left != newLeft || m_selectionRect.top != newTop) {
                 m_selectionRect.left = newLeft;
                 m_selectionRect.top = newTop;
                 m_selectionRect.right = newRight;
                 m_selectionRect.bottom = newBottom;
                 InvalidateRect(m_hwnd, NULL, FALSE);
            }
        }
        return;
    }
    
    if (m_selectionFinished) {
        // Dragging ?
        if (m_draggingShape) {
            int dx = x - m_lastMousePos.X;
            int dy = y - m_lastMousePos.Y;
            m_draggingShape->Move(dx, dy);
            m_lastMousePos = Point(x, y);
            InvalidateRect(m_hwnd, NULL, FALSE);
            return;
        }

        // Check Toolbar Hover
        RECT tbRect = GetSmartToolbarRect();
        int tbX = tbRect.left;
        int tbY = tbRect.top;
        int tbW = tbRect.right - tbRect.left;
        int tbH = tbRect.bottom - tbRect.top;

        int oldHover = m_hoveredButtonIndex;
        m_hoveredButtonIndex = -1;

        if (x >= tbX && x < tbX + tbW && y >= tbY && y < tbY + tbH) {
            m_hoveredButtonIndex = HitTestToolbarButton(x, y, tbRect, GetSelectionMonitorDpi());
        }

        if (oldHover != m_hoveredButtonIndex) {
            InvalidateRect(m_hwnd, NULL, FALSE);
        }
    }

    if (m_isSelecting) {
        m_selectionRect.right = x;
        m_selectionRect.bottom = y;
        InvalidateRect(m_hwnd, NULL, FALSE);
    } else if (m_currentShape) {
        if (m_currentTool == TOOL_RECT) {
            ShapeRect* s = dynamic_cast<ShapeRect*>(m_currentShape);
            if (s) {
                s->rect.Width = x - s->rect.X;
                s->rect.Height = y - s->rect.Y;
            }
        } else if (m_currentTool == TOOL_CIRCLE) {
            ShapeCircle* s = dynamic_cast<ShapeCircle*>(m_currentShape);
            if (s) {
                s->rect.Width = x - s->rect.X;
                s->rect.Height = y - s->rect.Y;
            }
        } else if (m_currentTool == TOOL_PEN) {
            ShapePen* s = dynamic_cast<ShapePen*>(m_currentShape);
            if (s) {
                s->points.push_back(Point(x, y));
            }
        } else if (m_currentTool == TOOL_ARROW) {
            ShapeArrow* s = dynamic_cast<ShapeArrow*>(m_currentShape);
            if (s) {
                s->end = Point(x, y);
            }
        }
        InvalidateRect(m_hwnd, NULL, FALSE);
    // Dragging end handled in OnMouseUp
    }
}

void OverlayWindow::OnMouseUp(int x, int y) {
    if (m_draggingShape) {
        m_draggingShape = NULL;
        return;
    }
    
    // DEBUG:
    std::string msg = "Mode: " + std::to_string(m_mode);
    // MessageBoxA(NULL, msg.c_str(), "Debug State", MB_OK);

    if (m_mode == MODE_SCREENSHOT_FULLSCREEN || m_mode == MODE_RECORD_FULLSCREEN) {
         m_isSelecting = false;
         m_selectionFinished = true;
         // m_selectionRect is already updated by OnMouseMove to match the monitor
         
         if (m_mode == MODE_RECORD_FULLSCREEN) {
              // Fullscreen Recording
              RecorderConfig config;
              config.isRegion = false; // Fullscreen relative to this monitor
              
              // We need to identify the HMONITOR again or store it in OnMouseMove
              // Let's re-identify from center of selectionRect
              POINT pt = { (m_selectionRect.left + m_selectionRect.right)/2 + m_virtualScreenX, 
                           (m_selectionRect.top + m_selectionRect.bottom)/2 + m_virtualScreenY };
              config.hMonitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
              
              if (RecordingConfigDialog::Show(m_hwnd, config)) {
                   if (g_recorder.Start(config)) {
                       // Toolbar Logic
                         if (!g_pRecToolbar) {
                              g_pRecToolbar = new RecordingToolbar(m_hInstance);
                              if (g_pRecToolbar->Create()) {
                                  g_pRecToolbar->SetCallbacks(
                                      [](){ g_recorder.Pause(); if(g_pRecToolbar) g_pRecToolbar->SetPaused(true); },
                                      [](){ g_recorder.Resume(); if(g_pRecToolbar) g_pRecToolbar->SetPaused(false); },
                                      [](){ g_recorder.Stop(); if(g_pRecToolbar) { g_pRecToolbar->Hide(); } }
                                  );
                              }
                         }
                         if (g_pRecToolbar) {
                             g_pRecToolbar->SetPaused(false);
                             
                             // Position at Top Center of Monitor (DPI-aware)
                             MONITORINFO mi = { sizeof(mi) };
                             if (GetMonitorInfo(config.hMonitor, &mi)) {
                                 g_pRecToolbar->PositionOnMonitor(
                                     config.hMonitor,
                                     (mi.rcWork.left + mi.rcWork.right) / 2,
                                     mi.rcWork.top);
                             }
                             
                             g_pRecToolbar->Show();
                         }
                       Hide();
                       return;
                   }
              }
              Hide();
              return;
         } else {
             // Screenshot
             CaptureScreen();
             InvalidateRect(m_hwnd, NULL, FALSE);
             return;
         }
    }

    if (m_isSelecting) {
        m_isSelecting = false;
        m_selectionFinished = true;
        if (m_selectionRect.right < m_selectionRect.left) std::swap(m_selectionRect.left, m_selectionRect.right);
        if (m_selectionRect.bottom < m_selectionRect.top) std::swap(m_selectionRect.top, m_selectionRect.bottom);
        
        if (m_mode == MODE_RECORD_REGION) {
             // 1. Confirm Selection via Config Dialog
             RecorderConfig config;
             config.isRegion = true;
             // Coordinates in Screen Space?
             // m_selectionRect is Client Coords (relative to virtual screen top-left).
             // config.regionRect should be Screen Coords.
             config.regionRect.left = m_selectionRect.left + m_virtualScreenX;
             config.regionRect.right = m_selectionRect.right + m_virtualScreenX;
             config.regionRect.top = m_selectionRect.top + m_virtualScreenY;
             config.regionRect.bottom = m_selectionRect.bottom + m_virtualScreenY;

             // Fix: Identify the monitor for this region!
             POINT ptCenter = { (config.regionRect.left + config.regionRect.right)/2, (config.regionRect.top + config.regionRect.bottom)/2 };
             config.hMonitor = MonitorFromPoint(ptCenter, MONITOR_DEFAULTTONEAREST);

             // Fix: Enforce EVEN dimensions for H.264 Alignment (Fixes "Skewed" / "Inverted Slant" Video)
             int rw = config.regionRect.right - config.regionRect.left;
             int rh = config.regionRect.bottom - config.regionRect.top;
             if (rw % 2 != 0) rw--;
             if (rh % 2 != 0) rh--;
             config.regionRect.right = config.regionRect.left + rw;
             config.regionRect.bottom = config.regionRect.top + rh;
             
             if (RecordingConfigDialog::Show(m_hwnd, config)) {
                 if (g_recorder.Start(config)) {
                     // Create Toolbar if not exists
                     if (!g_pRecToolbar) {
                          g_pRecToolbar = new RecordingToolbar(m_hInstance);
                          g_pRecToolbar->Create();
                     }
                     if (g_pRecToolbar) {
                          g_pRecToolbar->SetCallbacks(
                              [](){ g_recorder.Pause(); if(g_pRecToolbar) g_pRecToolbar->SetPaused(true); },
                              [](){ g_recorder.Resume(); if(g_pRecToolbar) g_pRecToolbar->SetPaused(false); },
                              [](){ 
                                  g_recorder.Stop(); 
                                  if(g_pRecToolbar) { g_pRecToolbar->Hide(); }
                                  if(g_pOverlay) { g_pOverlay->UpdateOverlayForRecording(false, {0}); g_pOverlay->Hide(); } // Reset Dimmer
                              }
                          );
                          g_pRecToolbar->SetPaused(false);

                          UINT monDpi = DpiHelper::GetMonitorDpi(config.hMonitor);
                          int desiredCenterX = (config.regionRect.left + config.regionRect.right) / 2;
                          int desiredTopY = config.regionRect.top - DpiHelper::Scale(56, monDpi);
                          g_pRecToolbar->PositionOnMonitor(config.hMonitor, desiredCenterX, desiredTopY);

                          g_pRecToolbar->Show();
                     }
                     
                     // Hide(); // OLD: Hide Overlay completely
                     
                     // NEW: Show Dimmer!
                     UpdateOverlayForRecording(true, config.regionRect);
                     return;
                 }
             }
             // Cancelled or Failed
             Hide();
             return;
        }

        InvalidateRect(m_hwnd, NULL, FALSE);
    } else if (m_currentShape) {
        // Finish shapes
        if (m_currentTool == TOOL_RECT) {
            ShapeRect* s = dynamic_cast<ShapeRect*>(m_currentShape);
             if (s->rect.Width < 0) { s->rect.X += s->rect.Width; s->rect.Width *= -1; }
             if (s->rect.Height < 0) { s->rect.Y += s->rect.Height; s->rect.Height *= -1; }
        } else if (m_currentTool == TOOL_CIRCLE) {
            ShapeCircle* s = dynamic_cast<ShapeCircle*>(m_currentShape);
             if (s->rect.Width < 0) { s->rect.X += s->rect.Width; s->rect.Width *= -1; }
             if (s->rect.Height < 0) { s->rect.Y += s->rect.Height; s->rect.Height *= -1; }
        }
        m_shapes.push_back(m_currentShape);
        m_currentShape = NULL;
        InvalidateRect(m_hwnd, NULL, FALSE);
    }
}

void OverlayWindow::OnKeyDown(UINT vkCode) {
    if (vkCode == VK_ESCAPE) {
        Hide();
        return;
    }

    // Ctrl+Z for Undo (move into redo stack)
    if (vkCode == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        if (!m_shapes.empty()) {
            m_redoShapes.push_back(m_shapes.back());
            m_shapes.pop_back();
            if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
            InvalidateRect(m_hwnd, NULL, FALSE);
        }
        return;
    }

    // Ctrl+Y for Redo
    if (vkCode == 'Y' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        if (!m_redoShapes.empty()) {
            m_shapes.push_back(m_redoShapes.back());
            m_redoShapes.pop_back();
            if (m_hbmCachedBackground) { DeleteObject(m_hbmCachedBackground); m_hbmCachedBackground = NULL; }
            InvalidateRect(m_hwnd, NULL, FALSE);
        }
        return;
    }
}

// --- Tray Icon Helpers ---

// Forward Declaration
Gdiplus::Image* LoadImageFromResource(HINSTANCE hInstance, UINT resId, const WCHAR* type);

void InitTrayIcon(HWND hwnd, HINSTANCE hInstance) {
    nid.cbSize = sizeof(NOTIFYICONDATA);
    nid.hWnd = hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    
    // Load Camera Icon from Resource
    Gdiplus::Image* pImg = LoadImageFromResource(hInstance, IDR_PNG_SYS_CAMERA, RT_RCDATA);
    if (pImg) {
        Gdiplus::Bitmap* pBmp = static_cast<Gdiplus::Bitmap*>(pImg);
        HICON hIcon = NULL;
        pBmp->GetHICON(&hIcon);
        nid.hIcon = hIcon;
        delete pImg; // We only need the HICON
    } else {
        nid.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    }

    wcscpy_s(nid.szTip, L"Gravity Screen Tool");
    Shell_NotifyIcon(NIM_ADD, &nid);
}

void RemoveTrayIcon() {
    Shell_NotifyIcon(NIM_DELETE, &nid);
    if (nid.hIcon) {
        DestroyIcon(nid.hIcon);
        nid.hIcon = NULL;
    }
}

// --- Main Entry Point ---

LRESULT CALLBACK MainWindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR pCmdLine, int nCmdShow)
{
    DpiHelper::EnablePerMonitorDpiAwareness();

    HANDLE hSingleInstanceMutex = CreateMutexW(NULL, TRUE, L"Local\\GravityScreenSnapTool_SingleInstance");
    if (hSingleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hExisting = FindWindowW(L"GravityScreenCaptureHost", NULL);
        if (hExisting) {
            ShowWindow(hExisting, SW_SHOW);
            SetWindowPos(hExisting, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(hExisting);
        }
        CloseHandle(hSingleInstanceMutex);
        return 0;
    }

    GdiplusStartupInput gdiplusStartupInput;
    Status status = GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);
    if (status != Ok) {
        if (hSingleInstanceMutex) CloseHandle(hSingleInstanceMutex);
        return -1;
    }

    // Init Common Controls for Tooltips
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icex);

    g_pOverlay = new OverlayWindow(hInstance);
    if (!g_pOverlay->Create()) return -1;

    const wchar_t CLASS_NAME[] = L"GravityScreenCaptureHost";
    WNDCLASS wc = { };
    wc.lpfnWndProc = MainWindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_APP_ICON));
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW+1); 
    RegisterClass(&wc);

    // Initial Toolbar Window: 50% small mode by default (or 100% mode) + dual drag grips
    POINT ptCursor = { 0, 0 };
    GetCursorPos(&ptCursor);
    HMONITOR hMon = MonitorFromPoint(ptCursor, MONITOR_DEFAULTTONEAREST);
    UINT monDpi = DpiHelper::GetMonitorDpi(hMon);

    int cellSz = DpiHelper::Scale(g_smallToolbarMode ? 26 : 52, monDpi);
    int gripW = DpiHelper::Scale(g_smallToolbarMode ? 9 : 12, monDpi);
    int tbW = gripW * 2 + cellSz * 7;
    int tbH = cellSz;
    int tbX = 0;
    int tbY = 0;

    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfo(hMon, &mi)) {
        tbX = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - tbW) / 2;
        tbY = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - tbH) / 2;
    } else {
        int scrW = GetSystemMetrics(SM_CXSCREEN);
        int scrH = GetSystemMetrics(SM_CYSCREEN);
        tbX = (scrW - tbW) / 2;
        tbY = (scrH - tbH) / 2;
    }

    HWND hwnd = CreateWindowEx(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, CLASS_NAME, L"Gravity Toolbar", WS_POPUP | WS_VISIBLE,
        tbX, tbY, tbW, tbH,
        NULL, NULL, hInstance, NULL
    );
    if (hwnd) {
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    }


    if (hwnd == NULL) return 1;

    InitTrayIcon(hwnd, hInstance);

    g_pOverlay->SetMainWindow(hwnd);

    g_pCountdown = new CountdownOverlay(hInstance);
    if (!g_pCountdown->Create()) return -1;
    
    // Register Hotkeys
    RegisterHotKey(hwnd, 1, MOD_ALT | MOD_NOREPEAT, '1'); // Capture Region
    RegisterHotKey(hwnd, 2, MOD_ALT | MOD_NOREPEAT, '2'); // Capture Fullscreen

    // ShowWindow(hwnd, SW_SHOW); // Already WS_VISIBLE
    UpdateWindow(hwnd);


    MSG msg = { };
    while (GetMessage(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    g_recorder.Stop();
    delete g_pRecToolbar;
    g_pRecToolbar = nullptr;
    delete g_pCountdown;
    g_pCountdown = nullptr;
    delete g_pOverlay;
    GdiplusShutdown(gdiplusToken);
    if (hSingleInstanceMutex) CloseHandle(hSingleInstanceMutex);
    return 0;
}

// Helper to Load PNG from Resource (RCDATA)
// Helper to Load PNG from Resource (RCDATA)
// Forward Declaration needed if used before definition?
// Just moving the definition earlier or adding prototype is better, 
// Helper to Load PNG from Resource (RCDATA)
Gdiplus::Image* LoadImageFromResource(HINSTANCE hInstance, UINT resId, const WCHAR* type) {
    HRSRC hRes = FindResource(hInstance, MAKEINTRESOURCE(resId), type);
    if (!hRes) return nullptr;

    DWORD size = SizeofResource(hInstance, hRes);
    HGLOBAL hMem = LoadResource(hInstance, hRes);
    if (!hMem) return nullptr;

    void* pData = LockResource(hMem);
    if (!pData) return nullptr;

    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hGlobal) return nullptr;

    void* pDest = GlobalLock(hGlobal);
    if (pDest) {
        memcpy(pDest, pData, size);
        GlobalUnlock(hGlobal);
    } else {
        GlobalFree(hGlobal);
        return nullptr;
    }

    IStream* pStream = nullptr;
    if (CreateStreamOnHGlobal(hGlobal, TRUE, &pStream) != S_OK) {
        GlobalFree(hGlobal);
        return nullptr;
    }

    Gdiplus::Image* pImage = Gdiplus::Image::FromStream(pStream);
    pStream->Release(); 
    // Note: Do not free hGlobal; IStream takes ownership with TRUE flag? 
    // Actually Gdiplus expects stream to stay alive?
    // CreateStreamOnHGlobal(..., TRUE, ...) means Release() will free hGlobal.
    return pImage;
}

void LoadToolbarIcons(HINSTANCE hInstance) {
    // Clear old if any
    for (auto img : g_toolbarIcons) delete img;
    g_toolbarIcons.clear();

    // Order: 
    // 0: Region (Tree) [Was Frame]
    // 1: Full (Frame) [Was Tree]
    // 2: Delay Region (Sel Clock) [Was Clock]
    // 3: Delay Full (Clock) [Was Sel Clock]
    // 4: Rec Region (Sel Camera)
    // 5: Rec Full (Camera)
    // 6: Close (Pencils)
    
    // Swapped Frame/Tree, Clock/SelClock, and Camera/SelCamera as per user request
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_TREE, RT_RCDATA));      // 0
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_FRAME, RT_RCDATA));     // 1
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_SEL_CLOCK, RT_RCDATA)); // 2
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_CLOCK, RT_RCDATA));     // 3
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_SEL_CAMERA, RT_RCDATA));// 4
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_CAMERA, RT_RCDATA));    // 5
    g_toolbarIcons.push_back(LoadImageFromResource(hInstance, IDR_PNG_PENCILS, RT_RCDATA));   // 6
    if (g_miniDockIcon) delete g_miniDockIcon;
    g_miniDockIcon = LoadImageFromResource(hInstance, IDR_PNG_SYS_CAMERA, RT_RCDATA);
}

struct MainToolbarLayout {
    int gripW;
    int cellSize;
    int btnLeft;
    int btnRight;
    int totalW;
    int totalH;
    int miniW;
    int miniH;
};

MainToolbarLayout GetMainToolbarLayout(UINT dpi) {
    MainToolbarLayout l = {};
    l.cellSize = DpiHelper::Scale(g_smallToolbarMode ? 26 : 52, dpi);
    l.gripW = DpiHelper::Scale(g_smallToolbarMode ? 9 : 12, dpi);
    l.btnLeft = l.gripW;
    l.btnRight = l.gripW + l.cellSize * 7;
    l.totalW = l.gripW * 2 + l.cellSize * 7;
    l.totalH = l.cellSize;
    l.miniW = DpiHelper::Scale(g_smallToolbarMode ? 30 : 36, dpi);
    l.miniH = DpiHelper::Scale(g_smallToolbarMode ? 26 : 32, dpi);
    return l;
}

// Returns: -1 none, -2 left grip, -3 right grip, 0..6 button index
int HitTestMainToolbar(int x, int y, int clientW, int clientH, UINT dpi) {
    if (x < 0 || x >= clientW || y < 0 || y >= clientH) return -1;
    if (g_isCollapsedToIcon) return -1;
    MainToolbarLayout l = GetMainToolbarLayout(dpi);
    int gripW = (std::min)(l.gripW, clientW / 4);
    int btnSpan = clientW - gripW * 2;
    if (x < gripW) return -2;
    if (x >= gripW + btnSpan) return -3;
    if (btnSpan <= 0) return -1;
    int idx = ((x - gripW) * 7) / btnSpan;
    if (idx < 0) idx = 0;
    if (idx > 6) idx = 6;
    return idx;
}

void UpdateMainToolbarTooltips(HWND hwnd, bool isCreate) {
    HWND hTooltip = (HWND)GetProp(hwnd, L"HTOOLTIP");
    if (!hTooltip) return;

    RECT rc = { 0 };
    GetClientRect(hwnd, &rc);
    int totalW = rc.right;
    int h = rc.bottom;
    if (totalW <= 0 || h <= 0) return;

    HINSTANCE hInst = (HINSTANCE)GetWindowLongPtr(hwnd, GWLP_HINSTANCE);
    if (!isCreate) {
        for (int i = 0; i < 9; ++i) {
            TOOLINFO ti = { 0 };
            ti.cbSize = sizeof(TOOLINFO);
            ti.hwnd = hwnd;
            ti.uId = i;
            SendMessage(hTooltip, TTM_DELTOOL, 0, (LPARAM)&ti);
        }
    }

    if (g_isCollapsedToIcon) {
        TOOLINFO ti = { 0 };
        ti.cbSize = sizeof(TOOLINFO);
        ti.uFlags = TTF_SUBCLASS;
        ti.hwnd = hwnd;
        ti.hinst = hInst;
        ti.uId = 0;
        ti.lpszText = (LPWSTR)L"展開工具列";
        ti.rect = { 0, 0, totalW, h };
        SendMessage(hTooltip, TTM_ADDTOOL, 0, (LPARAM)&ti);
        return;
    }

    const wchar_t* toolTexts[] = {
        L"區域截圖",      // 0: Region
        L"螢幕截圖",      // 1: Full
        L"倒數截圖（區）", // 2: Delay Region
        L"倒數截圖（全）", // 3: Delay Full
        L"區域錄影",      // 4: Rec Region
        L"螢幕錄影",      // 5: Rec Full
        L"關閉",          // 6: Close
        L"移動工具列",    // 7: Left Grip
        L"移動工具列"     // 8: Right Grip
    };

    UINT dpi = DpiHelper::GetWindowDpi(hwnd);
    MainToolbarLayout l = GetMainToolbarLayout(dpi);
    int gripW = (std::min)(l.gripW, totalW / 4);
    int btnSpan = totalW - gripW * 2;
    const int btnCount = 7;

    for (int i = 0; i < btnCount; i++) {
        TOOLINFO ti = { 0 };
        ti.cbSize = sizeof(TOOLINFO);
        ti.uFlags = TTF_SUBCLASS;
        ti.hwnd = hwnd;
        ti.hinst = hInst;
        ti.uId = i;
        ti.lpszText = (LPWSTR)toolTexts[i];
        ti.rect.left = gripW + (i * btnSpan) / btnCount;
        ti.rect.top = 0;
        ti.rect.right = gripW + ((i + 1) * btnSpan) / btnCount;
        ti.rect.bottom = h;
        SendMessage(hTooltip, TTM_ADDTOOL, 0, (LPARAM)&ti);
    }

    TOOLINFO tiLeft = { 0 };
    tiLeft.cbSize = sizeof(TOOLINFO);
    tiLeft.uFlags = TTF_SUBCLASS;
    tiLeft.hwnd = hwnd;
    tiLeft.hinst = hInst;
    tiLeft.uId = 7;
    tiLeft.lpszText = (LPWSTR)toolTexts[7];
    tiLeft.rect = { 0, 0, gripW, h };
    SendMessage(hTooltip, TTM_ADDTOOL, 0, (LPARAM)&tiLeft);

    TOOLINFO tiRight = { 0 };
    tiRight.cbSize = sizeof(TOOLINFO);
    tiRight.uFlags = TTF_SUBCLASS;
    tiRight.hwnd = hwnd;
    tiRight.hinst = hInst;
    tiRight.uId = 8;
    tiRight.lpszText = (LPWSTR)toolTexts[8];
    tiRight.rect = { gripW + btnSpan, 0, totalW, h };
    SendMessage(hTooltip, TTM_ADDTOOL, 0, (LPARAM)&tiRight);
}

void ApplyMainToolbarSize(HWND hwnd, bool keepCenter, bool snapToWorkTop) {
    if (!hwnd || !IsWindow(hwnd)) return;
    RECT rcWin = { 0 };
    GetWindowRect(hwnd, &rcWin);
    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);
    MainToolbarLayout l = GetMainToolbarLayout(dpi);

    int newW = g_isCollapsedToIcon ? l.miniW : l.totalW;
    int newH = g_isCollapsedToIcon ? l.miniH : l.totalH;

    MONITORINFO mi = { sizeof(mi) };
    RECT rcWork = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (GetMonitorInfo(hMon, &mi)) rcWork = mi.rcWork;

    int newX = rcWin.left;
    int newY = rcWin.top;
    if (keepCenter) {
        int cx = (rcWin.left + rcWin.right) / 2;
        int cy = (rcWin.top + rcWin.bottom) / 2;
        newX = cx - newW / 2;
        newY = cy - newH / 2;
    }
    if (snapToWorkTop) {
        newY = rcWork.top;
    }

    if (newX + newW > rcWork.right) newX = rcWork.right - newW;
    if (newY + newH > rcWork.bottom) newY = rcWork.bottom - newH;
    if (newX < rcWork.left) newX = rcWork.left;
    if (newY < rcWork.top) newY = rcWork.top;

    SetWindowPos(hwnd, HWND_TOPMOST, newX, newY, newW, newH, SWP_NOACTIVATE);
    SetLayeredWindowAttributes(hwnd, 0, g_isCollapsedToIcon ? (BYTE)153 : (BYTE)255, LWA_ALPHA);
    UpdateMainToolbarTooltips(hwnd, false);
    InvalidateRect(hwnd, NULL, FALSE);
}

LRESULT CALLBACK MainWindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp)
{
    static int s_hoveredBtn = -1; // -1 none, -2 left grip, -3 right grip, 0..6 btn
    static bool s_tracking = false;

    switch (uMsg)
    {
    case WM_DPICHANGED:
        {
            const RECT* prcNew = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, NULL,
                prcNew->left, prcNew->top,
                prcNew->right - prcNew->left,
                prcNew->bottom - prcNew->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            UpdateMainToolbarTooltips(hwnd, false);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_SIZE:
        UpdateMainToolbarTooltips(hwnd, false);
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && !g_isCollapsedToIcon && (s_hoveredBtn == -2 || s_hoveredBtn == -3)) {
            SetCursor(LoadCursor(NULL, IDC_SIZEALL));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE:
        {
            KillTimer(hwnd, IDT_TOOLBAR_COLLAPSE);
            if (!s_tracking) {
                TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                s_tracking = true;
            }

            if (g_isCollapsedToIcon) {
                g_isCollapsedToIcon = false;
                ApplyMainToolbarSize(hwnd, true, g_isTopDocked);
            }

            RECT rc;
            GetClientRect(hwnd, &rc);
            POINT ptClient;
            GetCursorPos(&ptClient);
            ScreenToClient(hwnd, &ptClient);
            UINT dpi = DpiHelper::GetWindowDpi(hwnd);
            int idx = HitTestMainToolbar(ptClient.x, ptClient.y, rc.right, rc.bottom, dpi);

            if (idx != s_hoveredBtn) {
                s_hoveredBtn = idx;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            
            // DRAG LOGIC (Merged)
            if (GetCapture() == hwnd) {
                POINT ptCur;
                GetCursorPos(&ptCur);
                
                long long data = GetWindowLongPtr(hwnd, GWLP_USERDATA);
                int startX = (int)(data & 0xFFFFFFFF);
                int startY = (int)(data >> 32);
                
                int dx = abs(ptCur.x - startX);
                int dy = abs(ptCur.y - startY);

                int cxDrag = DpiHelper::Scale(4, dpi);
                int cyDrag = DpiHelper::Scale(4, dpi);
                HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
                if (hUser32) {
                    using GetSystemMetricsForDpiFn = int(WINAPI*)(int, UINT);
                    auto pGetSysDpi = reinterpret_cast<GetSystemMetricsForDpiFn>(
                        GetProcAddress(hUser32, "GetSystemMetricsForDpi"));
                    if (pGetSysDpi) {
                        cxDrag = pGetSysDpi(SM_CXDRAG, dpi);
                        cyDrag = pGetSysDpi(SM_CYDRAG, dpi);
                    }
                }
                
                if (dx > cxDrag || dy > cyDrag) {
                    ReleaseCapture();
                    SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
        }
        break;

    case WM_MOUSELEAVE:
        {
             s_tracking = false;
             s_hoveredBtn = -1;
             InvalidateRect(hwnd, NULL, FALSE);
             if (g_autoDockTop && g_isTopDocked && !g_isCollapsedToIcon) {
                 SetTimer(hwnd, IDT_TOOLBAR_COLLAPSE, 420, NULL);
             }
        }
        break;

    case WM_EXITSIZEMOVE:
        {
            RECT rcWin = { 0 };
            GetWindowRect(hwnd, &rcWin);
            HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            UINT dpi = DpiHelper::GetMonitorDpi(hMon);
            MONITORINFO mi = { sizeof(mi) };
            RECT rcWork = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            if (GetMonitorInfo(hMon, &mi)) rcWork = mi.rcWork;

            int dockThresh = DpiHelper::Scale(12, dpi);
            if (g_autoDockTop && rcWin.top <= rcWork.top + dockThresh) {
                g_isTopDocked = true;
                g_isCollapsedToIcon = false;
                SetWindowPos(hwnd, HWND_TOPMOST, rcWin.left, rcWork.top, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                POINT pt;
                GetCursorPos(&pt);
                RECT rcNew = { 0 };
                GetWindowRect(hwnd, &rcNew);
                if (!PtInRect(&rcNew, pt)) {
                    SetTimer(hwnd, IDT_TOOLBAR_COLLAPSE, 380, NULL);
                }
            } else {
                g_isTopDocked = false;
                g_isCollapsedToIcon = false;
                KillTimer(hwnd, IDT_TOOLBAR_COLLAPSE);
            }
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;

    case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (rc.right <= 0 || rc.bottom <= 0) {
                EndPaint(hwnd, &ps);
                return 0;
            }

            UINT dpi = DpiHelper::GetWindowDpi(hwnd);
            
            // Double buffer for toolbar
            HDC hdcMem = CreateCompatibleDC(hdc);
            HBITMAP hbmMem = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbmMem);
            
            // Background
            HBRUSH bgBrush = CreateSolidBrush(RGB(252, 252, 254));
            FillRect(hdcMem, &rc, bgBrush);
            DeleteObject(bgBrush);
            
            // Draw Border
            HBRUSH borderBrush = CreateSolidBrush(RGB(212, 218, 226));
            FrameRect(hdcMem, &rc, borderBrush);
            DeleteObject(borderBrush);

            Graphics g(hdcMem);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

            if (g_isCollapsedToIcon) {
                int pad = DpiHelper::Scale(3, dpi);
                int iconSz = (std::max)(8, (int)(std::min)(rc.right, rc.bottom) - pad * 2);
                RectF dest((REAL)(rc.right - iconSz) * 0.5f, (REAL)(rc.bottom - iconSz) * 0.5f, (REAL)iconSz, (REAL)iconSz);
                if (g_miniDockIcon) {
                    g.DrawImage(g_miniDockIcon, dest);
                }
                // Subtle top-dock indicator bar at bottom center
                REAL barW = DpiHelper::ScaleF(10.0f, dpi);
                REAL barH = DpiHelper::ScaleF(2.0f, dpi);
                SolidBrush indBrush(Color(180, 0, 120, 212));
                g.FillRectangle(&indBrush, ((REAL)rc.right - barW) * 0.5f, (REAL)rc.bottom - barH - 1.0f, barW, barH);
            } else {
                // Draw 7 Buttons inside [gripW .. rc.right - gripW] + Left/Right mini drag grips
                MainToolbarLayout l = GetMainToolbarLayout(dpi);
                int gripW = (std::min)(l.gripW, (int)rc.right / 4);
                int btnSpan = rc.right - gripW * 2;
                int btnCount = 7;
                int btnH = rc.bottom;

                int pad = DpiHelper::Scale(g_smallToolbarMode ? 1 : 2, dpi);
                int sepPad = DpiHelper::Scale(g_smallToolbarMode ? 4 : 8, dpi);
                float cornerRadius = DpiHelper::ScaleF(g_smallToolbarMode ? 3.5f : 6.0f, dpi);
                float sepWidth = DpiHelper::ScaleF(1.0f, dpi);
                float hoverBorderW = DpiHelper::ScaleF(g_smallToolbarMode ? 1.2f : 1.8f, dpi);

                auto DrawGrip = [&](int gx, int gw, bool hovered) {
                    if (gw <= 2) return;
                    if (hovered) {
                        SolidBrush gHover(Color(28, 0, 120, 212));
                        g.FillRectangle(&gHover, gx + 1, 1, gw - 2, btnH - 2);
                    }
                    float dotR = DpiHelper::ScaleF(g_smallToolbarMode ? 0.9f : 1.3f, dpi);
                    float dotGap = DpiHelper::ScaleF(g_smallToolbarMode ? 3.6f : 5.5f, dpi);
                    float cx = (REAL)gx + (REAL)gw * 0.5f;
                    float cy = (REAL)btnH * 0.5f;
                    SolidBrush dotBrush(hovered ? Color(230, 0, 103, 192) : Color(190, 156, 166, 182));
                    for (int row = -1; row <= 1; ++row) {
                        g.FillEllipse(&dotBrush, cx - dotR, cy + row * dotGap - dotR, dotR * 2.0f, dotR * 2.0f);
                    }
                };

                DrawGrip(0, gripW, s_hoveredBtn == -2);
                DrawGrip(gripW + btnSpan, gripW, s_hoveredBtn == -3);

                auto DrawIcon = [&](int index) {
                    int x = gripW + (index * btnSpan) / btnCount;
                    int nextX = gripW + ((index + 1) * btnSpan) / btnCount;
                    int btnW = nextX - x;
                    int cx = x + btnW / 2;
                    int cy = btnH / 2;

                    int iconSize = (std::min)(btnW - pad * 2, btnH - pad * 2);
                    if (iconSize < 1) iconSize = 1;
                    RectF destRect((REAL)(cx - iconSize / 2), (REAL)(cy - iconSize / 2),
                                   (REAL)iconSize, (REAL)iconSize);

                    if (index < (int)g_toolbarIcons.size() && g_toolbarIcons[index] != nullptr) {
                        Gdiplus::Image* pImg = g_toolbarIcons[index];
                        REAL imgW = (REAL)pImg->GetWidth();
                        REAL imgH = (REAL)pImg->GetHeight();
                        if (imgW > 0.0f && imgH > 0.0f) {
                            GraphicsPath clipPath;
                            AddRoundedRectPath(clipPath, destRect, cornerRadius);
                            g.SetClip(&clipPath, CombineModeReplace);

                            REAL trimX = imgW * 0.06f;
                            REAL trimY = imgH * 0.06f;
                            REAL trimW = imgW * 0.88f;
                            REAL trimH = imgH * 0.88f;
                            g.DrawImage(pImg, destRect, trimX, trimY, trimW, trimH, UnitPixel);
                            g.ResetClip();
                        }
                    }

                    if (index == 2 || index == 4 || index == 6) {
                         Pen sepPen(Color(255, 224, 228, 235), sepWidth);
                         g.DrawLine(&sepPen, x, sepPad, x, btnH - sepPad);
                    }

                    if (index == s_hoveredBtn) {
                        SolidBrush hoverTint(index == 6 ? Color(48, 232, 17, 35) : Color(36, 0, 120, 212));
                        FillRoundedRect(g, &hoverTint, destRect, cornerRadius);
                        Pen hoverBorder(index == 6 ? Color(220, 232, 17, 35) : Color(200, 0, 120, 212), hoverBorderW);
                        DrawRoundedRect(g, &hoverBorder, destRect, cornerRadius);
                    }
                };
                
                for(int i=0; i<btnCount; ++i) DrawIcon(i);
            }
            
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, hdcMem, 0, 0, SRCCOPY);
            
            SelectObject(hdcMem, hbmOld);
            DeleteObject(hbmMem);
            DeleteDC(hdcMem);
            EndPaint(hwnd, &ps);
        }
        return 0;
        
    case WM_LBUTTONDOWN:
        {
             KillTimer(hwnd, IDT_TOOLBAR_COLLAPSE);
             if (g_isCollapsedToIcon) {
                 g_isCollapsedToIcon = false;
                 ApplyMainToolbarSize(hwnd, true, g_isTopDocked);
                 return 0;
             }
             RECT rc;
             GetClientRect(hwnd, &rc);
             UINT dpi = DpiHelper::GetWindowDpi(hwnd);
             int hit = HitTestMainToolbar(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), rc.right, rc.bottom, dpi);
             if (hit == -2 || hit == -3) {
                 SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                 return 0;
             }

             static POINT s_ptLast;
             GetCursorPos(&s_ptLast);
             SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)(s_ptLast.x | ((long long)s_ptLast.y << 32))); 
             SetCapture(hwnd);
        }
        return 0;

    case WM_LBUTTONUP:
        {
            if (GetCapture() == hwnd) {
                ReleaseCapture();
                
                int x = GET_X_LPARAM(lp);
                int y = GET_Y_LPARAM(lp);
                RECT rc;
                GetClientRect(hwnd, &rc);
                UINT dpi = DpiHelper::GetWindowDpi(hwnd);
                int index = HitTestMainToolbar(x, y, rc.right, rc.bottom, dpi);
                
                if (index == 0) { // Region
                     ShowWindow(hwnd, SW_HIDE);
                     if (g_pOverlay) g_pOverlay->Show();
                } else if (index == 1) { // Fullscreen
                     ShowWindow(hwnd, SW_HIDE);
                     if (g_pOverlay) g_pOverlay->StartFullscreen();
                } else if (index == 2) { // Delay Region
                    int sec = 3;
                    if (DelayDialog::Show(hwnd, sec)) {
                        HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                        ShowWindow(hwnd, SW_HIDE);
                        if (g_pCountdown) {
                            g_pCountdown->Start(sec, L"區域截圖", hMon,
                                []() { if (g_pOverlay) g_pOverlay->Show(); },
                                [hwnd]() { ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd); });
                        }
                    }
                } else if (index == 3) { // Delay Fullscreen
                    int sec = 3;
                    if (DelayDialog::Show(hwnd, sec)) {
                        HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                        ShowWindow(hwnd, SW_HIDE);
                        if (g_pCountdown) {
                            g_pCountdown->Start(sec, L"螢幕截圖", hMon,
                                []() { if (g_pOverlay) g_pOverlay->StartFullscreen(); },
                                [hwnd]() { ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd); });
                        }
                    }
                } else if (index == 4) { // Record Region
                     ShowWindow(hwnd, SW_HIDE);
                     if (g_pOverlay) g_pOverlay->StartRecordingSelection();
                } else if (index == 5) { // Record Fullscreen
                    // Init selection logic
                    ShowWindow(hwnd, SW_HIDE);
                    if (g_pOverlay) g_pOverlay->StartRecordingFullscreenSelection();
                } else if (index == 6) { // Close
                     ShowWindow(hwnd, SW_HIDE);
                }
            }
        }
        return 0;



    case WM_TIMER:
        if (wp == 1003) { // Recording Update
             if (g_pRecToolbar && g_recorder.IsRecording()) {
                 g_pRecToolbar->UpdateStatus(g_recorder.GetDurationMs(), g_recorder.GetFileSize());
             }
        } else if (wp == IDT_TOOLBAR_COLLAPSE) {
             KillTimer(hwnd, IDT_TOOLBAR_COLLAPSE);
             if (g_autoDockTop && g_isTopDocked && !g_isCollapsedToIcon && IsWindowVisible(hwnd) && GetCapture() != hwnd) {
                 POINT pt;
                 GetCursorPos(&pt);
                 RECT rcWin = { 0 };
                 GetWindowRect(hwnd, &rcWin);
                 if (!PtInRect(&rcWin, pt)) {
                     g_isCollapsedToIcon = true;
                     ApplyMainToolbarSize(hwnd, true, true);
                 }
             }
        }
        return 0;

    case WM_CREATE:
        LoadToolbarIcons(((LPCREATESTRUCT)lp)->hInstance);
        SetTimer(hwnd, 1003, 500, NULL);
        
        // Create Tooltip
        {
            HWND hTooltip = CreateWindowEx(
                WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL, 
                WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                hwnd, NULL, ((LPCREATESTRUCT)lp)->hInstance, NULL
            );

            if (hTooltip) {
                SetWindowPos(hTooltip, HWND_TOPMOST, 0, 0, 0, 0, 
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                SetProp(hwnd, L"HTOOLTIP", hTooltip);
                UpdateMainToolbarTooltips(hwnd, true);
            }
        }
        return 0;

    case WM_TRAYICON:
        if (lp == WM_LBUTTONDBLCLK) {
            if (g_isCollapsedToIcon) {
                g_isCollapsedToIcon = false;
                ApplyMainToolbarSize(hwnd, true, g_isTopDocked);
            }
            ShowWindow(hwnd, SW_SHOW);
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(hwnd);
            if (g_autoDockTop && g_isTopDocked) {
                SetTimer(hwnd, IDT_TOOLBAR_COLLAPSE, 1200, NULL);
            }
        } else if (lp == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd); 
            
            HMENU hMenu = CreatePopupMenu();
            AppendMenu(hMenu, MF_STRING, ID_CTX_SHOW, L"Show Toolbar");
            AppendMenu(hMenu, MF_STRING | (g_smallToolbarMode ? MF_CHECKED : 0), ID_CTX_SMALL_ICONS, L"小圖示模式 (50%)");
            AppendMenu(hMenu, MF_STRING | (g_autoDockTop ? MF_CHECKED : 0), ID_CTX_AUTO_DOCK_TOP, L"靠頂自動收合");
            if (PinnedWindowManager::Count() > 0) {
                AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
                AppendMenu(hMenu, MF_STRING, ID_CTX_PIN_SHOW, L"顯示所有釘選視窗");
                AppendMenu(hMenu, MF_STRING, ID_CTX_PIN_HIDE, L"隱藏所有釘選視窗");
                if (PinnedWindowManager::HasClickThrough()) {
                    AppendMenu(hMenu, MF_STRING, ID_CTX_PIN_UNCLICK, L"解除所有滑鼠穿透");
                }
                AppendMenu(hMenu, MF_STRING, ID_CTX_PIN_CLOSE_ALL, L"關閉所有釘選視窗");
            }
            AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenu(hMenu, MF_STRING, ID_CTX_ABOUT, L"About");
            AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenu(hMenu, MF_STRING, ID_CTX_EXIT, L"Exit");
            
            TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(hMenu);
        }
        return 0;

    case WM_COMMAND:
        {
            int wmId = LOWORD(wp);
            switch (wmId) {
            case ID_CTX_SHOW:
                if (g_isCollapsedToIcon) {
                    g_isCollapsedToIcon = false;
                    ApplyMainToolbarSize(hwnd, true, g_isTopDocked);
                }
                ShowWindow(hwnd, SW_SHOW);
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
                SetForegroundWindow(hwnd);
                if (g_autoDockTop && g_isTopDocked) {
                    SetTimer(hwnd, IDT_TOOLBAR_COLLAPSE, 1200, NULL);
                }
                break;
            case ID_CTX_SMALL_ICONS:
                g_smallToolbarMode = !g_smallToolbarMode;
                ApplyMainToolbarSize(hwnd, true, g_isTopDocked);
                break;
            case ID_CTX_AUTO_DOCK_TOP:
                g_autoDockTop = !g_autoDockTop;
                if (!g_autoDockTop) {
                    KillTimer(hwnd, IDT_TOOLBAR_COLLAPSE);
                    g_isTopDocked = false;
                    if (g_isCollapsedToIcon) {
                        g_isCollapsedToIcon = false;
                        ApplyMainToolbarSize(hwnd, true, false);
                    }
                } else {
                    RECT rcWin = { 0 };
                    GetWindowRect(hwnd, &rcWin);
                    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    UINT dpi = DpiHelper::GetMonitorDpi(hMon);
                    MONITORINFO mi = { sizeof(mi) };
                    if (GetMonitorInfo(hMon, &mi) && rcWin.top <= mi.rcWork.top + DpiHelper::Scale(12, dpi)) {
                        g_isTopDocked = true;
                        SetTimer(hwnd, IDT_TOOLBAR_COLLAPSE, 600, NULL);
                    }
                }
                break;
            case ID_CTX_PIN_SHOW:
                PinnedWindowManager::ShowAll(true);
                break;
            case ID_CTX_PIN_HIDE:
                PinnedWindowManager::ShowAll(false);
                break;
            case ID_CTX_PIN_UNCLICK:
                PinnedWindowManager::DisableAllClickThrough();
                break;
            case ID_CTX_PIN_CLOSE_ALL:
                PinnedWindowManager::CloseAll();
                break;
            case ID_CTX_ABOUT:
                MessageBox(hwnd, L"Gravity Screen Tool v1.1", L"About", MB_OK);
                break;
            case ID_CTX_EXIT:
                PostQuitMessage(0);
                break;
            }
        }
        return 0;



    case WM_HOTKEY:
        if (wp == 1) { // Alt+1: Capture Region
             ShowWindow(hwnd, SW_HIDE);
             if (g_pOverlay) g_pOverlay->Show();
        } else if (wp == 2) { // Alt+2: Capture Fullscreen
             ShowWindow(hwnd, SW_HIDE);
             if (g_pOverlay) g_pOverlay->StartFullscreen();
        }
        return 0;

    case WM_DESTROY:
        PinnedWindowManager::CloseAll();
        {
            HWND hTooltip = (HWND)GetProp(hwnd, L"HTOOLTIP");
            if (hTooltip) DestroyWindow(hTooltip);
            RemoveProp(hwnd, L"HTOOLTIP");
        }
        
        for (auto img : g_toolbarIcons) delete img;
        g_toolbarIcons.clear();
        if (g_miniDockIcon) { delete g_miniDockIcon; g_miniDockIcon = nullptr; }
        
        UnregisterHotKey(hwnd, 1);
        UnregisterHotKey(hwnd, 2);
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, uMsg, wp, lp);
}
