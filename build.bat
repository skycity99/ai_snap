@echo off
setlocal EnableExtensions EnableDelayedExpansion

echo ==========================================
echo Smart Detecting Windows SDK ^& Visual Studio
echo ==========================================

set "WINSDK_DIR="
set "WINSDK_VER="

REM 1. Query Registry for Windows 10/11 SDK root (KitsRoot10)
for %%R in (
    "HKLM\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots"
    "HKLM\SOFTWARE\Microsoft\Windows Kits\Installed Roots"
) do (
    if not defined WINSDK_DIR (
        for /f "tokens=2,*" %%A in ('reg query %%R /v KitsRoot10 2^>nul ^| find /i "KitsRoot10"') do (
            set "WINSDK_DIR=%%B"
        )
    )
)

REM 2. Fallback directory scan (prioritizing D: drive)
if not defined WINSDK_DIR (
    for %%D in (
        "D:\Windows Kits\10"
        "D:\Program Files (x86)\Windows Kits\10"
        "D:\Program Files\Windows Kits\10"
        "C:\Program Files (x86)\Windows Kits\10"
        "C:\Program Files\Windows Kits\10"
    ) do (
        if not defined WINSDK_DIR (
            if exist "%%~D\Include" set "WINSDK_DIR=%%~D"
        )
    )
)

REM Strip trailing backslash if present
if defined WINSDK_DIR (
    if "!WINSDK_DIR:~-1!"=="\" set "WINSDK_DIR=!WINSDK_DIR:~0,-1!"
    echo Found Windows SDK Root: !WINSDK_DIR!
    if exist "!WINSDK_DIR!\Include" (
        for /f "delims=" %%V in ('dir /b /ad /o-n "!WINSDK_DIR!\Include\10.0.*" 2^>nul') do (
            if not defined WINSDK_VER (
                if exist "!WINSDK_DIR!\bin\%%V\x64\rc.exe" (
                    if exist "!WINSDK_DIR!\Lib\%%V\um\x64" (
                        set "WINSDK_VER=%%V"
                    )
                )
            )
        )
    )
)

if defined WINSDK_VER (
    echo Using Windows SDK Version: !WINSDK_VER!
) else (
    echo [WARN] Could not auto-resolve specific Windows SDK 10.0.x version; relying on vcvars64 defaults.
)

REM 3. Smartly detect Visual Studio / MSVC vcvars64.bat
set "VSWHERE="
for %%W in (
    "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
    "%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"
    "D:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
    "D:\Program Files\Microsoft Visual Studio\Installer\vswhere.exe"
) do (
    if not defined VSWHERE (
        if exist "%%~W" set "VSWHERE=%%~W"
    )
)

set "VS_DIR="
set "VCVARS="

