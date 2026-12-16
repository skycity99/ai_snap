#include "ScreenRecorder.h"
#include <iostream>
#include <chrono>
#include <fstream> 
#include <vector> 

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

#include <comdef.h> 

// DEBUG LOGGING
static std::ofstream g_logFile;

static bool IsRecordingDebugLogEnabled() {
    static int s_enabled = -1;
    if (s_enabled == -1) {
        wchar_t buf[8] = { 0 };
        DWORD len = GetEnvironmentVariableW(L"GRAVITY_DEBUG_LOG", buf, _countof(buf));
        s_enabled = (len == 1 && buf[0] == L'1') ? 1 : 0;
    }
    return s_enabled == 1;
}

void Log(const std::string& msg) {
    if (!IsRecordingDebugLogEnabled()) return;

    if (!g_logFile.is_open()) {
        g_logFile.open("recording_debug.log", std::ios::out | std::ios::app);
    }
    
    // Timestamp
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    auto timer = std::chrono::system_clock::to_time_t(now);
    std::tm bt = *std::localtime(&timer);
    
    g_logFile << "[" << std::put_time(&bt, "%Y-%m-%d %H:%M:%S") << "." << std::setfill('0') << std::setw(3) << ms.count() << "] " 
              << msg << std::endl;
}

void LogHr(const std::string& msg, HRESULT hr) {
     _com_error err(hr);
     LPCTSTR errMsg = err.ErrorMessage();
     // Convert to string
     std::wstring wMsg(errMsg);
     std::string sMsg(wMsg.begin(), wMsg.end());
     Log(msg + ": " + sMsg + " (" + std::to_string(hr) + ")");
}

template <class T> void SafeRelease(T** ppT) {
    if (*ppT) {
        (*ppT)->Release();
        *ppT = NULL;
    }
}

ScreenRecorder::ScreenRecorder() 
    : m_isRecording(false), m_isPaused(false), m_stopRequested(false),
      m_d3dDevice(NULL), m_d3dContext(NULL), m_duplication(NULL), m_sinkWriter(NULL),
      m_videoStreamIndex(0), m_audioStreamIndex(0), 
      m_startTime(0), m_pauseStartTime(0), m_totalPausedDuration(0),
      m_audioEnumerator(NULL), m_audioDevice(NULL), m_audioClient(NULL),
      m_audioCaptureClient(NULL), m_mixFormat(NULL),
      m_micDevice(NULL), m_micClient(NULL), m_micCaptureClient(NULL),
      m_lastVideoPts(0), m_cachedFrame(NULL),
      m_deviceManager(NULL), m_resetToken(0)
{
    // Removed global Init. Will do in Start 
}

ScreenRecorder::~ScreenRecorder() {
    Stop();
    Cleanup();
}

bool ScreenRecorder::Start(const RecorderConfig& config) {
    if (m_isRecording) return false;

    // Initialize COM/MF here to ensure thread affinity and order
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED); // Use MTA for audio/video threads
    MFStartup(MF_VERSION);

    m_config = config;
    m_isRecording = true;
    m_isPaused = false;
    m_stopRequested = false;
    m_totalPausedDuration = 0;
    m_totalPausedDuration = 0;
    m_lastVideoPts = 0;
    m_audioPts = 0;

    Log("Starting Recording...");
    Log("Output: " + std::string(m_config.outputPath.begin(), m_config.outputPath.end()));
    Log("Codec: " + std::string(m_config.codec == Codec_HEVC ? "HEVC" : "H.264"));
    Log("Inlcude Audio: " + std::to_string(m_config.includeAudio));
    Log("Is Region: " + std::to_string(m_config.isRegion));
    if (m_config.isRegion) {
        Log("Region: " + std::to_string(m_config.regionRect.left) + "," + std::to_string(m_config.regionRect.top) + " - " + std::to_string(m_config.regionRect.right) + "," + std::to_string(m_config.regionRect.bottom));
    }

    if (!InitDXGI()) {
        Log("Failed to Init DXGI");
        Cleanup();
        m_isRecording = false;
        return false;
    }

    if (!InitSinkWriter()) {
        Log("Failed to Init SinkWriter");
        Cleanup();
        m_isRecording = false;
        return false;
    }

    m_startTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    
    m_videoThread = std::thread(&ScreenRecorder::RecordingLoop, this);
    
    if (m_config.includeAudio || m_config.includeMic) {
        m_audioThread = std::thread(&ScreenRecorder::AudioLoop, this);
    }
    
    return true;
}

void ScreenRecorder::Stop() {
    if (!m_isRecording) return;
    
    Log("Stop Requested");
    m_stopRequested = true;
    if (m_videoThread.joinable()) m_videoThread.join();
    if (m_audioThread.joinable()) m_audioThread.join();
    
    if (m_sinkWriter) {
        m_sinkWriter->Finalize();
    }
    
    Cleanup();
    m_isRecording = false;
    
    MFShutdown();
    CoUninitialize();
    Log("Stopped.");
}

