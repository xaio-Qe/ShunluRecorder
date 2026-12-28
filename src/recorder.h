#pragma once

#include "common.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

class AudioCapture;

class Recorder {
public:
    Recorder();
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // Starts capture + encoding on the calling thread. Returns false with a user-readable error.
    bool Start(const RecordOptions& opt, std::wstring& error);
    // Stops capture, joins all capture threads and finalizes the MP4. Blocks until finished.
    void Stop();

    bool IsActive() const { return active_.load(std::memory_order_acquire); }
    bool StopRequested() const { return stopRequested_.load(std::memory_order_acquire); }
    RecordStats Stats() const;
    std::wstring StopReason() const;
    std::wstring LastError() const;
    std::wstring AudioNote() const;
    std::wstring LastPath() const { return lastPath_; }
    uint64_t LastFileSize() const { return lastFileSize_; }
    double LastDuration() const { return lastDuration_; }
    std::wstring EncoderName() const { return encoderName_; }
    std::wstring CaptureBackendName() const { return backendName_; }

    static std::pair<int, int> ComputeOutputSize(int srcW, int srcH, int resolutionOption);
    static uint32_t ComputeBitrate(int width, int height, int fps, int quality);
    static std::wstring DetectHardwareEncoder();
    static bool IsCaptureSupported();

private:
    void OnFrameArrived(winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& sender,
                        winrt::Windows::Foundation::IInspectable const& args);
    void OnItemClosed(winrt::Windows::Graphics::Capture::GraphicsCaptureItem const& sender,
                      winrt::Windows::Foundation::IInspectable const& args);
    void OnAudioData(const BYTE* data, UINT frames);

    bool CreateD3DDevice(std::wstring& error);
    bool CreateWriter(std::wstring& error);
    void WriterProc();
    bool EnqueueSample(DWORD stream, Microsoft::WRL::ComPtr<IMFSample> sample);
    void StopWriterThread();
    bool CreateOutputTextures();
    bool EnsureLatestTextureLocked(int width, int height);
    bool EnsureNv12PipelineLocked(int srcW, int srcH);
    bool EnsureSourceReadbackLocked(int width, int height);
    bool GrabLatestToBuffer(uint64_t& seqOut);
    bool WriteVideoSample(uint64_t frameIndex, LONGLONG timestamp, LONGLONG duration);
    bool CreateSampleFromMemory(const BYTE* data, DWORD bytes, LONGLONG timestamp, LONGLONG duration,
                                Microsoft::WRL::ComPtr<IMFSample>& sample);
    void PacerProc();
    void ReadbackProc();
    bool AcquireDxgiOutput(std::wstring& error, bool updateSourceSize);
    bool InitDxgiFallback(std::wstring& error);
    bool InitGdiFallback(std::wstring& error);
    void DxgiProc();
    void GdiProc();
    void EnsureFallbackLatestTexture();
    void Fail(const std::wstring& message);
    void RequestAutoStop(const std::wstring& reason, bool isError);
    void CloseCaptureObjects();
    void ReleaseGraphics();
    void CleanupPartialStart();

    // Options and session state
    RecordOptions opt_;
    int outW_ = 0;
    int outH_ = 0;
    int srcW_ = 0;
    int srcH_ = 0;
    uint32_t bitrate_ = 0;
    std::atomic<bool> active_{false};
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> closing_{false};
    std::atomic<int64_t> startQpc_{0};
    long long qpcFreq_ = 0;
    bool timePeriodActive_ = false;
    HANDLE firstFrameEvent_ = nullptr;
    bool firstFrameSignaled_ = false;
    int poolW_ = 0;
    int poolH_ = 0;

    // WGC / WinRT
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool framePool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice_{nullptr};
    winrt::event_token frameToken_{};
    winrt::event_token closedToken_{};
    bool frameHandlerAttached_ = false;
    bool closedHandlerAttached_ = false;
    std::atomic<int> activeCallbacks_{0};

    // D3D11
    Microsoft::WRL::ComPtr<ID3D11Device> d3d_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> latestTex_;
    int latestW_ = 0;
    int latestH_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> nv12Tex_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> nv12Staging_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> srcReadback_;
    int srcRbW_ = 0;
    int srcRbH_ = 0;
    Microsoft::WRL::ComPtr<ID3D11VideoDevice> videoDevice_;
    Microsoft::WRL::ComPtr<ID3D11VideoContext> videoContext_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorEnumerator> vpEnum_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessor> vp_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorInputView> vpInView_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorOutputView> vpOutView_;
    int vpInW_ = 0;
    int vpInH_ = 0;

    // Frame delivery
    std::mutex gpuMutex_;
    std::atomic<uint64_t> latestSeq_{0};
    uint64_t gpuSeq_ = 0;
    uint64_t processedSeq_ = 0;
    std::vector<uint8_t> frameBytes_;
    std::vector<uint8_t> publishedFrame_;
    std::vector<uint8_t> scratchFrame_;
    std::mutex publishMutex_;
    std::atomic<uint64_t> publishedSeq_{0};
    std::thread readbackThread_;

    // Encoder
    Microsoft::WRL::ComPtr<IMFSinkWriter> writer_;
    DWORD videoStream_ = 0;
    DWORD audioStream_ = 0;
    bool hasAudioStream_ = false;
    struct EncodeTask {
        DWORD stream = 0;
        Microsoft::WRL::ComPtr<IMFSample> sample;
    };
    std::deque<EncodeTask> encodeQueue_;
    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::condition_variable queueSpaceCv_;
    std::thread writerThread_;
    HANDLE writerReadyEvent_ = nullptr;
    bool writerInitOk_ = false;
    bool finalizeRequested_ = false;
    bool writeFailed_ = false;
    HRESULT finalizeHr_ = S_OK;
    std::wstring writerError_;
    std::unique_ptr<AudioCapture> audio_;
    std::atomic<uint64_t> framesWritten_{0};
    std::atomic<uint64_t> duplicateFrames_{0};
    uint64_t audioFrames_ = 0;
    std::thread pacerThread_;

    // Fallback capture backends (DXGI Desktop Duplication / GDI BitBlt).
    enum class Backend { None, Wgc, Dxgi, Gdi };
    Backend backend_ = Backend::None;
    std::wstring backendName_;
    std::thread fallbackThread_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> dxgiDup_;
    RECT dxgiOutputRect_{};
    RECT gdiDisplayRect_{};
    bool fallbackWindow_ = false;

    // Results and diagnostics
    mutable std::mutex reasonMutex_;
    std::wstring finalError_;
    std::wstring autoStopReason_;
    std::wstring audioNote_;
    std::wstring lastPath_;
    std::wstring encoderName_;
    uint64_t lastFileSize_ = 0;
    double lastDuration_ = 0.0;
};