if defined VSWHERE (
    for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do (
        if not defined VS_DIR set "VS_DIR=%%I"
    )
    if not defined VS_DIR (
        for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -property installationPath 2^>nul`) do (
            if not defined VS_DIR set "VS_DIR=%%I"
        )
    )
    if defined VS_DIR (
        if exist "!VS_DIR!\VC\Auxiliary\Build\vcvars64.bat" (
            set "VCVARS=!VS_DIR!\VC\Auxiliary\Build\vcvars64.bat"
        )
    )
)

REM Fallback: scan common drives, folders, versions, and editions
if not defined VCVARS (
    for %%R in (D C) do (
        for %%P in ("Program Files" "Program Files (x86)") do (
            for %%Y in (18 2022 2019) do (
                for %%E in (Community Professional Enterprise BuildTools) do (
                    if not defined VCVARS (
                        set "CAND=%%R:\%%~P\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat"
                        if exist "!CAND!" set "VCVARS=!CAND!"
                    )
                )
            )
        )
    )
)

if not defined VCVARS (
    echo [ERROR] Could not locate vcvars64.bat for Visual Studio C++ tools.
    exit /b 1
)

echo Using vcvars64: !VCVARS!
if defined WINSDK_VER (
    call "!VCVARS!" !WINSDK_VER!
) else (
    call "!VCVARS!"
)
if errorlevel 1 (
    echo [ERROR] Failed to initialize MSVC environment via vcvars64.bat.
    exit /b 1
)

REM 4. Verify cl.exe, rc.exe, and mt.exe; supplement PATH/INCLUDE/LIB if SDK tools are missing
where cl.exe >nul 2>&1
if errorlevel 1 (
    echo [ERROR] cl.exe not found in PATH after vcvars64.
    exit /b 1
)

set "NEED_SDK_PATCH=0"
where rc.exe >nul 2>&1 || set "NEED_SDK_PATCH=1"
where mt.exe >nul 2>&1 || set "NEED_SDK_PATCH=1"

if "!NEED_SDK_PATCH!"=="1" (
    if defined WINSDK_DIR if defined WINSDK_VER (
        echo Patching PATH/INCLUDE/LIB with detected Windows SDK !WINSDK_DIR! ^(!WINSDK_VER!^)...
        set "PATH=!WINSDK_DIR!\bin\!WINSDK_VER!\x64;!PATH!"
        set "INCLUDE=!WINSDK_DIR!\Include\!WINSDK_VER!\ucrt;!WINSDK_DIR!\Include\!WINSDK_VER!\um;!WINSDK_DIR!\Include\!WINSDK_VER!\shared;!WINSDK_DIR!\Include\!WINSDK_VER!\winrt;!WINSDK_DIR!\Include\!WINSDK_VER!\cppwinrt;!INCLUDE!"
        set "LIB=!WINSDK_DIR!\Lib\!WINSDK_VER!\ucrt\x64;!WINSDK_DIR!\Lib\!WINSDK_VER!\um\x64;!LIB!"
    )
)

where rc.exe >nul 2>&1
if errorlevel 1 (
    echo [ERROR] rc.exe not found.
    exit /b 1
)
where mt.exe >nul 2>&1
if errorlevel 1 (
    echo [ERROR] mt.exe not found.
    exit /b 1
)

:build
if not exist "bin" mkdir bin
if not exist "bin\obj" mkdir bin\obj

echo.
echo Starting Build...
set VSLANG=1033

echo Compiling Resources...
rc.exe /nologo /fo bin\obj\app.res src\app.rc
if errorlevel 1 (
    echo [ERROR] Resource compilation failed.
    echo BUILD FAILED
    exit /b 1
)

echo Compiling and Linking C++ sources...
cl.exe /nologo /std:c++20 /W3 /EHsc /utf-8 /DUNICODE /D_UNICODE /Fo:bin\obj\ ^
    src\main.cpp src\TextDialog.cpp src\DelayDialog.cpp src\PromptDialog.cpp ^
    src\ScreenRecorder.cpp src\RecordingToolbar.cpp src\RecordingConfigDialog.cpp src\CountdownOverlay.cpp src\PinnedWindow.cpp ^
    bin\obj\app.res ^
    /link /OUT:bin\screen_tool.exe User32.lib Gdiplus.lib Gdi32.lib Comdlg32.lib Comctl32.lib Mf.lib Mfplat.lib Mfreadwrite.lib Mfuuid.lib Shlwapi.lib D3d11.lib Dxgi.lib Ole32.lib > build_log.txt 2>&1

if errorlevel 1 (
    type build_log.txt
    echo.
    echo -------------------------
    echo BUILD FAILED
    echo -------------------------
    exit /b 1
)

echo Embedding Manifest...
mt.exe -nologo -manifest src\app.manifest -outputresource:bin\screen_tool.exe;#1
if errorlevel 1 (
    echo [ERROR] Manifest embedding failed.
    echo.
    echo -------------------------
    echo BUILD FAILED
    echo -------------------------
    exit /b 1
)

echo.
echo -------------------------
echo BUILD SUCCESSFUL
echo Output: bin\screen_tool.exe
echo -------------------------
exit /b 0
