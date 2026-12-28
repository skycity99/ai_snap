#pragma once

#include <windows.h>
#include <gdiplus.h>
#include <vector>

class PinnedWindow {
public:
    PinnedWindow(HINSTANCE hInstance, Gdiplus::Bitmap* pOwnedBitmap, const RECT& screenRect);
    ~PinnedWindow();

    bool Create();
    HWND GetHwnd() const { return m_hwnd; }

    void SetTopmost(bool topmost);
    bool IsTopmost() const { return m_topmost; }

    void SetAlpha(BYTE alpha);
    BYTE GetAlpha() const { return m_alpha; }

    void SetClickThrough(bool enable);
    bool IsClickThrough() const { return m_clickThrough; }

    void SetShaded(bool shaded);
    bool IsShaded() const { return m_shaded; }

    void SetAdjustments(int brightness, int contrast, bool grayscale, bool invert);
    int GetBrightness() const { return m_brightness; }
    int GetContrast() const { return m_contrast; }
    bool IsGrayscale() const { return m_grayscale; }
    bool IsInvert() const { return m_invert; }
    void ResetAdjustments();

    void Rotate90();
    void ResetRotation();
    void RestoreOriginalSize();
    void CopyToClipboard();
    void SaveToFile();
    void ShowAdjustPopup();
    void ShowWindowVisible(bool show);
    void Close();

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT uMsg, WPARAM wp, LPARAM lp);

    void RenderLayered(const RECT* overrideRect = nullptr);
    void ShowContextMenu(POINT screenPt);
    void ShowHud(const wchar_t* text);
    void ZoomByFactor(double factor);
    void BuildColorMatrix(Gdiplus::ColorMatrix& cm) const;
    Gdiplus::Bitmap* CreateExportBitmap() const;
    void ComputeBoundingBox(double angleDeg, double scale, int& outW, int& outH) const;
    void GetRotatedCornersClient(int winW, int winH, Gdiplus::PointF outCorners[4]) const;
    int HitTestRotateCorner(int x, int y, int winW, int winH, UINT dpi) const;
    int HitTestResizeEdge(int x, int y, int winW, int winH, UINT dpi) const;
    int HitTestMicroButton(int x, int y, UINT dpi) const;
    void GetMicroBarRect(RECT& outRect, int count, UINT dpi) const;
    void ExecuteMicroAction(int action);

    HINSTANCE m_hInstance;
    HWND m_hwnd;
    HWND m_adjustHwnd;
    Gdiplus::Bitmap* m_sourceBitmap;

    RECT m_initialRect;
    RECT m_unshadedRect;
    bool m_isHovered;
    bool m_tracking;
    int m_hoveredMicroBtn;
    int m_hoveredCorner; // -1: none, 0..3: TL, TR, BR, BL
    int m_hoveredEdge;   // -1: none, 0: local X edge, 1: local Y edge
    bool m_isFocused;

    bool m_isRotating;
    bool m_isResizing;
    int m_resizeEdgeType;
    double m_resizeStartScale;
    double m_resizeStartDist;
    double m_rotStartPointerDeg;
    double m_rotStartAngleDeg;
    int m_rotCenterScreenX;
    int m_rotCenterScreenY;

    bool m_topmost;
    bool m_clickThrough;
    bool m_shaded;
    BYTE m_alpha; // 51..255

    int m_brightness; // -100..100
    int m_contrast;   // -50..100
    bool m_grayscale;
    bool m_invert;
    double m_angleDeg;
    double m_zoomScale;

    wchar_t m_hudText[64];
    bool m_showHud;
};

namespace PinnedWindowManager {
    PinnedWindow* Create(HINSTANCE hInstance, HBITMAP hbm, const RECT& screenRect);
    void NotifyDestroyed(PinnedWindow* win);
    void ShowAll(bool show);
    void DisableAllClickThrough();
    void CloseAll();
    int Count();
    bool HasClickThrough();
}
