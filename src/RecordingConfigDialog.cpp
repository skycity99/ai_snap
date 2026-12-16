#include "RecordingConfigDialog.h"
#include "DpiHelper.h"
#include <commdlg.h>
#include <shlobj.h>

static RecorderConfig* g_pConfig = NULL;
static bool g_result = false;
static HFONT g_hRecDlgFont = NULL;

void RecordingConfigDialog::LayoutControls(HWND hwnd, UINT dpi) {
    if (g_hRecDlgFont) {
        DeleteObject(g_hRecDlgFont);
        g_hRecDlgFont = NULL;
    }
    g_hRecDlgFont = DpiHelper::CreateUiFont(dpi, 9, FW_NORMAL);

    auto S = [dpi](int v) { return DpiHelper::Scale(v, dpi); };

    int xMargin = 20;
    int labelW = 95;
    int browseW = 86;
    int dlgW = 540;
    int editW = dlgW - xMargin * 2 - labelW - browseW - 10;

    // Row 1: Path
    int y = 22;
    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_PATH),   NULL, S(xMargin), S(y + 3), S(labelW), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_EDIT_PATH),  NULL, S(xMargin + labelW), S(y), S(editW), S(25), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_BROWSE), NULL, S(xMargin + labelW + editW + 10), S(y), S(browseW), S(25), SWP_NOZORDER);

    // Row 2: Video Codec & Bitrate
    y += 44;
    int codecW = 160;
    int bitLabelX = xMargin + labelW + codecW + 20;
    int bitLabelW = 60;
    int bitComboW = dlgW - xMargin - (bitLabelX + bitLabelW);

    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_VCODEC),      NULL, S(xMargin), S(y + 3), S(labelW), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_COMBO_CODEC),     NULL, S(xMargin + labelW), S(y), S(codecW), S(140), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_VBIT),        NULL, S(bitLabelX), S(y + 3), S(bitLabelW), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_COMBO_V_BITRATE), NULL, S(bitLabelX + bitLabelW), S(y), S(bitComboW), S(140), SWP_NOZORDER);

    // Row 3: FPS
    y += 42;
    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_FPS),     NULL, S(xMargin), S(y + 3), S(labelW), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_COMBO_V_FPS), NULL, S(xMargin + labelW), S(y), S(110), S(140), SWP_NOZORDER);

    // Row 4: Audio Checkboxes
    y += 40;
    int checkW = 220;
    SetWindowPos(GetDlgItem(hwnd, IDC_CHECK_AUDIO), NULL, S(xMargin), S(y), S(checkW), S(22), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_CHECK_MIC),   NULL, S(xMargin + checkW + 10), S(y), S(checkW), S(22), SWP_NOZORDER);

    // Row 5: Audio Settings
    y += 40;
    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_ACODEC),      NULL, S(xMargin), S(y + 3), S(labelW), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_COMBO_A_CODEC),   NULL, S(xMargin + labelW), S(y), S(codecW), S(140), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_LBL_ABIT),        NULL, S(bitLabelX), S(y + 3), S(bitLabelW), S(20), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_COMBO_A_BITRATE), NULL, S(bitLabelX + bitLabelW), S(y), S(bitComboW), S(140), SWP_NOZORDER);

    // Row 6: Buttons
    y += 56;
    int recBtnW = 136;
    int cancelBtnW = 104;
    int btnH = 34;
    int btnGap = 20;
    int startX = (dlgW - (recBtnW + cancelBtnW + btnGap)) / 2;

    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_RECORD), NULL, S(startX), S(y), S(recBtnW), S(btnH), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd, IDC_BTN_CANCEL), NULL, S(startX + recBtnW + btnGap), S(y), S(cancelBtnW), S(btnH), SWP_NOZORDER);

    DpiHelper::ApplyFontToChildren(hwnd, g_hRecDlgFont);
}

