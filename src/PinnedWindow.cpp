#include "PinnedWindow.h"
#include "DpiHelper.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>

#pragma comment(lib, "Comctl32.lib")

using namespace Gdiplus;

namespace {

constexpr UINT_PTR IDT_HUD_FADE = 2001;
constexpr UINT_PTR IDT_HOVER_LEAVE = 2002;
constexpr double kPi = 3.14159265358979323846;

enum ContextMenuId {
    ID_PIN_COPY = 3001,
    ID_PIN_SAVE,
    ID_PIN_ORIGINAL_SIZE,
    ID_PIN_ROTATE_90,
    ID_PIN_ROTATE_RESET,
    ID_PIN_ADJUST,
    ID_PIN_TOPMOST,
    ID_PIN_ALPHA_100,
    ID_PIN_ALPHA_80,
    ID_PIN_ALPHA_60,
    ID_PIN_ALPHA_40,
    ID_PIN_ALPHA_20,
    ID_PIN_CLICK_THROUGH,
    ID_PIN_SHADE,
    ID_PIN_CLOSE,
    ID_PIN_CLOSE_ALL
};

enum AdjustCtrlId {
    IDC_SLIDER_BRIGHTNESS = 4001,
    IDC_SLIDER_CONTRAST,
    IDC_SLIDER_ALPHA,
    IDC_LABEL_BRIGHTNESS,
    IDC_LABEL_CONTRAST,
    IDC_LABEL_ALPHA,
    IDC_CHECK_GRAYSCALE,
    IDC_CHECK_INVERT,
    IDC_BTN_RESET_ADJ
};

enum MicroAction {
    MICRO_COPY = 0,
    MICRO_ROTATE = 1,
    MICRO_ROTATE_RESET = 2,
    MICRO_ADJUST = 3,
    MICRO_PIN = 4,
    MICRO_CLOSE = 5
};

double NormalizeAngle(double deg) {
    double a = std::fmod(deg, 360.0);
    if (a < 0.0) a += 360.0;
    return a;
}

int GetVisibleMicroActions(int w, int h, UINT dpi, bool isRotated, MicroAction outActions[6]) {
    if (h < DpiHelper::Scale(42, dpi)) return 0;
    if (isRotated && w >= DpiHelper::Scale(170, dpi)) {
        outActions[0] = MICRO_COPY;
        outActions[1] = MICRO_ROTATE;
        outActions[2] = MICRO_ROTATE_RESET;
        outActions[3] = MICRO_ADJUST;
        outActions[4] = MICRO_PIN;
        outActions[5] = MICRO_CLOSE;
        return 6;
    }
    if (w >= DpiHelper::Scale(144, dpi)) {
        outActions[0] = MICRO_COPY;
        outActions[1] = MICRO_ROTATE;
        outActions[2] = MICRO_ADJUST;
        outActions[3] = MICRO_PIN;
        outActions[4] = MICRO_CLOSE;
        return 5;
    }
    if (w >= DpiHelper::Scale(68, dpi)) {
        outActions[0] = MICRO_COPY;
        outActions[1] = MICRO_CLOSE;
        return 2;
    }
    if (w >= DpiHelper::Scale(42, dpi)) {
        outActions[0] = MICRO_CLOSE;
        return 1;
    }
    return 0;
}

void AddRoundedRect(GraphicsPath& path, const RectF& rect, float radius) {
    float r = (std::min)(radius, (std::min)(rect.Width, rect.Height) * 0.5f);
    if (r <= 0.1f) {
        path.AddRectangle(rect);
        return;
    }
    float d = r * 2.0f;
    path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

int GetImageEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<BYTE> buf(size);
    ImageCodecInfo* pInfo = reinterpret_cast<ImageCodecInfo*>(buf.data());
    GetImageEncoders(num, size, pInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pInfo[j].MimeType, format) == 0) {
            *pClsid = pInfo[j].Clsid;
            return (int)j;
        }
    }
    return -1;
}