void ScreenRecorder::Pause() {
    if (m_isRecording && !m_isPaused) {
        m_isPaused = true;
        m_pauseStartTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    }
}

void ScreenRecorder::Resume() {
    if (m_isRecording && m_isPaused) {
        long long now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        m_totalPausedDuration += (now - m_pauseStartTime);
        m_isPaused = false;
    }
}

long long ScreenRecorder::GetDurationMs() const {
    if (!m_isRecording) return 0;
    long long now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    long long paused = m_totalPausedDuration;
    if (m_isPaused) {
        paused += (now - m_pauseStartTime);
    }
    return (now - m_startTime - paused);
}

long long ScreenRecorder::GetFileSize() const {
    HANDLE hFile = CreateFile(m_config.outputPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size;
        if (GetFileSizeEx(hFile, &size)) {
            CloseHandle(hFile);
            return size.QuadPart;
        }
        CloseHandle(hFile);
    }
    return 0;
}

void ScreenRecorder::Cleanup() {
    SafeRelease(&m_duplication);
    SafeRelease(&m_d3dContext);
    SafeRelease(&m_d3dDevice);
    SafeRelease(&m_cachedFrame);
    
    // Audio
    if (m_mixFormat) {
        CoTaskMemFree(m_mixFormat);
        m_mixFormat = NULL;
    }
    SafeRelease(&m_audioCaptureClient);
    SafeRelease(&m_audioClient);
    SafeRelease(&m_audioDevice);
    SafeRelease(&m_audioEnumerator);
    
    // Mic Cleanup
    if (m_micClient) m_micClient->Stop(); // IMPORTANT: Remove Recording Icon
    SafeRelease(&m_micCaptureClient);
    SafeRelease(&m_micClient);
    SafeRelease(&m_micDevice);
    
    SafeRelease(&m_deviceManager);
}

bool ScreenRecorder::InitDXGI() {
    HRESULT hr = S_OK;

    IDXGIFactory1* pFactory = NULL;
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&pFactory);
    if (FAILED(hr)) return false;

    IDXGIAdapter1* pAdapter = NULL;
    IDXGIOutput* pOutput = NULL;
    
    bool foundLink = false;

    // Search for the adapter that owns the monitor
    for (UINT i = 0; pFactory->EnumAdapters1(i, &pAdapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 ad;
        pAdapter->GetDesc1(&ad);
        std::wstring wName = ad.Description;
        std::string sName(wName.begin(), wName.end());
        Log("Checking Adapter: " + sName);

        for (UINT j = 0; pAdapter->EnumOutputs(j, &pOutput) != DXGI_ERROR_NOT_FOUND; ++j) {
            DXGI_OUTPUT_DESC desc;
            pOutput->GetDesc(&desc);
            
            if (m_config.hMonitor && desc.Monitor == m_config.hMonitor) {
                foundLink = true;
                m_outputDesc = desc;
                Log("Found Match on Output " + std::to_string(j));
                break;
            }
            // Auto-select first if no hMonitor specified (fallback)
            if (!m_config.hMonitor) {
                foundLink = true;
                m_outputDesc = desc;
                Log("Auto-selected Output " + std::to_string(j));
                break;
            }
            
            SafeRelease(&pOutput);
        }
        
        if (foundLink) break;
        SafeRelease(&pAdapter);
    }
    
    SafeRelease(&pFactory);
    
    if (!foundLink || !pAdapter || !pOutput) {
        Log("Failed to find Adapter/Output for Monitor");
        SafeRelease(&pAdapter);
        SafeRelease(&pOutput);
        return false;
    }

    // Now create device on THIS adapter
    D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL featureLevel;
    
    // IMPORTANT: Use the adapter found
    hr = D3D11CreateDevice(pAdapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 
                           D3D11_CREATE_DEVICE_BGRA_SUPPORT, featureLevels, 1, 
                           D3D11_SDK_VERSION, &m_d3dDevice, &featureLevel, &m_d3dContext);
                           
    SafeRelease(&pAdapter); // Done with adapter

    if (FAILED(hr)) {
        Log("Failed to Create D3D11 Device on specific Adapter");
        SafeRelease(&pOutput);
        return false;
    }

    IDXGIOutput1* dxgiOutput1 = NULL;
    hr = pOutput->QueryInterface(__uuidof(IDXGIOutput1), (void**)&dxgiOutput1);
    SafeRelease(&pOutput);
    if (FAILED(hr)) return false;

    hr = dxgiOutput1->DuplicateOutput(m_d3dDevice, &m_duplication);
    SafeRelease(&dxgiOutput1);
    
    if (FAILED(hr)) {
        Log("DuplicateOutput Failed (Access Denied / Already Duplicated?) " + std::to_string(hr));
        return false;
    }

    return true;
}