// Helper to center on target monitor
static void CenterWindow(HWND hwnd) {
    RECT rcDlg;
    GetWindowRect(hwnd, &rcDlg);
    int w = rcDlg.right - rcDlg.left;
    int h = rcDlg.bottom - rcDlg.top;

    HMONITOR hMon = NULL;
    if (g_pConfig && g_pConfig->hMonitor) {
        hMon = g_pConfig->hMonitor;
    } else if (GetParent(hwnd)) {
        hMon = MonitorFromWindow(GetParent(hwnd), MONITOR_DEFAULTTONEAREST);
    }

    RECT rcTarget = { 0 };
    MONITORINFO mi = { sizeof(mi) };
    if (hMon && GetMonitorInfo(hMon, &mi)) {
        rcTarget = mi.rcWork;
    } else {
        GetWindowRect(GetParent(hwnd), &rcTarget);
    }

    int x = rcTarget.left + (rcTarget.right - rcTarget.left - w) / 2;
    int y = rcTarget.top + (rcTarget.bottom - rcTarget.top - h) / 2;
    DpiHelper::ClampToMonitorWorkArea(x, y, w, h, hMon);

    SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

bool RecordingConfigDialog::Show(HWND parent, RecorderConfig& config) {
    g_pConfig = &config;
    g_result = false;

    // Default Path if empty
    if (config.outputPath.empty()) {
        wchar_t myDocs[MAX_PATH];
        SHGetFolderPath(NULL, CSIDL_MYVIDEO, NULL, SHGFP_TYPE_CURRENT, myDocs);
        std::wstring path = myDocs;
        path += L"\\recording.mp4";
        config.outputPath = path;
    }

    WNDCLASS wc = { 0 };
    if (!GetClassInfo(GetModuleHandle(NULL), L"GravityRecConfigDlg", &wc)) {
        wc.lpfnWndProc = RecordingConfigDialog::DlgProc;
        wc.hInstance = GetModuleHandle(NULL);
        wc.lpszClassName = L"GravityRecConfigDlg";
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClass(&wc);
    }

    HMONITOR hMon = config.hMonitor;
    if (!hMon && parent) {
        hMon = MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST);
    }
    UINT dpi = DpiHelper::GetMonitorDpi(hMon);

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;
    int w = 0, h = 0;
    DpiHelper::AdjustWindowSizeForClient(DpiHelper::Scale(540, dpi), DpiHelper::Scale(305, dpi), style, exStyle, dpi, w, h);

    int x = 0, y = 0;
    MONITORINFO mi = { sizeof(mi) };
    if (hMon && GetMonitorInfo(hMon, &mi)) {
        x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
        y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2;
        DpiHelper::ClampToMonitorWorkArea(x, y, w, h, hMon);
    }

    HWND hwnd = CreateWindowEx(
        exStyle, L"GravityRecConfigDlg", L"Start Recording",
        style,
        x, y, w, h,
        parent, NULL, GetModuleHandle(NULL), NULL
    );

    if (!hwnd) return false;

    CenterWindow(hwnd);
    EnableWindow(parent, FALSE);

    MSG msg;
    bool running = true;
    while (running && GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_QUIT) running = false;
        if (!IsWindow(hwnd)) running = false;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);

    return g_result;
}