Gdiplus::Bitmap* CloneFromHBitmap(HBITMAP hbm) {
    if (!hbm) return nullptr;
    BITMAP bm = { 0 };
    if (!GetObject(hbm, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return nullptr;

    Gdiplus::Bitmap* temp = Gdiplus::Bitmap::FromHBITMAP(hbm, NULL);
    if (!temp) return nullptr;

    Gdiplus::Bitmap* owned = new Gdiplus::Bitmap(bm.bmWidth, bm.bmHeight, PixelFormat32bppARGB);
    if (owned->GetLastStatus() != Ok) {
        delete owned;
        delete temp;
        return nullptr;
    }
    Graphics g(owned);
    g.DrawImage(temp, 0, 0, bm.bmWidth, bm.bmHeight);
    delete temp;
    return owned;
}

struct AdjustPopupState {
    PinnedWindow* target = nullptr;
    HFONT hFont = NULL;
    HWND hSliderBright = NULL;
    HWND hSliderContrast = NULL;
    HWND hSliderAlpha = NULL;
    HWND hLblBright = NULL;
    HWND hLblContrast = NULL;
    HWND hLblAlpha = NULL;
    HWND hChkGray = NULL;
    HWND hChkInvert = NULL;
};

void UpdateAdjustLabels(AdjustPopupState* st) {
    if (!st || !st->target) return;
    wchar_t buf[32];
    swprintf_s(buf, L"%+d%%", st->target->GetBrightness());
    SetWindowTextW(st->hLblBright, buf);
    swprintf_s(buf, L"%+d%%", st->target->GetContrast());
    SetWindowTextW(st->hLblContrast, buf);
    int alphaPct = (int)std::lround((double)st->target->GetAlpha() * 100.0 / 255.0);
    swprintf_s(buf, L"%d%%", alphaPct);
    SetWindowTextW(st->hLblAlpha, buf);
}

LRESULT CALLBACK AdjustPopupProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    AdjustPopupState* st = reinterpret_cast<AdjustPopupState*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    switch (uMsg) {
    case WM_CREATE:
        {
            CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lp);
            st = reinterpret_cast<AdjustPopupState*>(cs->lpCreateParams);
            SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

            UINT dpi = DpiHelper::GetWindowDpi(hwnd);
            LOGFONTW lf = { 0 };
            lf.lfHeight = -DpiHelper::Scale(13, dpi);
            lf.lfWeight = FW_NORMAL;
            wcscpy_s(lf.lfFaceName, L"Segoe UI");
            st->hFont = CreateFontIndirectW(&lf);

            auto MakeLabel = [&](const wchar_t* text, int x, int y, int w, int h, int id) -> HWND {
                HWND ctrl = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE,
                    DpiHelper::Scale(x, dpi), DpiHelper::Scale(y, dpi),
                    DpiHelper::Scale(w, dpi), DpiHelper::Scale(h, dpi),
                    hwnd, (HMENU)(INT_PTR)id, cs->hInstance, NULL);
                SendMessage(ctrl, WM_SETFONT, (WPARAM)st->hFont, TRUE);
                return ctrl;
            };

            MakeLabel(L"亮度", 14, 14, 44, 20, 0);
            st->hLblBright = MakeLabel(L"0%", 210, 14, 52, 20, IDC_LABEL_BRIGHTNESS);
            st->hSliderBright = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                DpiHelper::Scale(58, dpi), DpiHelper::Scale(11, dpi),
                DpiHelper::Scale(148, dpi), DpiHelper::Scale(26, dpi),
                hwnd, (HMENU)(INT_PTR)IDC_SLIDER_BRIGHTNESS, cs->hInstance, NULL);
            SendMessage(st->hSliderBright, TBM_SETRANGE, TRUE, MAKELONG(-100, 100));
            SendMessage(st->hSliderBright, TBM_SETPOS, TRUE, st->target->GetBrightness());

            MakeLabel(L"對比", 14, 48, 44, 20, 0);
            st->hLblContrast = MakeLabel(L"0%", 210, 48, 52, 20, IDC_LABEL_CONTRAST);
            st->hSliderContrast = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                DpiHelper::Scale(58, dpi), DpiHelper::Scale(45, dpi),
                DpiHelper::Scale(148, dpi), DpiHelper::Scale(26, dpi),
                hwnd, (HMENU)(INT_PTR)IDC_SLIDER_CONTRAST, cs->hInstance, NULL);
            SendMessage(st->hSliderContrast, TBM_SETRANGE, TRUE, MAKELONG(-50, 100));
            SendMessage(st->hSliderContrast, TBM_SETPOS, TRUE, st->target->GetContrast());

            int alphaPct = (int)std::lround((double)st->target->GetAlpha() * 100.0 / 255.0);
            alphaPct = (std::max)(20, (std::min)(100, alphaPct));
            MakeLabel(L"透明度", 14, 82, 46, 20, 0);
            st->hLblAlpha = MakeLabel(L"100%", 210, 82, 52, 20, IDC_LABEL_ALPHA);
            st->hSliderAlpha = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                DpiHelper::Scale(58, dpi), DpiHelper::Scale(79, dpi),
                DpiHelper::Scale(148, dpi), DpiHelper::Scale(26, dpi),
                hwnd, (HMENU)(INT_PTR)IDC_SLIDER_ALPHA, cs->hInstance, NULL);
            SendMessage(st->hSliderAlpha, TBM_SETRANGE, TRUE, MAKELONG(20, 100));
            SendMessage(st->hSliderAlpha, TBM_SETPOS, TRUE, alphaPct);

            st->hChkGray = CreateWindowW(L"BUTTON", L"灰階", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                DpiHelper::Scale(16, dpi), DpiHelper::Scale(118, dpi),
                DpiHelper::Scale(68, dpi), DpiHelper::Scale(24, dpi),
                hwnd, (HMENU)(INT_PTR)IDC_CHECK_GRAYSCALE, cs->hInstance, NULL);
            SendMessage(st->hChkGray, WM_SETFONT, (WPARAM)st->hFont, TRUE);
            SendMessage(st->hChkGray, BM_SETCHECK, st->target->IsGrayscale() ? BST_CHECKED : BST_UNCHECKED, 0);

            st->hChkInvert = CreateWindowW(L"BUTTON", L"反相", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                DpiHelper::Scale(92, dpi), DpiHelper::Scale(118, dpi),
                DpiHelper::Scale(68, dpi), DpiHelper::Scale(24, dpi),
                hwnd, (HMENU)(INT_PTR)IDC_CHECK_INVERT, cs->hInstance, NULL);
            SendMessage(st->hChkInvert, WM_SETFONT, (WPARAM)st->hFont, TRUE);
            SendMessage(st->hChkInvert, BM_SETCHECK, st->target->IsInvert() ? BST_CHECKED : BST_UNCHECKED, 0);

            HWND hReset = CreateWindowW(L"BUTTON", L"重設", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                DpiHelper::Scale(184, dpi), DpiHelper::Scale(116, dpi),
                DpiHelper::Scale(70, dpi), DpiHelper::Scale(26, dpi),
                hwnd, (HMENU)(INT_PTR)IDC_BTN_RESET_ADJ, cs->hInstance, NULL);
            SendMessage(hReset, WM_SETFONT, (WPARAM)st->hFont, TRUE);

            UpdateAdjustLabels(st);
        }
        return 0;

    case WM_HSCROLL:
        if (st && st->target) {
            HWND hSrc = (HWND)lp;
            if (hSrc == st->hSliderAlpha) {
                int alphaPct = (int)SendMessage(st->hSliderAlpha, TBM_GETPOS, 0, 0);
                BYTE alpha = (BYTE)std::lround((double)alphaPct * 255.0 / 100.0);
                st->target->SetAlpha(alpha);
            } else {
                int b = (int)SendMessage(st->hSliderBright, TBM_GETPOS, 0, 0);
                int c = (int)SendMessage(st->hSliderContrast, TBM_GETPOS, 0, 0);
                bool g = (SendMessage(st->hChkGray, BM_GETCHECK, 0, 0) == BST_CHECKED);
                bool inv = (SendMessage(st->hChkInvert, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->target->SetAdjustments(b, c, g, inv);
            }
            UpdateAdjustLabels(st);
        }
        return 0;

    case WM_COMMAND:
        if (st && st->target) {
            int id = LOWORD(wp);
            if (id == IDC_CHECK_GRAYSCALE || id == IDC_CHECK_INVERT) {
                int b = (int)SendMessage(st->hSliderBright, TBM_GETPOS, 0, 0);
                int c = (int)SendMessage(st->hSliderContrast, TBM_GETPOS, 0, 0);
                bool g = (SendMessage(st->hChkGray, BM_GETCHECK, 0, 0) == BST_CHECKED);
                bool inv = (SendMessage(st->hChkInvert, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->target->SetAdjustments(b, c, g, inv);
            } else if (id == IDC_BTN_RESET_ADJ) {
                st->target->ResetAdjustments();
                st->target->SetAlpha(255);
                SendMessage(st->hSliderBright, TBM_SETPOS, TRUE, 0);
                SendMessage(st->hSliderContrast, TBM_SETPOS, TRUE, 0);
                SendMessage(st->hSliderAlpha, TBM_SETPOS, TRUE, 100);
                SendMessage(st->hChkGray, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessage(st->hChkInvert, BM_SETCHECK, BST_UNCHECKED, 0);
                UpdateAdjustLabels(st);
            }
        }
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_NCDESTROY:
        if (st) {
            if (st->hFont) DeleteObject(st->hFont);
            delete st;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wp, lp);
}

std::vector<PinnedWindow*>& GetPinnedList() {
    static std::vector<PinnedWindow*> s_list;
    return s_list;
}

} // namespace

PinnedWindow::PinnedWindow(HINSTANCE hInstance, Gdiplus::Bitmap* pOwnedBitmap, const RECT& screenRect)
    : m_hInstance(hInstance), m_hwnd(NULL), m_adjustHwnd(NULL), m_sourceBitmap(pOwnedBitmap),
      m_initialRect(screenRect), m_unshadedRect(screenRect),
      m_isHovered(false), m_tracking(false), m_hoveredMicroBtn(-1), m_hoveredCorner(-1), m_hoveredEdge(-1), m_isFocused(false),
      m_isRotating(false), m_isResizing(false), m_resizeEdgeType(0), m_resizeStartScale(1.0), m_resizeStartDist(1.0),
      m_rotStartPointerDeg(0.0), m_rotStartAngleDeg(0.0),
      m_rotCenterScreenX(0), m_rotCenterScreenY(0),
      m_topmost(true), m_clickThrough(false), m_shaded(false), m_alpha(255),
      m_brightness(0), m_contrast(0), m_grayscale(false), m_invert(false),
      m_angleDeg(0.0), m_zoomScale(1.0), m_showHud(false)
{
    m_hudText[0] = L'\0';
    if (m_sourceBitmap && m_sourceBitmap->GetWidth() > 0) {
        int curW = screenRect.right - screenRect.left;
        if (curW > 0) {
            m_zoomScale = (double)curW / (double)m_sourceBitmap->GetWidth();
        }
    }
}

PinnedWindow::~PinnedWindow() {
    if (m_adjustHwnd && IsWindow(m_adjustHwnd)) {
        DestroyWindow(m_adjustHwnd);
        m_adjustHwnd = NULL;
    }
    if (m_sourceBitmap) {
        delete m_sourceBitmap;
        m_sourceBitmap = nullptr;
    }
}

bool PinnedWindow::Create() {
    if (!m_sourceBitmap) return false;

    const wchar_t* CLASS_NAME = L"GravityPinnedWindow";
    WNDCLASSW wc = { 0 };
    if (!GetClassInfoW(m_hInstance, CLASS_NAME, &wc)) {
        wc.lpfnWndProc = PinnedWindow::WindowProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = CLASS_NAME;
        wc.style = CS_DBLCLKS;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = NULL;
        RegisterClassW(&wc);
    }

    int w = (std::max)(40L, m_initialRect.right - m_initialRect.left);
    int h = (std::max)(40L, m_initialRect.bottom - m_initialRect.top);

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        CLASS_NAME, L"Pinned Capture",
        WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
        m_initialRect.left, m_initialRect.top, w, h,
        NULL, NULL, m_hInstance, this
    );
    if (!m_hwnd) return false;

    RenderLayered();
    return true;
}

void PinnedWindow::ComputeBoundingBox(double angleDeg, double scale, int& outW, int& outH) const {
    if (!m_sourceBitmap) {
        outW = 100;
        outH = 100;
        return;
    }
    double dispW = (double)m_sourceBitmap->GetWidth() * scale;
    double dispH = (double)m_sourceBitmap->GetHeight() * scale;
    double rad = angleDeg * kPi / 180.0;
    double c = std::abs(std::cos(rad));
    double s = std::abs(std::sin(rad));
    outW = (std::max)(40, (int)std::ceil(dispW * c + dispH * s));
    outH = (std::max)(40, (int)std::ceil(dispW * s + dispH * c));
}

void PinnedWindow::GetRotatedCornersClient(int winW, int winH, PointF outCorners[4]) const {
    if (!m_sourceBitmap) return;
    double dispW = (double)m_sourceBitmap->GetWidth() * m_zoomScale;
    double dispH = (double)m_sourceBitmap->GetHeight() * m_zoomScale;
    double hw = dispW * 0.5;
    double hh = dispH * 0.5;
    double rad = m_angleDeg * kPi / 180.0;
    double c = std::cos(rad);
    double s = std::sin(rad);
    double cx = winW * 0.5;
    double cy = winH * 0.5;

    const double lx[4] = { -hw, hw, hw, -hw };
    const double ly[4] = { -hh, -hh, hh, hh };
    for (int i = 0; i < 4; ++i) {
        outCorners[i].X = (REAL)(cx + lx[i] * c - ly[i] * s);
        outCorners[i].Y = (REAL)(cy + lx[i] * s + ly[i] * c);
    }
}

int PinnedWindow::HitTestRotateCorner(int x, int y, int winW, int winH, UINT dpi) const {
    if (m_shaded || !m_sourceBitmap) return -1;
    PointF corners[4];
    GetRotatedCornersClient(winW, winH, corners);
    double radius = DpiHelper::ScaleF(14.0f, dpi);
    double r2 = radius * radius;
    for (int i = 0; i < 4; ++i) {
        double dx = (double)x - corners[i].X;
        double dy = (double)y - corners[i].Y;
        if (dx * dx + dy * dy <= r2) {
            return i;
        }
    }
    return -1;
}

int PinnedWindow::HitTestResizeEdge(int x, int y, int winW, int winH, UINT dpi) const {
    if (m_shaded || !m_sourceBitmap) return -1;
    double dx = (double)x - (double)winW * 0.5;
    double dy = (double)y - (double)winH * 0.5;
    double rad = -m_angleDeg * kPi / 180.0;
    double c = std::cos(rad);
    double s = std::sin(rad);
    double lx = dx * c - dy * s;
    double ly = dx * s + dy * c;

    double hw = (double)m_sourceBitmap->GetWidth() * m_zoomScale * 0.5;
    double hh = (double)m_sourceBitmap->GetHeight() * m_zoomScale * 0.5;
    double border = DpiHelper::ScaleF(8.0f, dpi);

    if (std::abs(lx) > hw + border || std::abs(ly) > hh + border) return -1;
    double distX = std::abs(hw - std::abs(lx));
    double distY = std::abs(hh - std::abs(ly));
    if (distX > border && distY > border) return -1;

    return (distX <= distY) ? 0 : 1;
}

void PinnedWindow::BuildColorMatrix(ColorMatrix& cm) const {
    float c = 1.0f + (float)m_contrast / 100.0f;
    if (c < 0.1f) c = 0.1f;
    float b = (float)m_brightness / 100.0f;
    float t = 0.5f * (1.0f - c) + b;

    if (m_grayscale) {
        const float rw = 0.299f, gw = 0.587f, bw = 0.114f;
        cm = { {
            { rw * c, rw * c, rw * c, 0, 0 },
            { gw * c, gw * c, gw * c, 0, 0 },
            { bw * c, bw * c, bw * c, 0, 0 },
            { 0,      0,      0,      1, 0 },
            { t,      t,      t,      0, 1 }
        } };
    } else {
        cm = { {
            { c, 0, 0, 0, 0 },
            { 0, c, 0, 0, 0 },
            { 0, 0, c, 0, 0 },
            { 0, 0, 0, 1, 0 },
            { t, t, t, 0, 1 }
        } };
    }

    if (m_invert) {
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                cm.m[row][col] = -cm.m[row][col];
            }
        }
        cm.m[4][0] = 1.0f - cm.m[4][0];
        cm.m[4][1] = 1.0f - cm.m[4][1];
        cm.m[4][2] = 1.0f - cm.m[4][2];
    }
}