bool ScreenRecorder::InitSinkWriter() {
    HRESULT hr = S_OK;
    
    IMFSinkWriter* pSinkWriter = NULL;
    IMFAttributes* pAttributes = NULL;

    // 1. Create DXGI Manager for HW Acceleration (Critical for HEVC)
    if (m_d3dDevice) {
        UINT token = 0;
        hr = MFCreateDXGIDeviceManager(&token, &m_deviceManager);
        if (SUCCEEDED(hr)) {
            hr = m_deviceManager->ResetDevice(m_d3dDevice, token);
            m_resetToken = token;
        }
        if (FAILED(hr)) LogHr("Failed to Create/Reset DXGI Manager", hr);
    }

    // 2. Set Attributes
    MFCreateAttributes(&pAttributes, 3);
    if (m_deviceManager) {
        pAttributes->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, m_deviceManager);
    }
    // Enable HW Transforms
    pAttributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    // Disable throttling if we want max perf?
    // pAttributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);

    hr = MFCreateSinkWriterFromURL(m_config.outputPath.c_str(), NULL, pAttributes, &pSinkWriter);
    SafeRelease(&pAttributes);
    if (FAILED(hr)) {
        LogHr("MFCreateSinkWriterFromURL Failed", hr); 
        return false;
    }

    // VIDEO Stream
    IMFMediaType* pMediaTypeOut = NULL;
    IMFMediaType* pMediaTypeIn = NULL;

    MFCreateMediaType(&pMediaTypeOut);
    pMediaTypeOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    
    GUID subtype = MFVideoFormat_H264;
    std::string codecName = "H.264";
    if (m_config.codec == Codec_HEVC) {
        subtype = MFVideoFormat_HEVC;
        codecName = "HEVC";
    }
    Log("Configuring Video Stream. Codec: " + codecName);
    
    pMediaTypeOut->SetGUID(MF_MT_SUBTYPE, subtype);
    pMediaTypeOut->SetUINT32(MF_MT_AVG_BITRATE, m_config.videoBitrate); 
    pMediaTypeOut->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    
    int width, height;
    if (m_config.isRegion) {
        width = m_config.regionRect.right - m_config.regionRect.left;
        height = m_config.regionRect.bottom - m_config.regionRect.top;
    } else {
        width = m_outputDesc.DesktopCoordinates.right - m_outputDesc.DesktopCoordinates.left;
        height = m_outputDesc.DesktopCoordinates.bottom - m_outputDesc.DesktopCoordinates.top;
    }
    // Ensure 16-align for safe encoding? At least 2.
    if (width % 2 != 0) width--;
    if (height % 2 != 0) height--;

    MFSetAttributeSize(pMediaTypeOut, MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(pMediaTypeOut, MF_MT_FRAME_RATE, m_config.videoFps, 1);
    MFSetAttributeRatio(pMediaTypeOut, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

    hr = pSinkWriter->AddStream(pMediaTypeOut, &m_videoStreamIndex);
    SafeRelease(&pMediaTypeOut);
    if (FAILED(hr)) { SafeRelease(&pSinkWriter); return false; }

    MFCreateMediaType(&pMediaTypeIn);
    pMediaTypeIn->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    pMediaTypeIn->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    pMediaTypeIn->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(pMediaTypeIn, MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(pMediaTypeIn, MF_MT_FRAME_RATE, m_config.videoFps, 1);
    MFSetAttributeRatio(pMediaTypeIn, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

    hr = pSinkWriter->SetInputMediaType(m_videoStreamIndex, pMediaTypeIn, NULL);
    SafeRelease(&pMediaTypeIn);
    if (FAILED(hr)) { SafeRelease(&pSinkWriter); return false; }

    // AUDIO Stream
    if (m_config.includeAudio || m_config.includeMic) {
        // Initialize Audio Clients (Loopback + Mic)
        if (InitAudio(m_config.includeAudio, m_config.includeMic)) {
             hr = S_OK;
        } else {
             hr = E_FAIL; 
             Log("InitAudio failed, but continuing video-only if possible? No, treating as error for now.");
        }
        
        if (SUCCEEDED(hr) && m_mixFormat) {
            IMFMediaType* pAudioOut = NULL;
            MFCreateMediaType(&pAudioOut);
            pAudioOut->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            
            GUID audioSubtype = MFAudioFormat_AAC;
            if (m_config.audioCodec == Codec_Opus) audioSubtype = MFAudioFormat_Opus;
            else if (m_config.audioCodec == Codec_FLAC) audioSubtype = MFAudioFormat_FLAC;
            
            pAudioOut->SetGUID(MF_MT_SUBTYPE, audioSubtype);
            pAudioOut->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, m_mixFormat->nChannels);
            
            // Match Input Sample Rate to avoid implicit resampling issues (causing slow/fast audio)
            UINT32 sampleRate = m_mixFormat->nSamplesPerSec;
            if (sampleRate == 0) sampleRate = 44100; // Safety
            
            pAudioOut->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate); 
            pAudioOut->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            pAudioOut->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, m_config.audioBitrate / 8); 
            
            hr = pSinkWriter->AddStream(pAudioOut, &m_audioStreamIndex);
            SafeRelease(&pAudioOut);
            
            if (SUCCEEDED(hr)) {
                 IMFMediaType* pAudioIn = NULL;
                 MFCreateMediaType(&pAudioIn);
                 
                 MFInitMediaTypeFromWaveFormatEx(pAudioIn, m_mixFormat, sizeof(WAVEFORMATEX) + m_mixFormat->cbSize);
                 
                 hr = pSinkWriter->SetInputMediaType(m_audioStreamIndex, pAudioIn, NULL);
                 SafeRelease(&pAudioIn);
                 
                 if (FAILED(hr)) {
                     Log("Failed to Set Audio Input Media Type");
                 }
            }
        }
    }

    hr = pSinkWriter->BeginWriting();
    if (FAILED(hr)) { SafeRelease(&pSinkWriter); return false; }

    m_sinkWriter = pSinkWriter;
    return true;
}

