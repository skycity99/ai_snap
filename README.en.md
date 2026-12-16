# AI Snap

[繁體中文](README.md) | [English](README.en.md) | [日本語](README.ja.md)

**AI Snap** is a lightweight, native Windows screen capture, live annotation, and screen recording tool built with C++20, Win32, GDI+, Direct3D 11 / DXGI, and Windows Media Foundation. It features **Per-Monitor DPI v2** awareness for crisp rendering and accurate coordinate mapping across multi-monitor and mixed-DPI setups.

---

## Preview

### Floating Launcher Bar (7 Quick Actions)
![Floating Launcher Bar](docs/images/launcher-toolbar.png)

From left to right:
1. **Region Capture** (`Alt + 1`)
2. **Fullscreen Capture** (`Alt + 2`)
3. **Delayed Region Capture**
4. **Delayed Fullscreen Capture**
5. **Fullscreen Recording**
6. **Region Recording**
7. **Close**

### Capture Annotation & Floating Toolbar
![Capture Annotation Demo](docs/images/capture-annotation-demo.png)

![Annotation Toolbar](docs/images/annotation-toolbar.png)

Supports rectangles, ellipses/circles, text input, freehand pen, and arrows with customizable color and stroke width, plus Undo/Redo, copy to clipboard, and save to file.

---

## Key Features

- **Per-Monitor DPI v2**: Configured in `src/app.manifest` (`PerMonitorV2`) for sharp UI and accurate region selection on multi-monitor, high-DPI displays.
- **Flexible Capture Modes**: Region capture, fullscreen capture, and countdown delayed capture (region or fullscreen).
- **Instant Annotation**: Annotate directly on captured regions with shapes, arrows, freehand pen, and text, backed by Undo/Redo history.
- **Screen Recording**: Fullscreen and region recording powered by DXGI / Direct3D 11 and Media Foundation, complete with a recording toolbar and configuration dialog.
- **Global Hotkeys**:
  - `Alt + 1`: Region Capture
  - `Alt + 2`: Fullscreen Capture

---

## Project Structure

```text
ai_snap/
├── build.bat                      # Auto-detects MSVC & Windows SDK and builds the app
├── docs/images/                   # Documentation screenshots
├── icon/                          # Application and toolbar icon assets
└── src/
    ├── main.cpp                   # Main window, hotkeys, capture, and annotation logic
    ├── ScreenRecorder.cpp / .h    # Screen recording engine (DXGI / D3D11 / Media Foundation)
    ├── RecordingToolbar.cpp / .h  # Recording control toolbar
    ├── RecordingConfigDialog.*    # Recording configuration dialog
    ├── CountdownOverlay.cpp / .h  # Countdown overlay window
    ├── DelayDialog.cpp / .h       # Delay timer dialog
    ├── TextDialog.cpp / .h        # Annotation text input dialog
    ├── PromptDialog.cpp / .h      # Prompt dialog
    ├── OverlayWindow.cpp / .h     # Overlay window
    ├── Shape.h                    # Annotation shape definitions
    ├── DpiHelper.h                # Per-Monitor DPI helpers
    ├── app.rc / resource.h        # Windows resource definitions
    └── app.manifest               # PerMonitorV2 DPI manifest
```

---

## Building

### Prerequisites
- Windows 10 / 11 (x64)
- Visual Studio 2019 / 2022 (with MSVC C++ build tools)
- Windows 10 / 11 SDK

### Build Command
Run `build.bat` from the repository root to automatically locate `vcvars64.bat` and the Windows SDK:

```bat
build.bat
```

On success, the executable is generated at:

```text
bin\screen_tool.exe
```