Gdiplus::Bitmap* PinnedWindow::CreateExportBitmap() const {
    if (!m_sourceBitmap) return nullptr;
    int outW = 0, outH = 0;
    ComputeBoundingBox(m_angleDeg, 1.0, outW, outH);

    Gdiplus::Bitmap* outBmp = new Gdiplus::Bitmap(outW, outH, PixelFormat32bppARGB);
    if (outBmp->GetLastStatus() != Ok) {
        delete outBmp;
        return nullptr;
    }

    Graphics g(outBmp);
    g.Clear(Color(0, 0, 0, 0));
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetSmoothingMode(SmoothingModeAntiAlias);

    ImageAttributes attr;
    ColorMatrix cm;
    BuildColorMatrix(cm);
    attr.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);

    int srcW = (int)m_sourceBitmap->GetWidth();
    int srcH = (int)m_sourceBitmap->GetHeight();
    g.TranslateTransform((REAL)outW * 0.5f, (REAL)outH * 0.5f);
    g.RotateTransform((REAL)m_angleDeg);
    g.TranslateTransform(-(REAL)srcW * 0.5f, -(REAL)srcH * 0.5f);
    Rect destRect(0, 0, srcW, srcH);
    g.DrawImage(m_sourceBitmap, destRect, 0, 0, srcW, srcH, UnitPixel, &attr);
    return outBmp;
}