void ScreenRecorder::RecordingLoop() {
    CoInitializeEx(NULL, COINIT_MULTITHREADED); // Thread init
    
    // Use Wall Clock for PTS to avoid drift
    auto startInfo = std::chrono::high_resolution_clock::now();
    long long mfTime = 0;
    
    // Target Frame Duration (e.g. 33ms)
    // We want to write frames at roughly this interval, filling gaps if needed?
    // Actually, Media Foundation VFR handles gaps usually.
    // BUT we must trust the timestamp.
    
    Log("Entering Recording Loop");

    while (!m_stopRequested) {
        if (m_isPaused) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            // Adjust start time to account for pause? 
            // Better: Track total paused time in main thread, but here we need local offsets.
            // Actually, we can just track "last valid PTS" and resume from there, 
            // but we need to know how much wall clock passed to ignore it.
            // Simplest: Just re-sync startInfo when resuming? 
            // m_totalPausedDuration is updated by Resume().
            // Let's use m_startTime from Start() logic?
            continue;
        }

        ID3D11Texture2D* pTex = NULL;
        long long pts = 0;
        
        // Timeout: Adaptive based on FPS. E.g. 5ms for 60fps, 10ms for 30fps.
        // Actually, safer to poll faster (e.g. 5ms) to catch frames early.
        UINT timeout = 5; 
        if (m_config.videoFps <= 30) timeout = 15;
        
        DXGI_OUTDUPL_FRAME_INFO frameInfo;
        IDXGIResource* desktopResource = NULL;
        HRESULT hr = m_duplication->AcquireNextFrame(timeout, &frameInfo, &desktopResource);
        
        // Calculate PTS based on Wall Clock (Time since Start - Paused)
        auto now = std::chrono::high_resolution_clock::now();
        long long elapsed100ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - startInfo).count() / 100;
        
        // Adjust for pauses (approximate, since m_totalPausedDuration is ms)
        long long paused100ns = m_totalPausedDuration * 10000;
        mfTime = elapsed100ns - paused100ns;
        
        if (mfTime < m_lastVideoPts) mfTime = m_lastVideoPts + 1000; // Monotonic safety check

        bool frameCaptured = false;
        
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
             // Timeout: Screen is static.
             // We should write a repeated frame IF it's been long enough since last frame?
             // Or better: Just write the repeated frame with the NEW timestamp.
             if (m_cachedFrame) {
                 // Dynamic Frame Interval based on Configured FPS
                 long long frameInterval100ns = 10000000 / (m_config.videoFps > 0 ? m_config.videoFps : 30);
                 
                 if (mfTime - m_lastVideoPts > frameInterval100ns) { 
                     frameCaptured = true;
                     // Use cached
                 }
             }
        }
        else if (SUCCEEDED(hr)) {
             // Got new frame!
             hr = desktopResource->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&pTex);
             SafeRelease(&desktopResource);
             
             if (SUCCEEDED(hr)) {
                 // Update Cache
                 if (!m_cachedFrame) {
                     D3D11_TEXTURE2D_DESC desc;
                     pTex->GetDesc(&desc);
                     desc.Usage = D3D11_USAGE_DEFAULT;
                     desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                     desc.CPUAccessFlags = 0;
                     desc.MiscFlags = 0;
                     m_d3dDevice->CreateTexture2D(&desc, NULL, &m_cachedFrame);
                 }
                 if (m_cachedFrame) m_d3dContext->CopyResource(m_cachedFrame, pTex);
                 
                 SafeRelease(&pTex);
                 frameCaptured = true;
             }
             m_duplication->ReleaseFrame();
        }
        
        if (frameCaptured && m_cachedFrame) {
             // Write Frame
             static int frameCount = 0;
             if (frameCount % 60 == 0) Log("Writing Video Frame " + std::to_string(frameCount) + " PTS: " + std::to_string(mfTime));
             frameCount++;
             
             if (FAILED(WriteVideoSample(m_cachedFrame, mfTime))) {
                 Log("WriteVideoSample Failed");
             }
             m_lastVideoPts = mfTime;
        }
    }
    
    SafeRelease(&m_cachedFrame);
    CoUninitialize();
    Log("Exiting Recording Loop");
}

