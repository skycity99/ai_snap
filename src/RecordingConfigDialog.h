#pragma once
#include <windows.h>
#include "ScreenRecorder.h"

class RecordingConfigDialog {
public:
    // Returns true if User clicked Record, false if cancelled.
    // Fills out config.
    static bool Show(HWND parent, RecorderConfig& config);

private:
    static LRESULT CALLBACK DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp);
    static void LayoutControls(HWND hwnd, UINT dpi);

    // Controls
    static const int IDC_BTN_BROWSE = 401;
    static const int IDC_EDIT_PATH = 402;
    static const int IDC_COMBO_CODEC = 403;
    static const int IDC_CHECK_AUDIO = 405;
    static const int IDC_BTN_RECORD = 406;
    static const int IDC_BTN_CANCEL = 407;
    static const int IDC_COMBO_V_BITRATE = 408;
    static const int IDC_COMBO_V_FPS = 409;
    static const int IDC_COMBO_A_CODEC = 410;
    static const int IDC_COMBO_A_BITRATE = 411;
    static const int IDC_CHECK_MIC = 412;

    static const int IDC_LBL_PATH = 413;
    static const int IDC_LBL_VCODEC = 414;
    static const int IDC_LBL_VBIT = 415;
    static const int IDC_LBL_FPS = 416;
    static const int IDC_LBL_ACODEC = 417;
    static const int IDC_LBL_ABIT = 418;
};