void PinnedWindow::SetTopmost(bool topmost) {
    m_topmost = topmost;
    if (m_hwnd) {
        SetWindowPos(m_hwnd, topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
            0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    ShowHud(m_topmost ? L"置頂: 開" : L"置頂: 關");
    RenderLayered();
}

void PinnedWindow::SetAlpha(BYTE alpha) {
    m_alpha = (std::max)((BYTE)51, alpha);
    if (m_hwnd) {
        int pct = (int)std::lround((double)m_alpha * 100.0 / 255.0);
        wchar_t buf[32];
        swprintf_s(buf, L"透明度 %d%%", pct);
        ShowHud(buf);
    }
}

void PinnedWindow::SetClickThrough(bool enable) {
    m_clickThrough = enable;
    if (m_hwnd) {
        LONG_PTR ex = GetWindowLongPtr(m_hwnd, GWL_EXSTYLE);
        if (enable) ex |= WS_EX_TRANSPARENT;
        else ex &= ~WS_EX_TRANSPARENT;
        SetWindowLongPtr(m_hwnd, GWL_EXSTYLE, ex);
        ShowHud(enable ? L"滑鼠穿透: 開 (系統匣可還原)" : L"滑鼠穿透: 關");
        RenderLayered();
    }
}

void PinnedWindow::SetShaded(bool shaded) {
    if (m_shaded == shaded || !m_hwnd) return;
    RECT rc;
    GetWindowRect(m_hwnd, &rc);
    UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);

    if (shaded) {
        m_unshadedRect = rc;
        m_shaded = true;
        int barH = DpiHelper::Scale(30, dpi);
        int barW = (std::max)(DpiHelper::Scale(180, dpi), (int)(rc.right - rc.left));
        SetWindowPos(m_hwnd, NULL, rc.left, rc.top, barW, barH, SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        m_shaded = false;
        int origW = (std::max)(40L, m_unshadedRect.right - m_unshadedRect.left);
        int origH = (std::max)(40L, m_unshadedRect.bottom - m_unshadedRect.top);
        SetWindowPos(m_hwnd, NULL, rc.left, rc.top, origW, origH, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RenderLayered();
}

void PinnedWindow::SetAdjustments(int brightness, int contrast, bool grayscale, bool invert) {
    m_brightness = (std::max)(-100, (std::min)(100, brightness));
    m_contrast = (std::max)(-50, (std::min)(100, contrast));
    m_grayscale = grayscale;
    m_invert = invert;
    RenderLayered();
}

void PinnedWindow::ResetAdjustments() {
    SetAdjustments(0, 0, false, false);
    ShowHud(L"已重設影像");
}

void PinnedWindow::Rotate90() {
    if (m_shaded) SetShaded(false);
    m_angleDeg = NormalizeAngle(m_angleDeg + 90.0);
    if (m_hwnd) {
        RECT rc;
        GetWindowRect(m_hwnd, &rc);
        int cx = (rc.left + rc.right) / 2;
        int cy = (rc.top + rc.bottom) / 2;
        int newW = 0, newH = 0;
        ComputeBoundingBox(m_angleDeg, m_zoomScale, newW, newH);
        int newX = cx - newW / 2;
        int newY = cy - newH / 2;

        HMONITOR hMon = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfo(hMon, &mi)) {
            const RECT& wk = mi.rcWork;
            if (newX + newW > wk.right) newX = wk.right - newW;
            if (newY + newH > wk.bottom) newY = wk.bottom - newH;
            if (newX < wk.left) newX = wk.left;
            if (newY < wk.top) newY = wk.top;
        }

        SetWindowPos(m_hwnd, NULL, newX, newY, newW, newH, SWP_NOZORDER | SWP_NOREDRAW);
        m_isHovered = true;
        SetTimer(m_hwnd, IDT_HOVER_LEAVE, 700, NULL);
        wchar_t buf[32];
        swprintf_s(buf, L"旋轉 %d°", (int)std::lround(m_angleDeg));
        ShowHud(buf);
    }
}

void PinnedWindow::ResetRotation() {
    if (m_shaded) SetShaded(false);
    m_angleDeg = 0.0;
    if (m_hwnd) {
        RECT rc;
        GetWindowRect(m_hwnd, &rc);
        int cx = (rc.left + rc.right) / 2;
        int cy = (rc.top + rc.bottom) / 2;
        int newW = 0, newH = 0;
        ComputeBoundingBox(0.0, m_zoomScale, newW, newH);
        int newX = cx - newW / 2;
        int newY = cy - newH / 2;

        HMONITOR hMon = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfo(hMon, &mi)) {
            const RECT& wk = mi.rcWork;
            if (newX + newW > wk.right) newX = wk.right - newW;
            if (newY + newH > wk.bottom) newY = wk.bottom - newH;
            if (newX < wk.left) newX = wk.left;
            if (newY < wk.top) newY = wk.top;
        }

        SetWindowPos(m_hwnd, NULL, newX, newY, newW, newH, SWP_NOZORDER | SWP_NOREDRAW);
        m_isHovered = true;
        SetTimer(m_hwnd, IDT_HOVER_LEAVE, 700, NULL);
        ShowHud(L"重設旋轉 0°");
    }
}

void PinnedWindow::RestoreOriginalSize() {
    if (m_shaded) SetShaded(false);
    if (!m_hwnd) return;
    m_zoomScale = 1.0;
    int newW = 0, newH = 0;
    ComputeBoundingBox(m_angleDeg, m_zoomScale, newW, newH);
    RECT rc;
    GetWindowRect(m_hwnd, &rc);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;
    SetWindowPos(m_hwnd, NULL, cx - newW / 2, cy - newH / 2, newW, newH, SWP_NOZORDER);
    ShowHud(L"1:1 原始大小");
}

void PinnedWindow::ZoomByFactor(double factor) {
    if (!m_hwnd || m_shaded || !m_sourceBitmap) return;
    double nextScale = m_zoomScale * factor;
    nextScale = (std::max)(0.15, (std::min)(4.0, nextScale));

    UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
    int minDim = DpiHelper::Scale(64, dpi);
    int newW = 0, newH = 0;
    ComputeBoundingBox(m_angleDeg, nextScale, newW, newH);
    if (newW < minDim && newH < minDim) return;

    m_zoomScale = nextScale;
    RECT rc;
    GetWindowRect(m_hwnd, &rc);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;
    SetWindowPos(m_hwnd, NULL, cx - newW / 2, cy - newH / 2, newW, newH, SWP_NOZORDER);

    int pct = (int)std::lround(m_zoomScale * 100.0);
    wchar_t buf[32];
    swprintf_s(buf, L"%d%%", pct);
    ShowHud(buf);
}

void PinnedWindow::CopyToClipboard() {
    Gdiplus::Bitmap* bmp = CreateExportBitmap();
    if (!bmp) return;
    HBITMAP hbm = NULL;
    if (bmp->GetHBITMAP(Color(255, 255, 255, 255), &hbm) == Ok && hbm) {
        bool kept = false;
        if (OpenClipboard(m_hwnd)) {
            EmptyClipboard();
            if (SetClipboardData(CF_BITMAP, hbm) != NULL) {
                kept = true;
            }
            CloseClipboard();
        }
        if (!kept) DeleteObject(hbm);
        ShowHud(L"已複製");
    }
    delete bmp;
}

void PinnedWindow::SaveToFile() {
    wchar_t szFile[MAX_PATH] = L"";
    SYSTEMTIME st;
    GetLocalTime(&st);
    swprintf_s(szFile, L"Pinned_%04d%02d%02d_%02d%02d%02d.png",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0JPEG Image (*.jpg)\0*.jpg\0BMP Image (*.bmp)\0*.bmp\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;

    if (GetSaveFileNameW(&ofn)) {
        Gdiplus::Bitmap* bmp = CreateExportBitmap();
        if (bmp) {
            std::wstring path = szFile;
            std::wstring ext = L"png";
            size_t pos = path.find_last_of(L'.');
            if (pos != std::wstring::npos) {
                ext = path.substr(pos + 1);
                std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
            }
            CLSID clsid;
            if (ext == L"jpg" || ext == L"jpeg") GetImageEncoderClsid(L"image/jpeg", &clsid);
            else if (ext == L"bmp") GetImageEncoderClsid(L"image/bmp", &clsid);
            else GetImageEncoderClsid(L"image/png", &clsid);
            bmp->Save(path.c_str(), &clsid, NULL);
            delete bmp;
            ShowHud(L"已儲存");
        }
    }
}

void PinnedWindow::ShowAdjustPopup() {
    if (!m_hwnd) return;
    if (m_adjustHwnd && IsWindow(m_adjustHwnd)) {
        SetForegroundWindow(m_adjustHwnd);
        return;
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    const wchar_t* ADJ_CLASS = L"GravityPinnedAdjustPopup";
    WNDCLASSW wc = { 0 };
    if (!GetClassInfoW(m_hInstance, ADJ_CLASS, &wc)) {
        wc.lpfnWndProc = AdjustPopupProc;
        wc.hInstance = m_hInstance;
        wc.lpszClassName = ADJ_CLASS;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
    }

    UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
    int clientW = DpiHelper::Scale(266, dpi);
    int clientH = DpiHelper::Scale(152, dpi);
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW;

    RECT rcCalc = { 0, 0, clientW, clientH };
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    using AdjustWindowRectExForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    auto pAdjDpi = hUser32 ? reinterpret_cast<AdjustWindowRectExForDpiFn>(
        GetProcAddress(hUser32, "AdjustWindowRectExForDpi")) : nullptr;
    if (pAdjDpi) {
        pAdjDpi(&rcCalc, style, FALSE, exStyle, dpi);
    } else {
        AdjustWindowRectEx(&rcCalc, style, FALSE, exStyle);
    }
    int winW = rcCalc.right - rcCalc.left;
    int winH = rcCalc.bottom - rcCalc.top;

    RECT rcWin = { 0 };
    GetWindowRect(m_hwnd, &rcWin);
    int winClientW = rcWin.right - rcWin.left;
    int winClientH = rcWin.bottom - rcWin.top;

    // Anchor near the Adjust icon in the top-right micro-toolbar (or cursor if toolbar not visible)
    POINT ptCursor = { 0 };
    GetCursorPos(&ptCursor);
    RECT anchor = { ptCursor.x, ptCursor.y, ptCursor.x, ptCursor.y };

    MicroAction actions[6];
    bool isRotated = (std::abs(m_angleDeg) > 0.1 && std::abs(m_angleDeg - 360.0) > 0.1);
    int count = GetVisibleMicroActions(winClientW, winClientH, dpi, isRotated, actions);
    if (count > 0 && !m_shaded) {
        RECT bar;
        GetMicroBarRect(bar, count, dpi);
        int btnSz = DpiHelper::Scale(22, dpi);
        int gap = DpiHelper::Scale(3, dpi);
        int pad = DpiHelper::Scale(4, dpi);
        for (int i = 0; i < count; ++i) {
            if (actions[i] == MICRO_ADJUST) {
                int bx = rcWin.left + bar.left + pad + i * (btnSz + gap);
                int by = rcWin.top + bar.top + pad;
                anchor = { bx, by, bx + btnSz, by + btnSz };
                break;
            }
        }
    }

    HMONITOR hMon = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    RECT rcWork = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    if (GetMonitorInfo(hMon, &mi)) rcWork = mi.rcWork;

    int gap = DpiHelper::Scale(6, dpi);
    int px = anchor.right - winW;
    if (px < rcWork.left) px = anchor.left;
    if (px + winW > rcWork.right) px = rcWork.right - winW;
    if (px < rcWork.left) px = rcWork.left;

    int py = anchor.bottom + gap;
    if (py + winH > rcWork.bottom) {
        py = anchor.top - winH - gap;
    }
    if (py < rcWork.top) py = rcWork.top;
    if (py + winH > rcWork.bottom) py = rcWork.bottom - winH;

    AdjustPopupState* st = new AdjustPopupState();
    st->target = this;

    m_adjustHwnd = CreateWindowExW(
        exStyle,
        ADJ_CLASS, L"影像調整",
        style,
        px, py, winW, winH,
        m_hwnd, NULL, m_hInstance, st
    );
}

void PinnedWindow::ShowWindowVisible(bool show) {
    if (m_hwnd) {
        ShowWindow(m_hwnd, show ? SW_SHOWNA : SW_HIDE);
    }
}

void PinnedWindow::Close() {
    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
    }
}

void PinnedWindow::ShowHud(const wchar_t* text) {
    wcsncpy_s(m_hudText, text, _TRUNCATE);
    m_showHud = true;
    if (m_hwnd) {
        SetTimer(m_hwnd, IDT_HUD_FADE, 1200, NULL);
        RenderLayered();
    }
}

void PinnedWindow::GetMicroBarRect(RECT& outRect, int count, UINT dpi) const {
    RECT rc = { 0 };
    GetClientRect(m_hwnd, &rc);
    int btnSz = DpiHelper::Scale(22, dpi);
    int gap = DpiHelper::Scale(3, dpi);
    int pad = DpiHelper::Scale(4, dpi);
    int margin = DpiHelper::Scale(6, dpi);
    int barW = pad * 2 + btnSz * count + gap * (std::max)(0, count - 1);
    int barH = pad * 2 + btnSz;

    outRect.right = rc.right - margin;
    outRect.left = outRect.right - barW;
    outRect.top = margin;
    outRect.bottom = outRect.top + barH;
}

int PinnedWindow::HitTestMicroButton(int x, int y, UINT dpi) const {
    if (!m_isHovered || m_shaded || m_isRotating) return -1;
    RECT rc = { 0 };
    GetClientRect(m_hwnd, &rc);
    MicroAction actions[6];
    bool isRotated = (std::abs(m_angleDeg) > 0.1 && std::abs(m_angleDeg - 360.0) > 0.1);
    int count = GetVisibleMicroActions(rc.right, rc.bottom, dpi, isRotated, actions);
    if (count == 0) return -1;

    RECT bar;
    GetMicroBarRect(bar, count, dpi);
    if (x < bar.left || x >= bar.right || y < bar.top || y >= bar.bottom) return -1;

    int btnSz = DpiHelper::Scale(22, dpi);
    int gap = DpiHelper::Scale(3, dpi);
    int pad = DpiHelper::Scale(4, dpi);
    for (int i = 0; i < count; ++i) {
        int bx = bar.left + pad + i * (btnSz + gap);
        int by = bar.top + pad;
        if (x >= bx && x < bx + btnSz && y >= by && y < by + btnSz) {
            return (int)actions[i];
        }
    }
    return -1;
}

void PinnedWindow::ExecuteMicroAction(int action) {
    switch (action) {
    case MICRO_COPY:         CopyToClipboard(); break;
    case MICRO_ROTATE:       Rotate90(); break;
    case MICRO_ROTATE_RESET: ResetRotation(); break;
    case MICRO_ADJUST:       ShowAdjustPopup(); break;
    case MICRO_PIN:          SetTopmost(!m_topmost); break;
    case MICRO_CLOSE:        Close(); break;
    }
}

void PinnedWindow::RenderLayered(const RECT* overrideRect) {
    if (!m_hwnd || !IsWindow(m_hwnd)) return;

    RECT rcWin = { 0 };
    if (overrideRect) {
        rcWin = *overrideRect;
    } else {
        GetWindowRect(m_hwnd, &rcWin);
    }
    int w = rcWin.right - rcWin.left;
    int h = rcWin.bottom - rcWin.top;
    if (w <= 0 || h <= 0) return;

    UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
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
        g.Clear(Color(0, 0, 0, 0));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetInterpolationMode((m_isRotating || m_isResizing) ? InterpolationModeBilinear : InterpolationModeHighQualityBicubic);

        if (m_shaded) {
            RectF barRect(0.0f, 0.0f, (REAL)w, (REAL)h);
            GraphicsPath bp;
            AddRoundedRect(bp, barRect, DpiHelper::ScaleF(6.0f, dpi));
            SolidBrush bg(Color(245, 32, 36, 44));
            g.FillPath(&bg, &bp);

            int thumbSz = (std::max)(8, h - DpiHelper::Scale(8, dpi));
            int margin = DpiHelper::Scale(4, dpi);
            if (m_sourceBitmap) {
                g.DrawImage(m_sourceBitmap, margin, margin, thumbSz, thumbSz);
            }

            int srcW = m_sourceBitmap ? (int)m_sourceBitmap->GetWidth() : 0;
            int srcH = m_sourceBitmap ? (int)m_sourceBitmap->GetHeight() : 0;
            wchar_t info[64];
            swprintf_s(info, L"釘選截圖 (%d × %d) — 雙擊展開", srcW, srcH);
            FontFamily ff(L"Segoe UI");
            Font font(&ff, DpiHelper::ScaleF(12.0f, dpi), FontStyleRegular, UnitPixel);
            SolidBrush txt(Color(255, 235, 240, 248));
            StringFormat sf;
            sf.SetLineAlignment(StringAlignmentCenter);
            sf.SetTrimming(StringTrimmingEllipsisCharacter);
            sf.SetFormatFlags(StringFormatFlagsNoWrap);
            RectF txtRect((REAL)(margin * 2 + thumbSz), 0.0f, (REAL)(w - margin * 3 - thumbSz), (REAL)h);
            g.DrawString(info, -1, &font, txtRect, &sf, &txt);
        } else if (m_sourceBitmap) {
            ImageAttributes attr;
            ColorMatrix cm;
            BuildColorMatrix(cm);
            attr.SetColorMatrix(&cm, ColorMatrixFlagsDefault, ColorAdjustTypeBitmap);

            int srcW = (int)m_sourceBitmap->GetWidth();
            int srcH = (int)m_sourceBitmap->GetHeight();
            REAL dispW = (REAL)(srcW * m_zoomScale);
            REAL dispH = (REAL)(srcH * m_zoomScale);

            GraphicsState gs = g.Save();
            g.TranslateTransform((REAL)w * 0.5f, (REAL)h * 0.5f);
            g.RotateTransform((REAL)m_angleDeg);

            RectF destRect(-dispW * 0.5f, -dispH * 0.5f, dispW, dispH);
            g.DrawImage(m_sourceBitmap, destRect, 0.0f, 0.0f, (REAL)srcW, (REAL)srcH, UnitPixel, &attr);

            float borderW = m_isFocused ? DpiHelper::ScaleF(2.0f, dpi) : DpiHelper::ScaleF(1.0f, dpi);
            Color borderColor = m_isFocused ? Color(240, 0, 120, 212) : Color(190, 150, 160, 175);
            Pen borderPen(borderColor, borderW);
            g.DrawRectangle(&borderPen, -dispW * 0.5f + borderW * 0.5f, -dispH * 0.5f + borderW * 0.5f,
                dispW - borderW, dispH - borderW);
            g.Restore(gs);

            // 4-Corner Rotate Handles (visible on hover or while rotating)
            if (m_isHovered || m_isRotating) {
                PointF corners[4];
                GetRotatedCornersClient(w, h, corners);
                float hr = DpiHelper::ScaleF(5.5f, dpi);
                for (int i = 0; i < 4; ++i) {
                    bool activeCorner = (m_hoveredCorner == i || m_isRotating);
                    SolidBrush cFill(activeCorner ? Color(245, 0, 120, 212) : Color(210, 255, 255, 255));
                    Pen cStroke(activeCorner ? Color(255, 255, 255, 255) : Color(220, 0, 120, 212),
                        DpiHelper::ScaleF(1.5f, dpi));
                    float cx = (std::max)(hr + 1.0f, (std::min)((REAL)w - hr - 1.0f, corners[i].X));
                    float cy = (std::max)(hr + 1.0f, (std::min)((REAL)h - hr - 1.0f, corners[i].Y));
                    g.FillEllipse(&cFill, cx - hr, cy - hr, hr * 2.0f, hr * 2.0f);
                    g.DrawEllipse(&cStroke, cx - hr, cy - hr, hr * 2.0f, hr * 2.0f);
                }
            }
        }

        // Hover Micro-Controls (top-right pill)
        if (m_isHovered && !m_shaded && !m_isRotating && !m_isResizing) {
            MicroAction actions[6];
            bool isRotated = (std::abs(m_angleDeg) > 0.1 && std::abs(m_angleDeg - 360.0) > 0.1);
            int count = GetVisibleMicroActions(w, h, dpi, isRotated, actions);
            if (count > 0) {
                RECT bar;
                GetMicroBarRect(bar, count, dpi);
                RectF barRf((REAL)bar.left, (REAL)bar.top, (REAL)(bar.right - bar.left), (REAL)(bar.bottom - bar.top));
                GraphicsPath pillPath;
                AddRoundedRect(pillPath, barRf, DpiHelper::ScaleF(6.0f, dpi));
                SolidBrush pillBg(Color(215, 24, 28, 36));
                g.FillPath(&pillBg, &pillPath);

                int btnSz = DpiHelper::Scale(22, dpi);
                int gap = DpiHelper::Scale(3, dpi);
                int pad = DpiHelper::Scale(4, dpi);
                REAL hoveredCenterX = 0.0f;
                bool hasHoverBtn = false;

                for (int i = 0; i < count; ++i) {
                    MicroAction act = actions[i];
                    REAL bx = (REAL)(bar.left + pad + i * (btnSz + gap));
                    REAL by = (REAL)(bar.top + pad);
                    RectF br(bx, by, (REAL)btnSz, (REAL)btnSz);
                    if (m_hoveredMicroBtn == (int)act) {
                        hasHoverBtn = true;
                        hoveredCenterX = bx + btnSz * 0.5f;
                        GraphicsPath hp;
                        AddRoundedRect(hp, br, DpiHelper::ScaleF(4.0f, dpi));
                        SolidBrush hb(act == MICRO_CLOSE ? Color(225, 220, 53, 69) : Color(185, 65, 75, 92));
                        g.FillPath(&hb, &hp);
                    }

                    REAL cx = bx + btnSz * 0.5f;
                    REAL cy = by + btnSz * 0.5f;
                    REAL s = (REAL)btnSz / 22.0f;
                    Pen iconPen(Color(255, 240, 244, 250), 1.5f * s);
                    iconPen.SetStartCap(LineCapRound);
                    iconPen.SetEndCap(LineCapRound);
                    iconPen.SetLineJoin(LineJoinRound);

                    if (act == MICRO_COPY) {
                        GraphicsPath backP, frontP;
                        AddRoundedRect(backP, RectF(cx - 5.2f * s, cy - 5.5f * s, 7.2f * s, 8.8f * s), 1.4f * s);
                        g.DrawPath(&iconPen, &backP);
                        SolidBrush maskBg(Color(235, 32, 36, 46));
                        RectF frontR(cx - 2.0f * s, cy - 2.5f * s, 7.2f * s, 8.8f * s);
                        AddRoundedRect(frontP, frontR, 1.4f * s);
                        g.FillPath(&maskBg, &frontP);
                        g.DrawPath(&iconPen, &frontP);
                    } else if (act == MICRO_ROTATE) {
                        g.DrawArc(&iconPen, cx - 5.2f * s, cy - 5.2f * s, 10.4f * s, 10.4f * s, -65.0f, 275.0f);
                        PointF head[3] = {
                            PointF(cx + 1.0f * s, cy - 6.8f * s),
                            PointF(cx + 4.4f * s, cy - 4.4f * s),
                            PointF(cx + 0.8f * s, cy - 2.2f * s)
                        };
                        g.DrawLines(&iconPen, head, 3);
                    } else if (act == MICRO_ROTATE_RESET) {
                        Pen rstPen(Color(255, 255, 196, 86), 1.5f * s);
                        rstPen.SetStartCap(LineCapRound);
                        rstPen.SetEndCap(LineCapRound);
                        rstPen.SetLineJoin(LineJoinRound);
                        g.DrawArc(&rstPen, cx - 5.2f * s, cy - 5.2f * s, 10.4f * s, 10.4f * s, -115.0f, -275.0f);
                        PointF head[3] = {
                            PointF(cx - 1.0f * s, cy - 6.8f * s),
                            PointF(cx - 4.4f * s, cy - 4.4f * s),
                            PointF(cx - 0.8f * s, cy - 2.2f * s)
                        };
                        g.DrawLines(&rstPen, head, 3);
                    } else if (act == MICRO_ADJUST) {
                        g.DrawLine(&iconPen, cx - 5.5f * s, cy - 3.5f * s, cx + 5.5f * s, cy - 3.5f * s);
                        g.DrawLine(&iconPen, cx - 5.5f * s, cy + 3.5f * s, cx + 5.5f * s, cy + 3.5f * s);
                        SolidBrush knob(Color(255, 240, 244, 250));
                        g.FillEllipse(&knob, cx - 3.0f * s, cy - 5.5f * s, 4.0f * s, 4.0f * s);
                        g.FillEllipse(&knob, cx + 0.5f * s, cy + 1.5f * s, 4.0f * s, 4.0f * s);
                    } else if (act == MICRO_PIN) {
                        Pen pinPen(m_topmost ? Color(255, 86, 178, 255) : Color(255, 190, 198, 210), 1.6f * s);
                        pinPen.SetStartCap(LineCapRound);
                        pinPen.SetEndCap(LineCapRound);
                        g.DrawEllipse(&pinPen, cx - 4.0f * s, cy - 6.0f * s, 8.0f * s, 6.0f * s);
                        g.DrawLine(&pinPen, cx, cy, cx, cy + 6.0f * s);
                    } else if (act == MICRO_CLOSE) {
                        g.DrawLine(&iconPen, cx - 4.0f * s, cy - 4.0f * s, cx + 4.0f * s, cy + 4.0f * s);
                        g.DrawLine(&iconPen, cx + 4.0f * s, cy - 4.0f * s, cx - 4.0f * s, cy + 4.0f * s);
                    }
                }

                if (hasHoverBtn && m_hoveredMicroBtn >= 0 && m_hoveredMicroBtn <= 5) {
                    const wchar_t* tips[] = { L"複製", L"旋轉 90°", L"重設角度 0°", L"影像調整", L"置頂", L"關閉" };
                    const wchar_t* tip = tips[m_hoveredMicroBtn];
                    FontFamily ff(L"Segoe UI");
                    Font tipFont(&ff, DpiHelper::ScaleF(11.0f, dpi), FontStyleRegular, UnitPixel);
                    RectF tb;
                    g.MeasureString(tip, -1, &tipFont, PointF(0, 0), &tb);
                    float tPadX = DpiHelper::ScaleF(6.0f, dpi);
                    float tPadY = DpiHelper::ScaleF(3.0f, dpi);
                    float tw = tb.Width + tPadX * 2.0f;
                    float th = tb.Height + tPadY * 2.0f;
                    float tx = hoveredCenterX - tw * 0.5f;
                    float ty = (REAL)bar.bottom + DpiHelper::ScaleF(4.0f, dpi);
                    float margin = DpiHelper::ScaleF(6.0f, dpi);
                    if (tx + tw > (REAL)w - margin) tx = (REAL)w - margin - tw;
                    if (tx < margin) tx = margin;
                    if (ty + th <= (REAL)h - margin) {
                        RectF tr(tx, ty, tw, th);
                        GraphicsPath tp;
                        AddRoundedRect(tp, tr, DpiHelper::ScaleF(4.0f, dpi));
                        SolidBrush tbg(Color(215, 20, 24, 30));
                        g.FillPath(&tbg, &tp);
                        SolidBrush tfg(Color(255, 240, 244, 250));
                        StringFormat sf;
                        sf.SetAlignment(StringAlignmentCenter);
                        sf.SetLineAlignment(StringAlignmentCenter);
                        g.DrawString(tip, -1, &tipFont, tr, &sf, &tfg);
                    }
                }
            }
        }

        // Auto-fading HUD Badge (bottom-left)
        if (m_showHud && m_hudText[0] != L'\0') {
            FontFamily ff(L"Segoe UI");
            Font hudFont(&ff, DpiHelper::ScaleF(12.0f, dpi), FontStyleBold, UnitPixel);
            RectF bound;
            g.MeasureString(m_hudText, -1, &hudFont, PointF(0, 0), &bound);
            float padX = DpiHelper::ScaleF(8.0f, dpi);
            float padY = DpiHelper::ScaleF(4.0f, dpi);
            float margin = DpiHelper::ScaleF(8.0f, dpi);
            float hw = bound.Width + padX * 2.0f;
            float hh = bound.Height + padY * 2.0f;
            if (hw + margin * 2.0f <= (float)w && hh + margin * 2.0f <= (float)h) {
                RectF hudRect(margin, (REAL)h - hh - margin, hw, hh);
                GraphicsPath hp;
                AddRoundedRect(hp, hudRect, DpiHelper::ScaleF(5.0f, dpi));
                SolidBrush hbg(Color(210, 20, 24, 30));
                g.FillPath(&hbg, &hp);
                SolidBrush htxt(Color(255, 255, 255, 255));
                StringFormat sf;
                sf.SetAlignment(StringAlignmentCenter);
                sf.SetLineAlignment(StringAlignmentCenter);
                g.DrawString(m_hudText, -1, &hudFont, hudRect, &sf, &htxt);
            }
        }
    }

    POINT ptDst = { rcWin.left, rcWin.top };
    SIZE szWnd = { w, h };
    POINT ptSrc = { 0, 0 };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, m_alpha, AC_SRC_ALPHA };
    UpdateLayeredWindow(m_hwnd, hdcScreen, &ptDst, &szWnd, hdcMem, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
}

void PinnedWindow::ShowContextMenu(POINT screenPt) {
    HMENU hMenu = CreatePopupMenu();
    AppendMenuW(hMenu, MF_STRING, ID_PIN_COPY, L"複製圖片\tCtrl+C");
    AppendMenuW(hMenu, MF_STRING, ID_PIN_SAVE, L"另存新檔...\tCtrl+S");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, ID_PIN_ORIGINAL_SIZE, L"1:1 原始大小\t雙擊");
    AppendMenuW(hMenu, MF_STRING, ID_PIN_ROTATE_90, L"順時針旋轉 90°\tR");
    bool isRotated = (std::abs(m_angleDeg) > 0.1 && std::abs(m_angleDeg - 360.0) > 0.1);
    AppendMenuW(hMenu, MF_STRING | (isRotated ? 0 : MF_GRAYED), ID_PIN_ROTATE_RESET, L"重設旋轉角度 (0°)\t0");
    AppendMenuW(hMenu, MF_STRING, ID_PIN_ADJUST, L"影像調整 (亮度 / 對比 / 透明度)...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING | (m_topmost ? MF_CHECKED : 0), ID_PIN_TOPMOST, L"永遠置頂\tT");

    HMENU hAlpha = CreatePopupMenu();
    AppendMenuW(hAlpha, MF_STRING | (m_alpha >= 250 ? MF_CHECKED : 0), ID_PIN_ALPHA_100, L"100%");
    AppendMenuW(hAlpha, MF_STRING | (m_alpha >= 195 && m_alpha < 215 ? MF_CHECKED : 0), ID_PIN_ALPHA_80, L"80%");
    AppendMenuW(hAlpha, MF_STRING | (m_alpha >= 145 && m_alpha < 165 ? MF_CHECKED : 0), ID_PIN_ALPHA_60, L"60%");
    AppendMenuW(hAlpha, MF_STRING | (m_alpha >= 95 && m_alpha < 115 ? MF_CHECKED : 0), ID_PIN_ALPHA_40, L"40%");
    AppendMenuW(hAlpha, MF_STRING | (m_alpha < 65 ? MF_CHECKED : 0), ID_PIN_ALPHA_20, L"20%");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hAlpha, L"透明度 (Ctrl+滾輪)");

    AppendMenuW(hMenu, MF_STRING | (m_clickThrough ? MF_CHECKED : 0), ID_PIN_CLICK_THROUGH, L"滑鼠穿透模式");
    AppendMenuW(hMenu, MF_STRING | (m_shaded ? MF_CHECKED : 0), ID_PIN_SHADE, m_shaded ? L"展開視窗" : L"收合為標題條");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, ID_PIN_CLOSE, L"關閉\tEsc");
    if (PinnedWindowManager::Count() > 1) {
        AppendMenuW(hMenu, MF_STRING, ID_PIN_CLOSE_ALL, L"關閉全部釘選視窗");
    }

    SetForegroundWindow(m_hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, m_hwnd, NULL);
    DestroyMenu(hMenu);
}