void ScreenRecorder::AudioLoop() {
    if (!m_audioClient && !m_micClient) return;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    HRESULT hr;
    
    // Start Clients
    if (m_audioClient) {
        hr = m_audioClient->Start();
        if (FAILED(hr)) LogHr("Failed to Start System Audio", hr);
        else Log("System Audio Started");
    }
    if (m_micClient) {
        hr = m_micClient->Start();
        if (FAILED(hr)) LogHr("Failed to Start Mic Audio", hr);
        else Log("Mic Audio Started");
    }

    // Audio Buffers (Queue)
    std::vector<BYTE> sysQueue;
    std::vector<BYTE> micQueue;
    // We will use vectors as simple FIFOs. 
    // Optimization: Use a circular buffer or deque if perf needed, but vector erase(begin) is OK for small audio chunks.
    
    while (!m_stopRequested) {
        if (m_isPaused || m_isPaused) { 
             std::this_thread::sleep_for(std::chrono::milliseconds(50));
             continue;
        }

        bool hasData = false;
        
        // 1. DRAIN SYSTEM AUDIO INTO QUEUE
        if (m_audioCaptureClient) {
            UINT32 nextPacketSize = 0;
            while (SUCCEEDED(m_audioCaptureClient->GetNextPacketSize(&nextPacketSize)) && nextPacketSize > 0) {
                BYTE* pData = NULL;
                UINT32 numFrames = 0;
                DWORD flags = 0;
                hr = m_audioCaptureClient->GetBuffer(&pData, &numFrames, &flags, NULL, NULL);
                if (SUCCEEDED(hr)) {
                    DWORD bytes = numFrames * m_mixFormat->nBlockAlign;
                    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                        size_t currentSz = sysQueue.size();
                        sysQueue.resize(currentSz + bytes, 0);
                    } else {
                        sysQueue.insert(sysQueue.end(), pData, pData + bytes);
                    }
                    m_audioCaptureClient->ReleaseBuffer(numFrames);
                    hasData = true;
                }
            }
        }

        // 2. DRAIN MIC AUDIO INTO QUEUE
        if (m_micCaptureClient) {
            UINT32 nextPacketSize = 0;
            while (SUCCEEDED(m_micCaptureClient->GetNextPacketSize(&nextPacketSize)) && nextPacketSize > 0) {
                BYTE* pData = NULL;
                UINT32 numFrames = 0;
                DWORD flags = 0;
                hr = m_micCaptureClient->GetBuffer(&pData, &numFrames, &flags, NULL, NULL);
                if (SUCCEEDED(hr)) {
                    DWORD bytes = numFrames * m_mixFormat->nBlockAlign;
                    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                        size_t currentSz = micQueue.size();
                        micQueue.resize(currentSz + bytes, 0);
                    } else {
                        micQueue.insert(micQueue.end(), pData, pData + bytes);
                    }
                    m_micCaptureClient->ReleaseBuffer(numFrames);
                    hasData = true;
                }
            }
        }
        
        // 3. MIXING STRATEGY
        // If Mic is ON, Mic drives the clock (continuous).
        // If Mic is OFF, System drives the clock (gapped).
        
        bool useMic = (m_micClient != NULL);
        bool useSys = (m_audioClient != NULL);
        
        if (useMic) {
            // Check if we have enough Mic data to process (e.g. 10ms = ~480 frames)
            // Or just process whatever is in MicQueue
            if (!micQueue.empty()) {
                // Process ALL Mic data
                DWORD bytesToProcess = (DWORD)micQueue.size();
                // Ensure Block Align
                DWORD align = m_mixFormat->nBlockAlign;
                bytesToProcess = (bytesToProcess / align) * align;
                
                if (bytesToProcess > 0) {
                    // Pull Sys Data to match
                    // If SysQueue has less, we pad with silence (System is silent or lagging)
                    // If SysQueue has more, we consume only bytesToProcess (Accumulate rest)
                    
                    // Prepare Output
                    IMFSample* pSample = NULL;
                    MFCreateSample(&pSample);
                    IMFMediaBuffer* pBuffer = NULL;
                    MFCreateMemoryBuffer(bytesToProcess, &pBuffer);
                    
                    BYTE* pTarget = NULL;
                    pBuffer->Lock(&pTarget, NULL, NULL);
                    
                    int frames = bytesToProcess / align;
                    int channels = m_mixFormat->nChannels;
                    int bits = m_mixFormat->wBitsPerSample;
                    
                    // Pointers
                    BYTE* micSrc = micQueue.data();
                    BYTE* sysSrc = NULL;
                    if (sysQueue.size() >= bytesToProcess) {
                        sysSrc = sysQueue.data();
                    }
                    
                    // Optimization: If no System audio to mix, just COPY Mic data directly.
                    // This handles any format (16, 24, 32 float) without needing specific logic.
                    if (!sysSrc) {
                        memcpy(pTarget, micSrc, bytesToProcess);
                    } 
                    else {
                        // Complex Mixing required
                        if (bits == 32) { // Float
                             float* pOut = (float*)pTarget;
                             float* pMic = (float*)micSrc;
                             float* pSys = (float*)sysSrc;
                             
                             float* sysBase = (float*)sysQueue.data();
                             size_t sysAvailBytes = sysQueue.size();
                             size_t sysUsedBytes = 0;
    
                             for (int i = 0; i < frames; i++) {
                                 for (int c = 0; c < channels; c++) {
                                     float val = pMic[i*channels + c]; 
                                     if (sysUsedBytes < sysAvailBytes) {
                                          val += sysBase[i*channels + c];
                                     }
                                     if (val > 1.0f) val = 1.0f;
                                     if (val < -1.0f) val = -1.0f;
                                     pOut[i*channels + c] = val;
                                 }
                                 if (sysUsedBytes < sysAvailBytes) sysUsedBytes += align;
                             }
                        } else if (bits == 16) { // Short
                             short* pOut = (short*)pTarget;
                             short* pMic = (short*)micSrc;
                             short* sysBase = (short*)sysQueue.data();
                             size_t sysAvailBytes = sysQueue.size();
                             size_t sysUsedBytes = 0;
                             
                             for (int i = 0; i < frames; i++) {
                                  for (int c = 0; c < channels; c++) {
                                      int val = pMic[i*channels + c];
                                      if (sysUsedBytes < sysAvailBytes) {
                                          val += sysBase[i*channels + c];
                                      }
                                      if (val > 32767) val = 32767;
                                      if (val < -32768) val = -32768;
                                      pOut[i*channels + c] = (short)val;
                                  }
                                  if (sysUsedBytes < sysAvailBytes) sysUsedBytes += align;
                             }
                        }
                        // If bits unknown and we HAVE system audio, we might fail to mix properly here.
                        // But usually mixed formats (WASAPI Loopback) are standard.
                    }
                    
                    pBuffer->Unlock();
                    pBuffer->SetCurrentLength(bytesToProcess);
                    pSample->AddBuffer(pBuffer);
                    
                    long long duration = (long long)frames * 10000000 / m_mixFormat->nSamplesPerSec;
                    pSample->SetSampleDuration(duration);
                    pSample->SetSampleTime(m_audioPts);
                    m_audioPts += duration;
                    
                    m_sinkWriter->WriteSample(m_audioStreamIndex, pSample);
                    SafeRelease(&pBuffer);
                    SafeRelease(&pSample);
                    
                    // ERASE PROCESSED DATA
                    micQueue.erase(micQueue.begin(), micQueue.begin() + bytesToProcess);
                    
                    DWORD sysToRemove = bytesToProcess;
                    if (sysQueue.size() < sysToRemove) sysToRemove = (DWORD)sysQueue.size();
                    sysQueue.erase(sysQueue.begin(), sysQueue.begin() + sysToRemove);
                }
            }
        } 
        else if (useSys) { 
            // Only System (Original Gapped Logic is OK? Or use Queue?)
            // Queue is better to batch.
            if (!sysQueue.empty()) {
                DWORD bytesToProcess = (DWORD)sysQueue.size();
                DWORD align = m_mixFormat->nBlockAlign;
                bytesToProcess = (bytesToProcess / align) * align; // Align
                
                if (bytesToProcess > 0) {
                    IMFSample* pSample = NULL;
                    MFCreateSample(&pSample);
                    IMFMediaBuffer* pBuffer = NULL;
                    MFCreateMemoryBuffer(bytesToProcess, &pBuffer);
                    BYTE* pTarget = NULL;
                    pBuffer->Lock(&pTarget, NULL, NULL);
                    memcpy(pTarget, sysQueue.data(), bytesToProcess);
                    pBuffer->Unlock();
                    pBuffer->SetCurrentLength(bytesToProcess);
                    pSample->AddBuffer(pBuffer);
                    
                    int frames = bytesToProcess / align;
                    long long duration = (long long)frames * 10000000 / m_mixFormat->nSamplesPerSec;
                    pSample->SetSampleDuration(duration);
                    pSample->SetSampleTime(m_audioPts);
                    m_audioPts += duration;
                    
                    m_sinkWriter->WriteSample(m_audioStreamIndex, pSample);
                    SafeRelease(&pBuffer);
                    SafeRelease(&pSample);
                    
                    sysQueue.erase(sysQueue.begin(), sysQueue.begin() + bytesToProcess);
                }
            }
        }
        
        if (!hasData) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    
    if (m_audioClient) m_audioClient->Stop();
    if (m_micClient) {
        m_micClient->Stop();
        m_micClient->Reset(); // Try to ensure icon goes away?
    }
    CoUninitialize();
}

