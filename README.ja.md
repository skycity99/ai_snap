# AI Snap

[繁體中文](README.md) | [English](README.en.md) | [日本語](README.ja.md)

**AI Snap** は、C++20 と Win32 / GDI+ / Direct3D 11 / DXGI / Windows Media Foundation で構築された、軽量・ネイティブな Windows 向けスクリーンショット・注釈・画面録画ツールです。**Per-Monitor DPI v2** に対応しており、マルチモニターや異なるスケーリング環境でも鮮明な描画と正確な座標指定を実現します。

---

## プレビュー

### フローティングランチャー（7つのクイック操作）
![フローティングランチャー](docs/images/launcher-toolbar.png)

左から順に：
1. **範囲キャプチャ** (`Alt + 1`)
2. **全画面キャプチャ** (`Alt + 2`)
3. **タイマーキャプチャ（範囲）**
4. **タイマーキャプチャ（全画面）**
5. **全画面録画**
6. **範囲録画**
7. **閉じる**

### 注釈編集とフローティングツールバー
![注釈デモ](docs/images/capture-annotation-demo.png)

![注釈ツールバー](docs/images/annotation-toolbar.png)

矩形、円／楕円、テキスト入力、フリーハンドペン、矢印の描画に対応し、色・線の太さの変更、元に戻す（Undo）／やり直し（Redo）、クリップボードへのコピー、ファイル保存が行えます。

---

## 主な機能

- **Per-Monitor DPI v2 対応**：`src/app.manifest` にて `PerMonitorV2` を有効化し、マルチモニター・高 DPI 環境でも正確な座標と鮮明な UI を維持します。
- **多彩なキャプチャモード**：範囲選択、全画面、およびカウントダウン付きキャプチャ（範囲／全画面）に対応。
- **即時注釈機能**：キャプチャ領域上に図形・矢印・ペン・テキストを直接描画でき、Undo / Redo にも対応しています。
- **画面録画**：DXGI / Direct3D 11 と Media Foundation を用いた全画面／範囲録画に対応し、録画用ツールバーと設定ダイアログを備えています。
- **グローバルホットキー**：
  - `Alt + 1`：範囲キャプチャ
  - `Alt + 2`：全画面キャプチャ

---

## プロジェクト構成

```text
ai_snap/
├── build.bat                      # MSVC と Windows SDK を自動検出するビルドスクリプト
├── docs/images/                   # ドキュメント用スクリーンショット
├── icon/                          # アプリおよびツールバー用アイコン素材
└── src/
    ├── main.cpp                   # メインウィンドウ・ホットキー・キャプチャ／注釈ロジック
    ├── ScreenRecorder.cpp / .h    # 画面録画エンジン（DXGI / D3D11 / Media Foundation）
    ├── RecordingToolbar.cpp / .h  # 録画コントロールツールバー
    ├── RecordingConfigDialog.*    # 録画設定ダイアログ
    ├── CountdownOverlay.cpp / .h  # カウントダウンオーバーレイ
    ├── DelayDialog.cpp / .h       # 遅延時間設定ダイアログ
    ├── TextDialog.cpp / .h        # 注釈テキスト入力ダイアログ
    ├── PromptDialog.cpp / .h      # プロンプトダイアログ
    ├── OverlayWindow.cpp / .h     # オーバーレイウィンドウ
    ├── Shape.h                    # 注釈図形データ構造
    ├── DpiHelper.h                # Per-Monitor DPI ヘルパー
    ├── app.rc / resource.h        # Windows リソース定義
    └── app.manifest               # PerMonitorV2 DPI マニフェスト
```

---

## ビルド方法

### 動作・ビルド要件
- Windows 10 / 11 (x64)
- Visual Studio 2019 / 2022（MSVC C++ ビルドツール）
- Windows 10 / 11 SDK

### ビルド手順
リポジトリのルートディレクトリで `build.bat` を実行すると、`vcvars64.bat` と Windows SDK が自動検出されてビルドされます：

```bat
build.bat
```

ビルドが成功すると、以下のパスに実行ファイルが出力されます：

```text
bin\screen_tool.exe
```