LRESULT CALLBACK PinnedWindow::WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    PinnedWindow* pThis = nullptr;
    if (uMsg == WM_NCCREATE) {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lp);
        pThis = reinterpret_cast<PinnedWindow*>(cs->lpCreateParams);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
        if (pThis) pThis->m_hwnd = hwnd;
    } else {
        pThis = reinterpret_cast<PinnedWindow*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->HandleMessage(uMsg, wp, lp);
    }
    return DefWindowProcW(hwnd, uMsg, wp, lp);
}

LRESULT PinnedWindow::HandleMessage(UINT uMsg, WPARAM wp, LPARAM lp) {
    switch (uMsg) {
    case WM_ACTIVATE:
        m_isFocused = (LOWORD(wp) != WA_INACTIVE);
        RenderLayered();
        return 0;

    case WM_DPICHANGED:
        {
            const RECT* prc = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(m_hwnd, NULL, prc->left, prc->top,
                prc->right - prc->left, prc->bottom - prc->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            RenderLayered();
        }
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            if (m_hoveredCorner >= 0 || m_isRotating) {
                SetCursor(LoadCursor(NULL, IDC_HAND));
                return TRUE;
            }
            if (m_hoveredEdge >= 0 || m_isResizing) {
                int edgeType = m_isResizing ? m_resizeEdgeType : m_hoveredEdge;
                double worldAng = NormalizeAngle(m_angleDeg + (edgeType == 1 ? 90.0 : 0.0));
                double modAng = std::fmod(worldAng, 180.0);
                LPCWSTR curId = IDC_SIZEWE;
                if (modAng >= 22.5 && modAng < 67.5) curId = IDC_SIZENWSE;
                else if (modAng >= 67.5 && modAng < 112.5) curId = IDC_SIZENS;
                else if (modAng >= 112.5 && modAng < 157.5) curId = IDC_SIZENESW;
                SetCursor(LoadCursor(NULL, curId));
                return TRUE;
            }
        }
        break;

    case WM_NCHITTEST:
        return HTCLIENT;

    case WM_SIZE:
        if (!m_isRotating && !m_isResizing) {
            RenderLayered();
        }
        return 0;

    case WM_MOVE:
        return 0;

    case WM_MOUSEMOVE:
        {
            KillTimer(m_hwnd, IDT_HOVER_LEAVE);
            if (!m_tracking) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hwnd, 0 };
                TrackMouseEvent(&tme);
                m_tracking = true;
                if (!m_isHovered) {
                    m_isHovered = true;
                    if (!m_isRotating && !m_isResizing) RenderLayered();
                }
            }

            if (m_isRotating && GetCapture() == m_hwnd) {
                POINT ptCur;
                GetCursorPos(&ptCur);
                double ptrDeg = std::atan2((double)(ptCur.y - m_rotCenterScreenY),
                                           (double)(ptCur.x - m_rotCenterScreenX)) * 180.0 / kPi;
                double nextAngle = NormalizeAngle(m_rotStartAngleDeg + (ptrDeg - m_rotStartPointerDeg));

                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (shift) {
                    nextAngle = NormalizeAngle(std::round(nextAngle / 15.0) * 15.0);
                } else {
                    double nearest45 = std::round(nextAngle / 45.0) * 45.0;
                    if (std::abs(nextAngle - nearest45) <= 2.5) {
                        nextAngle = NormalizeAngle(nearest45);
                    }
                }

                m_angleDeg = nextAngle;
                int newW = 0, newH = 0;
                ComputeBoundingBox(m_angleDeg, m_zoomScale, newW, newH);
                int newX = m_rotCenterScreenX - newW / 2;
                int newY = m_rotCenterScreenY - newH / 2;
                RECT nextRc = { newX, newY, newX + newW, newY + newH };

                swprintf_s(m_hudText, L"旋轉 %d°", (int)std::lround(m_angleDeg));
                m_showHud = true;
                SetTimer(m_hwnd, IDT_HUD_FADE, 1200, NULL);
                RenderLayered(&nextRc);
                return 0;
            }

            if (m_isResizing && GetCapture() == m_hwnd && m_sourceBitmap) {
                POINT ptCur;
                GetCursorPos(&ptCur);
                double dx = (double)(ptCur.x - m_rotCenterScreenX);
                double dy = (double)(ptCur.y - m_rotCenterScreenY);
                double rad = -m_angleDeg * kPi / 180.0;
                double lx = dx * std::cos(rad) - dy * std::sin(rad);
                double ly = dx * std::sin(rad) + dy * std::cos(rad);
                double curDist = (m_resizeEdgeType == 0) ? std::abs(lx) : std::abs(ly);

                double ratio = curDist / (std::max)(8.0, m_resizeStartDist);
                double nextScale = (std::max)(0.15, (std::min)(4.0, m_resizeStartScale * ratio));

                UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
                int minDim = DpiHelper::Scale(64, dpi);
                int newW = 0, newH = 0;
                ComputeBoundingBox(m_angleDeg, nextScale, newW, newH);
                if (newW < minDim && newH < minDim) {
                    int unitW = 0, unitH = 0;
                    ComputeBoundingBox(m_angleDeg, 1.0, unitW, unitH);
                    int maxUnit = (std::max)(1, (std::max)(unitW, unitH));
                    nextScale = (std::max)(nextScale, (double)minDim / (double)maxUnit);
                    ComputeBoundingBox(m_angleDeg, nextScale, newW, newH);
                }

                m_zoomScale = nextScale;
                int newX = m_rotCenterScreenX - newW / 2;
                int newY = m_rotCenterScreenY - newH / 2;
                RECT nextRc = { newX, newY, newX + newW, newY + newH };

                int pct = (int)std::lround(m_zoomScale * 100.0);
                swprintf_s(m_hudText, L"%d%%", pct);
                m_showHud = true;
                SetTimer(m_hwnd, IDT_HUD_FADE, 1200, NULL);
                RenderLayered(&nextRc);
                return 0;
            }

            UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            RECT rc = { 0 };
            GetClientRect(m_hwnd, &rc);

            int hitBtn = HitTestMicroButton(x, y, dpi);
            int hitCorner = (hitBtn < 0) ? HitTestRotateCorner(x, y, rc.right, rc.bottom, dpi) : -1;
            int hitEdge = (hitBtn < 0 && hitCorner < 0) ? HitTestResizeEdge(x, y, rc.right, rc.bottom, dpi) : -1;
            if (hitBtn != m_hoveredMicroBtn || hitCorner != m_hoveredCorner || hitEdge != m_hoveredEdge) {
                m_hoveredMicroBtn = hitBtn;
                m_hoveredCorner = hitCorner;
                m_hoveredEdge = hitEdge;
                RenderLayered();
            }

            if (GetCapture() == m_hwnd && !m_isRotating && !m_isResizing) {
                POINT ptCur;
                GetCursorPos(&ptCur);
                int dx = abs(ptCur.x - m_initialRect.left);
                int dy = abs(ptCur.y - m_initialRect.top);
                int cxDrag = DpiHelper::Scale(4, dpi);
                if (dx > cxDrag || dy > cxDrag) {
                    ReleaseCapture();
                    SendMessage(m_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
            }
        }
        return 0;

    case WM_MOUSELEAVE:
        m_tracking = false;
        m_hoveredMicroBtn = -1;
        m_hoveredCorner = -1;
        m_hoveredEdge = -1;
        if (!m_isRotating && !m_isResizing) {
            SetTimer(m_hwnd, IDT_HOVER_LEAVE, 600, NULL);
        }
        return 0;

    case WM_LBUTTONDOWN:
        {
            SetFocus(m_hwnd);
            UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int hit = HitTestMicroButton(x, y, dpi);
            if (hit >= 0) {
                ExecuteMicroAction(hit);
                return 0;
            }

            RECT rc = { 0 };
            GetClientRect(m_hwnd, &rc);
            int corner = HitTestRotateCorner(x, y, rc.right, rc.bottom, dpi);
            if (corner >= 0) {
                RECT rcWin = { 0 };
                GetWindowRect(m_hwnd, &rcWin);
                m_rotCenterScreenX = (rcWin.left + rcWin.right) / 2;
                m_rotCenterScreenY = (rcWin.top + rcWin.bottom) / 2;
                POINT pt;
                GetCursorPos(&pt);
                m_rotStartPointerDeg = std::atan2((double)(pt.y - m_rotCenterScreenY),
                                                  (double)(pt.x - m_rotCenterScreenX)) * 180.0 / kPi;
                m_rotStartAngleDeg = m_angleDeg;
                m_isRotating = true;
                SetCapture(m_hwnd);
                RenderLayered();
                return 0;
            }

            int edge = HitTestResizeEdge(x, y, rc.right, rc.bottom, dpi);
            if (edge >= 0 && m_sourceBitmap) {
                RECT rcWin = { 0 };
                GetWindowRect(m_hwnd, &rcWin);
                m_rotCenterScreenX = (rcWin.left + rcWin.right) / 2;
                m_rotCenterScreenY = (rcWin.top + rcWin.bottom) / 2;
                POINT pt;
                GetCursorPos(&pt);
                double dx = (double)(pt.x - m_rotCenterScreenX);
                double dy = (double)(pt.y - m_rotCenterScreenY);
                double rad = -m_angleDeg * kPi / 180.0;
                double lx = dx * std::cos(rad) - dy * std::sin(rad);
                double ly = dx * std::sin(rad) + dy * std::cos(rad);
                m_resizeEdgeType = edge;
                m_resizeStartScale = m_zoomScale;
                m_resizeStartDist = (edge == 0) ? std::abs(lx) : std::abs(ly);
                m_isResizing = true;
                SetCapture(m_hwnd);
                RenderLayered();
                return 0;
            }

            POINT pt;
            GetCursorPos(&pt);
            m_initialRect.left = pt.x;
            m_initialRect.top = pt.y;
            SetCapture(m_hwnd);
        }
        return 0;

    case WM_LBUTTONUP:
        if (GetCapture() == m_hwnd) {
            ReleaseCapture();
        }
        if (m_isRotating || m_isResizing) {
            m_isRotating = false;
            m_isResizing = false;
            m_isHovered = true;
            SetTimer(m_hwnd, IDT_HOVER_LEAVE, 700, NULL);
            RenderLayered();
        }
        return 0;

    case WM_LBUTTONDBLCLK:
        {
            UINT dpi = DpiHelper::GetWindowDpi(m_hwnd);
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int hit = HitTestMicroButton(x, y, dpi);
            if (hit >= 0) {
                ExecuteMicroAction(hit);
                return 0;
            }
            RECT rc = { 0 };
            GetClientRect(m_hwnd, &rc);
            if (HitTestRotateCorner(x, y, rc.right, rc.bottom, dpi) >= 0) {
                ResetRotation();
                return 0;
            }
            if (m_shaded) SetShaded(false);
            else RestoreOriginalSize();
        }
        return 0;

    case WM_RBUTTONUP:
        {
            POINT pt;
            GetCursorPos(&pt);
            ShowContextMenu(pt);
        }
        return 0;

    case WM_MOUSEWHEEL:
        {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (ctrl) {
                int step = (delta > 0) ? 20 : -20;
                int nextAlpha = (std::max)(51, (std::min)(255, (int)m_alpha + step));
                SetAlpha((BYTE)nextAlpha);
            } else if (shift) {
                int step = (delta > 0) ? 5 : -5;
                SetAdjustments(m_brightness + step, m_contrast, m_grayscale, m_invert);
                wchar_t buf[32];
                swprintf_s(buf, L"亮度 %+d%%", m_brightness);
                ShowHud(buf);
            } else {
                ZoomByFactor(delta > 0 ? 1.1 : (1.0 / 1.1));
            }
        }
        return 0;

    case WM_KEYDOWN:
        {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (wp == VK_ESCAPE) {
                Close();
            } else if (ctrl && wp == 'C') {
                CopyToClipboard();
            } else if (ctrl && wp == 'S') {
                SaveToFile();
            } else if (wp == 'R') {
                Rotate90();
            } else if (wp == 'T') {
                SetTopmost(!m_topmost);
            } else if (wp == '0') {
                ResetRotation();
            } else if (wp == '1') {
                RestoreOriginalSize();
            }
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PIN_COPY: CopyToClipboard(); break;
        case ID_PIN_SAVE: SaveToFile(); break;
        case ID_PIN_ORIGINAL_SIZE: RestoreOriginalSize(); break;
        case ID_PIN_ROTATE_90: Rotate90(); break;
        case ID_PIN_ROTATE_RESET: ResetRotation(); break;
        case ID_PIN_ADJUST: ShowAdjustPopup(); break;
        case ID_PIN_TOPMOST: SetTopmost(!m_topmost); break;
        case ID_PIN_ALPHA_100: SetAlpha(255); break;
        case ID_PIN_ALPHA_80: SetAlpha(204); break;
        case ID_PIN_ALPHA_60: SetAlpha(153); break;
        case ID_PIN_ALPHA_40: SetAlpha(102); break;
        case ID_PIN_ALPHA_20: SetAlpha(51); break;
        case ID_PIN_CLICK_THROUGH: SetClickThrough(!m_clickThrough); break;
        case ID_PIN_SHADE: SetShaded(!m_shaded); break;
        case ID_PIN_CLOSE: Close(); break;
        case ID_PIN_CLOSE_ALL: PinnedWindowManager::CloseAll(); break;
        }
        return 0;

    case WM_TIMER:
        if (wp == IDT_HUD_FADE) {
            KillTimer(m_hwnd, IDT_HUD_FADE);
            m_showHud = false;
            RenderLayered();
        } else if (wp == IDT_HOVER_LEAVE) {
            KillTimer(m_hwnd, IDT_HOVER_LEAVE);
            POINT pt;
            GetCursorPos(&pt);
            RECT rcWin = { 0 };
            GetWindowRect(m_hwnd, &rcWin);
            if (!PtInRect(&rcWin, pt)) {
                m_isHovered = false;
                m_hoveredMicroBtn = -1;
                m_hoveredCorner = -1;
                RenderLayered();
            }
        }
        return 0;

    case WM_PAINT:
        {
            PAINTSTRUCT ps;
            BeginPaint(m_hwnd, &ps);
            EndPaint(m_hwnd, &ps);
        }
        return 0;

    case WM_NCDESTROY:
        SetWindowLongPtr(m_hwnd, GWLP_USERDATA, 0);
        m_hwnd = NULL;
        PinnedWindowManager::NotifyDestroyed(this);
        delete this;
        return 0;
    }
    return DefWindowProcW(m_hwnd, uMsg, wp, lp);
}