// HRESULT ScreenRecorder::CaptureFrame(ID3D11Texture2D** ppTex, long long& timePts) 
// OBSOLETE: Merged into RecordingLoop for better timing control


HRESULT ScreenRecorder::WriteVideoSample(ID3D11Texture2D* pTex, long long timePts) {
    if (!m_sinkWriter) return E_FAIL;

    ID3D11Texture2D* stagingTex = NULL;
    D3D11_TEXTURE2D_DESC desc;
    pTex->GetDesc(&desc);
    
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    
    HRESULT hr = m_d3dDevice->CreateTexture2D(&desc, NULL, &stagingTex);
    if (FAILED(hr)) return hr;

    m_d3dContext->CopyResource(stagingTex, pTex);
    
    D3D11_MAPPED_SUBRESOURCE map;
    hr = m_d3dContext->Map(stagingTex, 0, D3D11_MAP_READ, 0, &map);
    if (FAILED(hr)) {
        SafeRelease(&stagingTex);
        return hr;
    }

    int srcW = desc.Width;
    int srcH = desc.Height;
    int tgtX = 0, tgtY = 0, tgtW = srcW, tgtH = srcH;
    
    if (m_config.isRegion) {
        tgtX = m_config.regionRect.left - m_outputDesc.DesktopCoordinates.left;
        tgtY = m_config.regionRect.top - m_outputDesc.DesktopCoordinates.top;
        tgtW = m_config.regionRect.right - m_config.regionRect.left;
        tgtH = m_config.regionRect.bottom - m_config.regionRect.top;
        
        if (tgtX < 0) tgtX = 0;
        if (tgtY < 0) tgtY = 0;
        if (tgtX + tgtW > srcW) tgtW = srcW - tgtX;
        if (tgtY + tgtH > srcH) tgtH = srcH - tgtY;
    }
    
    IMFSample* pSample = NULL;
    IMFMediaBuffer* pBuffer = NULL;
    
    // Width * 4
    const DWORD cbWidth = 4 * tgtW;
    const DWORD cbBuffer = cbWidth * tgtH;
    
    MFCreateMemoryBuffer(cbBuffer, &pBuffer);
    
    BYTE* pData = NULL;
    pBuffer->Lock(&pData, NULL, NULL);
    
    BYTE* src = (BYTE*)map.pData;

    // Direct copy (Top-Down to Top-Down)
    // Most encoders and standard viewports expect Top-Down if the Stride is positive.
    // D3D11 Map RowPitch is usually valid.
    for (int y = 0; y < tgtH; y++) {
        memcpy(pData + y * cbWidth, src + (tgtY + y) * map.RowPitch + (tgtX * 4), cbWidth);
    }
    
    pBuffer->Unlock();
    m_d3dContext->Unmap(stagingTex, 0);
    SafeRelease(&stagingTex);

    pBuffer->SetCurrentLength(cbBuffer);
    
    MFCreateSample(&pSample);
    pSample->AddBuffer(pBuffer);
    pSample->SetSampleTime(timePts);
    pSample->SetSampleDuration(333333); 
    
    hr = m_sinkWriter->WriteSample(m_videoStreamIndex, pSample);
    
    if (FAILED(hr)) {
        LogHr("m_sinkWriter->WriteSample Failed", hr);
    } 
    // else {
    //    Log("Frame Written: " + std::to_string(timePts)); 
    // }
    
    SafeRelease(&pBuffer);
    SafeRelease(&pSample);
    
    return hr;
}

