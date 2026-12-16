# AI Snap

[繁體中文](README.md) | [English](README.en.md) | [日本語](README.ja.md)

**AI Snap** 是一款輕量級、原生開發的 Windows 螢幕截圖、即時標註與螢幕錄影工具，使用 C++20 與 Win32 / GDI+ / Direct3D 11 / DXGI / Media Foundation 建置，並支援 **Per-Monitor DPI v2**，在多螢幕與高解析度縮放環境下仍可保持清晰顯示與精準座標對齊。

---

## 介面預覽

### 浮動功能列（7 項快速操作）
![浮動功能列](docs/images/launcher-toolbar.png)

由左至右依序為：
1. **區域截圖** (`Alt + 1`)
2. **螢幕截圖** (`Alt + 2`)
3. **倒數截圖（區）**
4. **倒數截圖（全）**
5. **螢幕錄影**
6. **區域錄影**
7. **關閉**

### 截圖標註與浮動工具列
![截圖標註示範](docs/images/capture-annotation-demo.png)

![標註工具列](docs/images/annotation-toolbar.png)

支援矩形、圓形／橢圓、文字輸入、自由畫筆、箭頭繪製，並可調整顏色與線條粗細，支援復原（Undo）／重做（Redo）、複製至剪貼簿與另存圖檔。

---

## 主要功能

- **多螢幕高 DPI 支援**：於 `src/app.manifest` 啟用 `PerMonitorV2`，正確處理不同縮放比例螢幕間的座標與視窗尺寸。
- **多元截圖模式**：支援自選區域截圖、全螢幕截圖，以及倒數計時截圖（區域／全螢幕）。
- **即時標註編輯**：截圖後直接於選取框上進行圖形、箭頭、畫筆與文字標註，並支援 Undo / Redo。
- **螢幕錄影**：透過 DXGI / Direct3D 11 與 Windows Media Foundation 進行全螢幕或自選區域錄影，並附帶錄影控制工具列與設定對話框。
- **全域快捷鍵**：
  - `Alt + 1`：區域截圖
  - `Alt + 2`：螢幕截圖

---

## 專案結構

```text
ai_snap/
├── build.bat                      # 自動偵測 MSVC 與 Windows SDK 的建置腳本
├── docs/images/                   # 說明文件預覽圖
├── icon/                          # 應用程式與工具列圖示資源
└── src/
    ├── main.cpp                   # 主視窗、快捷鍵、截圖與標註邏輯
    ├── ScreenRecorder.cpp / .h    # 螢幕錄影核心（DXGI / D3D11 / Media Foundation）
    ├── RecordingToolbar.cpp / .h  # 錄影控制工具列
    ├── RecordingConfigDialog.*    # 錄影設定對話框
    ├── CountdownOverlay.cpp / .h  # 倒數計時遮罩
    ├── DelayDialog.cpp / .h       # 倒數秒數設定對話框
    ├── TextDialog.cpp / .h        # 標註文字輸入對話框
    ├── PromptDialog.cpp / .h      # 提示對話框
    ├── OverlayWindow.cpp / .h     # 覆蓋層視窗
    ├── Shape.h                    # 標註圖形資料結構
    ├── DpiHelper.h                # Per-Monitor DPI 輔助工具
    ├── app.rc / resource.h        # Windows 資源定義
    └── app.manifest               # PerMonitorV2 DPI 宣告
```

---

## 建置方式

### 系統需求
- Windows 10 / 11 (x64)
- Visual Studio 2019 / 2022（含 MSVC C++ 建置工具）
- Windows 10 / 11 SDK

### 編譯指令
在專案根目錄執行建置腳本即可自動偵測 `vcvars64.bat` 與 Windows SDK：

```bat
build.bat
```

建置成功後，執行檔將輸出至：

```text
bin\screen_tool.exe
```
