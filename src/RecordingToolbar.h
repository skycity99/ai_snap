#pragma once
#include <windows.h>
#include <functional>
#include <string>

class RecordingToolbar {
public:
    RecordingToolbar(HINSTANCE hInstance);
    ~RecordingToolbar();

    bool Create();
    void Show();
    void Hide();
    void UpdateStatus(long long durationMs, long long fileSizeBytes);
    void SetPosition(int x, int y);
    void PositionOnMonitor(HMONITOR hMon, int desiredCenterX, int desiredTopY);
    static void GetScaledSize(UINT dpi, int& outW, int& outH);

    void SetCallbacks(std::function<void()> onPause, std::function<void()> onResume, std::function<void()> onStop);
    void SetPaused(bool paused);

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    void OnPaint(HDC hdc);
    void OnLButtonDown(int x, int y);
    void OnLButtonUp(int x, int y);
    void OnMouseMove(int x, int y);
    void GetButtonRects(RECT& r1, RECT& r2) const;

    std::wstring FormatDuration(long long ms);
    std::wstring FormatSize(long long bytes);

private:
    HINSTANCE m_hInstance;
    HWND m_hwnd;

    std::function<void()> m_onPause;
    std::function<void()> m_onResume;
    std::function<void()> m_onStop;

    bool m_isPaused;
    long long m_durationMs;
    long long m_fileSizeBytes;

    // UI State
    int m_hoveredBtn; // 0: Pause/Resume, 1: Stop
    bool m_isDragging;
    bool m_tracking;
    POINT m_lastMouse;
};