// Helper GUID for HEVC if not defined
// Helper GUIDs
#ifndef MFVideoFormat_HEVC
DEFINE_GUID(MFVideoFormat_HEVC, 0x43564548, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);
#endif

// Audio GUIDs (Standard WAVE_FORMAT mapping)
#ifndef MFAudioFormat_Opus
DEFINE_GUID(MFAudioFormat_Opus, 0x704f, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);
#endif
#ifndef MFAudioFormat_FLAC
DEFINE_GUID(MFAudioFormat_FLAC, 0xf1ac, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);
#endif

bool ScreenRecorder::IsHEVCSupported() {
    HRESULT hr = MFStartup(MF_VERSION);
    if (FAILED(hr)) return false;

    MFT_REGISTER_TYPE_INFO info = { 0 };
    info.guidMajorType = MFMediaType_Video;
    info.guidSubtype = MFVideoFormat_HEVC;

    IMFActivate** ppActivates = NULL;
    UINT32 count = 0;

    hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, 
                   MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE,
                   NULL, 
                   &info, 
                   &ppActivates, 
                   &count);

    if (SUCCEEDED(hr) && count > 0) {
        for (UINT32 i = 0; i < count; i++) {
            ppActivates[i]->Release();
        }
        CoTaskMemFree(ppActivates);
        // MFShutdown(); // Don't shutdown if app uses MF elsewhere, but safer to leave open or reference count?
        // MFStartup/Shutdown are ref counted. 
        MFShutdown(); 
        return true;
    }

    CoTaskMemFree(ppActivates);
    MFShutdown();
    return false;
}

// --- Audio Helpers ---

