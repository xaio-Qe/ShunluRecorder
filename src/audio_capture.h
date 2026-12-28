#pragma once

#include "common.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Captures the default render endpoint with WASAPI loopback (system sound).
// All COM objects are created and released on the worker thread.
class AudioCapture {
public:
    using DataCallback = std::function<void(const BYTE* pcm16Stereo48k, UINT frames)>;

    AudioCapture();
    ~AudioCapture();
    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // Creates the device objects and prepares the loopback stream. Does not start capture.
    bool Open(std::wstring& error);
    // Starts the IAudioClient and the capture loop. startQpc is the shared A/V zero point.
    bool Start(DataCallback callback, long long startQpc, std::wstring& error);
    // Stops capture, flushes trailing silence and joins the worker thread. Safe to call repeatedly.
    void Stop();

    bool IsCapturing() const { return capturing_.load(std::memory_order_acquire); }
    bool Failed() const { return failed_.load(std::memory_order_acquire); }
    float Peak() const { return peak_.load(std::memory_order_relaxed); }
    std::wstring DeviceName() const { return deviceName_; }
    std::wstring ErrorText() const { return errorText_; }

    // One-shot probe used by the diagnostics command.
    static bool Probe(std::wstring& deviceName, std::wstring& error);

private:
    void WorkerProc();
    bool InitAudio(std::wstring& error);
    void CaptureLoop();
    void DrainPackets();
    void ConvertPacket(const BYTE* data, UINT frames, bool silent);
    void EmitPcm(const int16_t* pcm, UINT frames);
    void EmitSilence(UINT frames);
    void SetFailed(const std::wstring& message);
    void CloseEvents();

    HANDLE readyEvent_ = nullptr;
    HANDLE startEvent_ = nullptr;
    HANDLE startedEvent_ = nullptr;
    HANDLE stopEvent_ = nullptr;

    std::thread thread_;
    std::atomic<bool> initOk_{false};
    std::atomic<bool> startedOk_{false};
    std::atomic<bool> capturing_{false};
    std::atomic<bool> failed_{false};
    std::atomic<float> peak_{0.0f};
    std::atomic<bool> startedFlag_{false};

    std::wstring deviceName_;
    std::wstring initError_;
    std::wstring startError_;
    std::wstring errorText_;

    DataCallback callback_;
    long long startQpc_ = 0;
    long long qpcFreq_ = 0;
    long long startQpcForWorker_ = 0;
    UINT64 writtenFrames_ = 0;

    // Format of the captured stream. converted_ == false means the audio engine already
    // delivers 48 kHz / stereo / 16-bit PCM. converted_ == true means we convert the mix format.
    bool converted_ = false;
    UINT mixChannels_ = 2;
    UINT mixRate_ = 48000;
    UINT mixBits_ = 16;
    UINT mixBlockAlign_ = 4;
    bool mixFloat_ = false;

    double resampleStep_ = 1.0;
    double resamplePos_ = 1.0;
    float prevL_ = 0.0f;
    float prevR_ = 0.0f;
    bool hasPrev_ = false;

    // COM interfaces are held as void* so this header stays free of WASAPI includes.
    void* enumerator_ = nullptr;
    void* device_ = nullptr;
    void* client_ = nullptr;
    void* captureClient_ = nullptr;
    void* propStore_ = nullptr;
};
