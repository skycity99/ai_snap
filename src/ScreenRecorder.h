#pragma once

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <vector>
#include <string>
#include <atomic>
#include <thread>
#include <mutex>

// Link libraries: Mf.lib Mfplat.lib Mfreadwrite.lib Mfuuid.lib Shlwapi.lib D3d11.lib Dxgi.lib

enum VideoCodec {
    Codec_H264,
    Codec_HEVC
};

enum AudioCodec {
    Codec_AAC,
    Codec_Opus,
    Codec_FLAC
};

struct RecorderConfig {
    std::wstring outputPath;
    bool includeAudio = true;
    bool isRegion = false;
    RECT regionRect = {0}; // In screen coordinates
    HMONITOR hMonitor = NULL;
    VideoCodec codec = Codec_H264;
    
    // New Advanced Settings
    int videoBitrate = 8000000; // bps. Default 8M
    int videoFps = 30;
    AudioCodec audioCodec = Codec_AAC;
    int audioBitrate = 128000; // bps. Default 128k
    bool includeMic = false;
};

class ScreenRecorder {
public:
    ScreenRecorder();
    ~ScreenRecorder();

    bool Start(const RecorderConfig& config);
    void Stop();
    void Pause();
    void Resume();
    
    // Status
    bool IsRecording() const { return m_isRecording; }
    bool IsPaused() const { return m_isPaused; }
    long long GetDurationMs() const; // Approximation
    long long GetFileSize() const;
    
    static bool IsHEVCSupported();

private:
    void RecordingLoop();
    void AudioLoop();
    void Cleanup();
    bool InitAudio(bool useSystem, bool useMic);

    // DXGI
    bool InitDXGI();
    bool ReinitDuplication();
    HRESULT CaptureFrame(ID3D11Texture2D** ppTex, long long& timePts);
    
    // Media Foundation
    bool InitSinkWriter();
    HRESULT WriteVideoSample(ID3D11Texture2D* pTex, long long timePts);
    
private:
    RecorderConfig m_config;
    std::atomic<bool> m_isRecording;
    std::atomic<bool> m_isPaused;
    std::atomic<bool> m_stopRequested;
    
    std::thread m_videoThread;
    std::thread m_audioThread;
    
    // DXGI
    ID3D11Device* m_d3dDevice;
    ID3D11DeviceContext* m_d3dContext;
    IDXGIOutputDuplication* m_duplication;
    DXGI_OUTPUT_DESC m_outputDesc;
    
    // MF
    IMFSinkWriter* m_sinkWriter;
    IMFByteStream* m_outputStream;
    IMFDXGIDeviceManager* m_deviceManager;
    UINT m_resetToken;
    DWORD m_videoStreamIndex;
    DWORD m_audioStreamIndex;
    
    long long m_startTime;
    std::atomic<long long> m_pauseStartTime;
    std::atomic<long long> m_totalPausedDuration;
    
    ID3D11Texture2D* m_cachedFrame;
    ID3D11Texture2D* m_stagingTex;
    int m_videoWidth;
    int m_videoHeight;
    bool m_mfInitialized;
    bool m_comInitialized;
    
    // Audio PTS
    long long m_audioPts;

    // Audio
    IMMDeviceEnumerator* m_audioEnumerator;
    
    // System
    IMMDevice* m_audioDevice;
    IAudioClient* m_audioClient;
    IAudioCaptureClient* m_audioCaptureClient;
    
    // Microphone
    IMMDevice* m_micDevice;
    IAudioClient* m_micClient;
    IAudioCaptureClient* m_micCaptureClient;

    WAVEFORMATEX* m_mixFormat;
    
    long long m_lastVideoPts;
};