bool ScreenRecorder::InitAudio(bool useSystem, bool useMic) {
    HRESULT hr = S_OK;
    Log("--- InitAudio ---");
    Log("System Audio: " + std::string(useSystem ? "ON" : "OFF"));
    Log("Microphone: " + std::string(useMic ? "ON" : "OFF"));

    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&m_audioEnumerator);
    if (FAILED(hr)) { LogHr("Failed to Create Device Enumerator", hr); return false; }

    // 1. Initialize System Loopback (if requested)
    bool sysOk = false;
    if (useSystem) {
        hr = m_audioEnumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &m_audioDevice);
        if (FAILED(hr)) { LogHr("Failed to get Default System Audio Endpoint", hr); } 
        else {
            hr = m_audioDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, NULL, (void**)&m_audioClient);
            if (FAILED(hr)) LogHr("Failed to Activate System Audio Client", hr);
            
            if (SUCCEEDED(hr)) {
                hr = m_audioClient->GetMixFormat(&m_mixFormat);
                if (FAILED(hr)) LogHr("Failed to Get System Mix Format", hr);
                else {
                    Log("System Mix Format: " + std::to_string(m_mixFormat->nSamplesPerSec) + "Hz, Channels: " + std::to_string(m_mixFormat->nChannels));
                    
                    hr = m_audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 0, 0, m_mixFormat, NULL);
                    if (FAILED(hr)) LogHr("Failed to Initialize System Audio Client", hr);
                    else {
                        hr = m_audioClient->GetService(__uuidof(IAudioCaptureClient), (void**)&m_audioCaptureClient);
                        if (FAILED(hr)) LogHr("Failed to Get System Capture Client", hr);
                        else sysOk = true;
                    }
                }
            }
        }
    }

    // 2. Initialize Microphone (if requested)
    bool micOk = false;
    if (useMic) {
        hr = m_audioEnumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &m_micDevice); 
        if (FAILED(hr)) {
             Log("Default Communications Mic not found, trying Console...");
             hr = m_audioEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &m_micDevice);
        }

        if (FAILED(hr)) { LogHr("Failed to get Default Microphone Endpoint", hr); }
        else {
            hr = m_micDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, NULL, (void**)&m_micClient);
            if (FAILED(hr)) LogHr("Failed to Activate Mic Client", hr);
            else {
                WAVEFORMATEX* micFormat = NULL;
                hr = m_micClient->GetMixFormat(&micFormat);
                if (SUCCEEDED(hr)) {
                     Log("Mic Format: " + std::to_string(micFormat->nSamplesPerSec) + "Hz, Channels: " + std::to_string(micFormat->nChannels));
                     
                     // Check logic: if Mic Only, we transferred ownership to m_mixFormat.
                     // But we still need a valid pointer to Initialize.
                     WAVEFORMATEX* pFormatToUse = micFormat;
                     
                     if (!m_mixFormat && !useSystem) {
                         m_mixFormat = micFormat; 
                         // micFormat = NULL; // DON'T NULL IT YET, we need it below.
                         // Or better:
                         pFormatToUse = m_mixFormat;
                         // We will rely on class destructor to free m_mixFormat.
                         // But we allocated micFormat via GetMixFormat (CoTaskMemAlloc).
                         // m_mixFormat is a pointer. ScreenRecorder usually doesn't free m_mixFormat if it's just a reference?
                         // Checked class: ScreenRecorder destructor calls CoTaskMemFree(m_mixFormat).
                         // So transferring ownership is correct. 
                         // BUT we must not effectively lose the pointer before using it.
                         micFormat = NULL; // Ownership transferred.
                     } 
                     else if (useSystem && m_mixFormat) {
                         WAVEFORMATEX* closest = NULL;
                         hr = m_micClient->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, m_mixFormat, &closest);
                         if (hr == S_OK) {
                             Log("Mic supports System Format natively.");
                             CoTaskMemFree(micFormat); // Free original
                             micFormat = m_mixFormat; // Point to System Format (Do not free this pointer as it's owned by m_mixFormat or System Client?)
                             // Wait, correct logic:
                             // If we use m_mixFormat, we pass m_mixFormat to Initialize.
                             pFormatToUse = m_mixFormat;
                             micFormat = NULL; // We don't own it anymore (it's m_mixFormat).
                         } else {
                             Log("Mic does NOT support System Format. Attempting Auto-Resample.");
                             CoTaskMemFree(micFormat); // Free original
                             micFormat = m_mixFormat; 
                             pFormatToUse = m_mixFormat;
                             micFormat = NULL;
                         }
                     }

                     if (pFormatToUse) {
                         // Use 10ms buffer (100000 hns)
                         hr = m_micClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 10000000, 0, pFormatToUse, NULL); 
                         if (FAILED(hr)) {
                             LogHr("Failed to Initialize Mic Client", hr);
                         } else {
                             hr = m_micClient->GetService(__uuidof(IAudioCaptureClient), (void**)&m_micCaptureClient);
                             if (FAILED(hr)) LogHr("Failed to Get Mic Capture Client", hr);
                             else micOk = true;
                         }
                     }
                }
            }
        }
    }
    
    // Fail if we wanted audio but got neither
    if ((useSystem && !sysOk) && (useMic && !micOk)) {
         Log("Failed to initialize ANY requested audio source.");
         return false;
    }
    
    // If one failed but other succeeded, we proceed (e.g. Mic failed but System works, or vice versa)
    // But if we wanted Mic and it failed, User might be unhappy. But let's allow partial.
    if (useMic && !micOk) Log("Warning: Microphone requested but failed to init.");
    if (useSystem && !sysOk) Log("Warning: System Audio requested but failed to init.");

    return true;
}