LRESULT CALLBACK RecordingConfigDialog::DlgProc(HWND hwnd, UINT uMsg, WPARAM wp, LPARAM lp) {
    if (uMsg == WM_CREATE) {
        // --- Row 1: Path ---
        CreateWindow(L"STATIC", L"Save to:", WS_CHILD | WS_VISIBLE, 0, 0, 90, 20, hwnd, (HMENU)IDC_LBL_PATH, GetModuleHandle(NULL), NULL);
        CreateWindow(L"EDIT", g_pConfig->outputPath.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 200, 25, hwnd, (HMENU)IDC_EDIT_PATH, GetModuleHandle(NULL), NULL);
        CreateWindow(L"BUTTON", L"Browse...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 80, 25, hwnd, (HMENU)IDC_BTN_BROWSE, GetModuleHandle(NULL), NULL);

        // --- Row 2: Video Codec & Bitrate ---
        CreateWindow(L"STATIC", L"Video Codec:", WS_CHILD | WS_VISIBLE, 0, 0, 90, 20, hwnd, (HMENU)IDC_LBL_VCODEC, GetModuleHandle(NULL), NULL);

        HWND hComboCodec = CreateWindow(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 160, 100, hwnd, (HMENU)IDC_COMBO_CODEC, GetModuleHandle(NULL), NULL);
        SendMessage(hComboCodec, CB_ADDSTRING, 0, (LPARAM)L"H.264 (AVC)");
        if (ScreenRecorder::IsHEVCSupported()) SendMessage(hComboCodec, CB_ADDSTRING, 0, (LPARAM)L"H.265 (HEVC)");
        else SendMessage(hComboCodec, CB_ADDSTRING, 0, (LPARAM)L"H.265 (N/A)");
        SendMessage(hComboCodec, CB_SETCURSEL, (g_pConfig->codec == Codec_HEVC && ScreenRecorder::IsHEVCSupported()) ? 1 : 0, 0);

        CreateWindow(L"STATIC", L"Bitrate:", WS_CHILD | WS_VISIBLE, 0, 0, 60, 20, hwnd, (HMENU)IDC_LBL_VBIT, GetModuleHandle(NULL), NULL);

        HWND hComboVBit = CreateWindow(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 150, 100, hwnd, (HMENU)IDC_COMBO_V_BITRATE, GetModuleHandle(NULL), NULL);
        SendMessage(hComboVBit, CB_ADDSTRING, 0, (LPARAM)L"Low (4 Mbps)");
        SendMessage(hComboVBit, CB_ADDSTRING, 0, (LPARAM)L"Medium (8 Mbps)");
        SendMessage(hComboVBit, CB_ADDSTRING, 0, (LPARAM)L"High (16 Mbps)");
        int vBitSel = 1;
        if (g_pConfig->videoBitrate < 6000000) vBitSel = 0;
        else if (g_pConfig->videoBitrate > 12000000) vBitSel = 2;
        SendMessage(hComboVBit, CB_SETCURSEL, vBitSel, 0);

        // --- Row 3: FPS ---
        CreateWindow(L"STATIC", L"FPS:", WS_CHILD | WS_VISIBLE, 0, 0, 90, 20, hwnd, (HMENU)IDC_LBL_FPS, GetModuleHandle(NULL), NULL);
        HWND hComboFps = CreateWindow(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 100, 120, hwnd, (HMENU)IDC_COMBO_V_FPS, GetModuleHandle(NULL), NULL);
        SendMessage(hComboFps, CB_ADDSTRING, 0, (LPARAM)L"10 FPS");
        SendMessage(hComboFps, CB_ADDSTRING, 0, (LPARAM)L"20 FPS");
        SendMessage(hComboFps, CB_ADDSTRING, 0, (LPARAM)L"30 FPS");
        SendMessage(hComboFps, CB_ADDSTRING, 0, (LPARAM)L"60 FPS");
        int fpsSel = 2; // Default 30
        if (g_pConfig->videoFps == 10) fpsSel = 0;
        else if (g_pConfig->videoFps == 20) fpsSel = 1;
        else if (g_pConfig->videoFps == 60) fpsSel = 3;
        SendMessage(hComboFps, CB_SETCURSEL, fpsSel, 0);

        // --- Row 4: Audio Check ---
        HWND hCheck = CreateWindow(L"BUTTON", L"Include System Sound", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 220, 20, hwnd, (HMENU)IDC_CHECK_AUDIO, GetModuleHandle(NULL), NULL);
        SendMessage(hCheck, BM_SETCHECK, g_pConfig->includeAudio ? BST_CHECKED : BST_UNCHECKED, 0);

        HWND hCheckMic = CreateWindow(L"BUTTON", L"Include Microphone", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 220, 20, hwnd, (HMENU)IDC_CHECK_MIC, GetModuleHandle(NULL), NULL);
        SendMessage(hCheckMic, BM_SETCHECK, g_pConfig->includeMic ? BST_CHECKED : BST_UNCHECKED, 0);

        // --- Row 5: Audio Settings ---
        CreateWindow(L"STATIC", L"Audio Codec:", WS_CHILD | WS_VISIBLE, 0, 0, 90, 20, hwnd, (HMENU)IDC_LBL_ACODEC, GetModuleHandle(NULL), NULL);
        HWND hComboACodec = CreateWindow(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 160, 100, hwnd, (HMENU)IDC_COMBO_A_CODEC, GetModuleHandle(NULL), NULL);
        SendMessage(hComboACodec, CB_ADDSTRING, 0, (LPARAM)L"AAC");
        SendMessage(hComboACodec, CB_ADDSTRING, 0, (LPARAM)L"Opus");
        SendMessage(hComboACodec, CB_ADDSTRING, 0, (LPARAM)L"FLAC");
        SendMessage(hComboACodec, CB_SETCURSEL, (int)g_pConfig->audioCodec, 0);

        CreateWindow(L"STATIC", L"Bitrate:", WS_CHILD | WS_VISIBLE, 0, 0, 60, 20, hwnd, (HMENU)IDC_LBL_ABIT, GetModuleHandle(NULL), NULL);
        HWND hComboABit = CreateWindow(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 150, 100, hwnd, (HMENU)IDC_COMBO_A_BITRATE, GetModuleHandle(NULL), NULL);
        SendMessage(hComboABit, CB_ADDSTRING, 0, (LPARAM)L"96 kbps");
        SendMessage(hComboABit, CB_ADDSTRING, 0, (LPARAM)L"128 kbps");
        SendMessage(hComboABit, CB_ADDSTRING, 0, (LPARAM)L"192 kbps");
        int aBitSel = 1;
        if (g_pConfig->audioBitrate == 96000) aBitSel = 0;
        else if (g_pConfig->audioBitrate == 192000) aBitSel = 2;
        SendMessage(hComboABit, CB_SETCURSEL, aBitSel, 0);

        // --- Buttons ---
        CreateWindow(L"BUTTON", L"Start Recording", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 0, 0, 130, 35, hwnd, (HMENU)IDC_BTN_RECORD, GetModuleHandle(NULL), NULL);
        CreateWindow(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 100, 35, hwnd, (HMENU)IDC_BTN_CANCEL, GetModuleHandle(NULL), NULL);

        LayoutControls(hwnd, DpiHelper::GetWindowDpi(hwnd));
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

    if (uMsg == WM_COMMAND) {
        int id = LOWORD(wp);
        if (id == IDC_BTN_BROWSE) {
            wchar_t file[MAX_PATH] = {0};
            OPENFILENAME ofn = {0};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFile = file;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrFilter = L"MP4 Video\0*.mp4\0H.264 Video\0*.h264\0";
            ofn.lpstrDefExt = L"mp4";
            ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;

            if (GetSaveFileName(&ofn)) {
                SetDlgItemText(hwnd, IDC_EDIT_PATH, file);
            }
        } else if (id == IDC_BTN_RECORD) {
            wchar_t buf[MAX_PATH];
            GetDlgItemText(hwnd, IDC_EDIT_PATH, buf, MAX_PATH);
            g_pConfig->outputPath = buf;

            g_pConfig->includeAudio = (IsDlgButtonChecked(hwnd, IDC_CHECK_AUDIO) == BST_CHECKED);
            g_pConfig->includeMic = (IsDlgButtonChecked(hwnd, IDC_CHECK_MIC) == BST_CHECKED);

            HWND hCombo = GetDlgItem(hwnd, IDC_COMBO_CODEC);
            int idx = (int)SendMessage(hCombo, CB_GETCURSEL, 0, 0);
            if (idx == 1) {
                if (ScreenRecorder::IsHEVCSupported()) {
                    g_pConfig->codec = Codec_HEVC;
                } else {
                    MessageBox(hwnd, L"H.265 (HEVC) Encoder is not installed on this system.", L"Error", MB_OK | MB_ICONERROR);
                    return 0;
                }
            } else {
                g_pConfig->codec = Codec_H264;
            }

            int vbIdx = (int)SendMessage(GetDlgItem(hwnd, IDC_COMBO_V_BITRATE), CB_GETCURSEL, 0, 0);
            if (vbIdx == 0) g_pConfig->videoBitrate = 4000000;
            else if (vbIdx == 2) g_pConfig->videoBitrate = 16000000;
            else g_pConfig->videoBitrate = 8000000;

            int fpsIdx = (int)SendMessage(GetDlgItem(hwnd, IDC_COMBO_V_FPS), CB_GETCURSEL, 0, 0);
            int fpsMap[] = { 10, 20, 30, 60 };
            g_pConfig->videoFps = fpsMap[fpsIdx >= 0 ? fpsIdx : 2];

            g_pConfig->audioCodec = (AudioCodec)SendMessage(GetDlgItem(hwnd, IDC_COMBO_A_CODEC), CB_GETCURSEL, 0, 0);
            int abIdx = (int)SendMessage(GetDlgItem(hwnd, IDC_COMBO_A_BITRATE), CB_GETCURSEL, 0, 0);
            int abMap[] = { 96000, 128000, 192000 };
            g_pConfig->audioBitrate = abMap[abIdx >= 0 ? abIdx : 1];

            g_result = true;
            DestroyWindow(hwnd);
        } else if (id == IDC_BTN_CANCEL) {
            g_result = false;
            DestroyWindow(hwnd);
        }
        return 0;
    }

    if (uMsg == WM_CLOSE) {
        g_result = false;
        DestroyWindow(hwnd);
        return 0;
    }

    if (uMsg == WM_DESTROY) {
        if (g_hRecDlgFont) {
            DeleteObject(g_hRecDlgFont);
            g_hRecDlgFont = NULL;
        }
        return 0;
    }

    return DefWindowProc(hwnd, uMsg, wp, lp);
}