namespace PinnedWindowManager {

PinnedWindow* Create(HINSTANCE hInstance, HBITMAP hbm, const RECT& screenRect) {
    Gdiplus::Bitmap* owned = CloneFromHBitmap(hbm);
    if (!owned) return nullptr;

    PinnedWindow* win = new PinnedWindow(hInstance, owned, screenRect);
    if (!win->Create()) {
        delete win;
        return nullptr;
    }
    GetPinnedList().push_back(win);
    return win;
}

void NotifyDestroyed(PinnedWindow* win) {
    auto& list = GetPinnedList();
    list.erase(std::remove(list.begin(), list.end(), win), list.end());
}

void ShowAll(bool show) {
    for (auto* w : GetPinnedList()) {
        if (w) w->ShowWindowVisible(show);
    }
}

void DisableAllClickThrough() {
    for (auto* w : GetPinnedList()) {
        if (w && w->IsClickThrough()) w->SetClickThrough(false);
    }
}

void CloseAll() {
    auto copy = GetPinnedList();
    for (auto* w : copy) {
        if (w) w->Close();
    }
}

int Count() {
    return (int)GetPinnedList().size();
}

bool HasClickThrough() {
    for (auto* w : GetPinnedList()) {
        if (w && w->IsClickThrough()) return true;
    }
    return false;
}

} // namespace PinnedWindowManager
