#pragma once
#include <windows.h>
#include <functional>
#include <string>

class CountdownOverlay {
public:
    CountdownOverlay(HINSTANCE hInstance);
    ~CountdownOverlay();

    bool Create();
    void Start(int seconds,
               const std::wstring& modeLabel,
               HMONITOR hMon,
               std::function<void()> onFinished,
               std::function<void()> onCancelled);
    void Cancel();
    bool IsActive() const { return m_active; }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    void OnTimer();
    void Render();
    void StopInternal();

private:
    static constexpr UINT_PTR ID_TIMER_TICK = 1;
    static constexpr int ID_HOTKEY_ESC = 9001;

    HINSTANCE m_hInstance;
    HWND m_hwnd;
    bool m_active;
    ULONGLONG m_startTick;
    ULONGLONG m_totalMs;
    UINT m_dpi;
    int m_width;
    int m_height;
    std::wstring m_modeLabel;
    std::function<void()> m_onFinished;
    std::function<void()> m_onCancelled;
};
