#include "audio_capture.h"

#include "util.h"

#include <audioclient.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propvarutil.h>
#include <propsys.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClassName[] = L"AudioCapture";
constexpr UINT kOutRate = 48000;
constexpr UINT kOutChannels = 2;
constexpr UINT kChunkFrames = 480;  // 10 ms

const PROPERTYKEY kPkeyDeviceFriendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

long long QpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

template <typename T>
T* As(void* p) {
    return reinterpret_cast<T*>(p);
}

inline float ClampFloat(float v) {
    if (v > 1.0f) return 1.0f;
    if (v < -1.0f) return -1.0f;
    return v;
}

inline int16_t ToS16(float v) {
    v = ClampFloat(v);
    const long n = std::lround(v * 32767.0f);
    return static_cast<int16_t>(std::clamp<long>(n, -32768, 32767));
}

}  // namespace

AudioCapture::AudioCapture() = default;

AudioCapture::~AudioCapture() {
    Stop();
}

bool AudioCapture::Open(std::wstring& error) {
    util::DebugLog(L"AudioCapture::Open enter");
    if (thread_.joinable()) {
        error = L"音频捕获已初始化";
        return false;
    }
    failed_.store(false);
    capturing_.store(false);
    initOk_.store(false);
    startedOk_.store(false);
    startedFlag_.store(false);
    initError_.clear();
    startError_.clear();
    errorText_.clear();
    deviceName_.clear();

    readyEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    startEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    startedEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!readyEvent_ || !startEvent_ || !startedEvent_ || !stopEvent_) {
        CloseEvents();
        error = L"无法创建音频同步事件";
        return false;
    }

    thread_ = std::thread(&AudioCapture::WorkerProc, this);
    const DWORD wait = WaitForSingleObject(readyEvent_, 8000);
    if (wait != WAIT_OBJECT_0) {
        error = L"初始化系统声音超时";
        SetEvent(stopEvent_);
        if (thread_.joinable()) thread_.join();
        CloseEvents();
        return false;
    }
    if (!initOk_.load(std::memory_order_acquire)) {
        util::DebugLog(L"AudioCapture::Open failed: " + (initError_.empty() ? std::wstring(L"unknown") : initError_));
        error = initError_.empty() ? L"无法打开系统声音设备" : initError_;
        if (thread_.joinable()) thread_.join();
        CloseEvents();
        return false;
    }
    error.clear();
    util::DebugLog(L"AudioCapture::Open OK, device=" + deviceName_);
    return true;
}

bool AudioCapture::Start(DataCallback callback, long long startQpc, std::wstring& error) {
    if (!thread_.joinable() || !initOk_.load(std::memory_order_acquire)) {
        error = L"系统声音尚未初始化";
        return false;
    }
    callback_ = std::move(callback);
    startQpcForWorker_ = startQpc;
    startedOk_.store(false);
    startedFlag_.store(false);
    ResetEvent(startedEvent_);
    SetEvent(startEvent_);
    const DWORD wait = WaitForSingleObject(startedEvent_, 5000);
    util::DebugLog(L"AudioCapture::Start wait=" + std::to_wstring(wait) + L" ok=" + std::to_wstring(startedOk_.load() ? 1 : 0));
    if (wait != WAIT_OBJECT_0 || !startedOk_.load(std::memory_order_acquire)) {
        error = startError_.empty() ? L"无法启动系统声音捕获" : startError_;
        return false;
    }
    error.clear();
    return true;
}

void AudioCapture::Stop() {
    util::DebugLog(L"AudioCapture::Stop enter");
    if (stopEvent_) SetEvent(stopEvent_);
    if (thread_.joinable()) thread_.join();
    util::DebugLog(L"AudioCapture::Stop joined");
    capturing_.store(false, std::memory_order_release);
    CloseEvents();
    callback_ = nullptr;
    enumerator_ = nullptr;
    device_ = nullptr;
    client_ = nullptr;
    captureClient_ = nullptr;
    propStore_ = nullptr;
}

void AudioCapture::CloseEvents() {
    if (readyEvent_) { CloseHandle(readyEvent_); readyEvent_ = nullptr; }
    if (startEvent_) { CloseHandle(startEvent_); startEvent_ = nullptr; }
    if (startedEvent_) { CloseHandle(startedEvent_); startedEvent_ = nullptr; }
    if (stopEvent_) { CloseHandle(stopEvent_); stopEvent_ = nullptr; }
}

void AudioCapture::SetFailed(const std::wstring& message) {
    if (!failed_.exchange(true, std::memory_order_acq_rel)) {
        errorText_ = message;
    }
}

void AudioCapture::WorkerProc() {
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool coInit = SUCCEEDED(coHr);

    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    qpcFreq_ = freq.QuadPart;

    std::wstring err;
    const bool ok = InitAudio(err);
    initOk_.store(ok, std::memory_order_release);
    if (!ok) initError_ = err;
    SetEvent(readyEvent_);
    if (!ok) {
        if (coInit) CoUninitialize();
        return;
    }

    HANDLE waits[2] = {startEvent_, stopEvent_};
    const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    if (w == WAIT_OBJECT_0) {
        const HRESULT hr = As<IAudioClient>(client_)->Start();
        util::DebugLog(L"AudioCapture IAudioClient::Start hr=" + util::FormatHResult(hr));
        if (FAILED(hr)) {
            startError_ = L"无法启动系统声音回环捕获（" + util::FormatHResult(hr) + L"）";
            startedOk_.store(false, std::memory_order_release);
            SetEvent(startedEvent_);
        } else {
            startQpc_ = startQpcForWorker_;
            writtenFrames_ = 0;
            startedOk_.store(true, std::memory_order_release);
            SetEvent(startedEvent_);
            capturing_.store(true, std::memory_order_release);
            util::DebugLog(L"AudioCapture capture loop enter");
            CaptureLoop();
            util::DebugLog(L"AudioCapture capture loop exit");
            capturing_.store(false, std::memory_order_release);
            As<IAudioClient>(client_)->Stop();
        }
    }

    // Release every COM interface on the owning thread.
    As<IAudioCaptureClient>(captureClient_)->Release();
    captureClient_ = nullptr;
    As<IAudioClient>(client_)->Release();
    client_ = nullptr;
    if (propStore_) {
        As<IPropertyStore>(propStore_)->Release();
        propStore_ = nullptr;
    }
    As<IMMDevice>(device_)->Release();
    device_ = nullptr;
    As<IMMDeviceEnumerator>(enumerator_)->Release();
    enumerator_ = nullptr;
    if (coInit) CoUninitialize();
}

bool AudioCapture::InitAudio(std::wstring& error) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) {
        error = L"无法初始化音频设备枚举器（" + util::FormatHResult(hr) + L"）";
        return false;
    }
    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr)) {
        error = L"未检测到可用的扬声器或耳机输出设备";
        return false;
    }

    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store))) {
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(store->GetValue(kPkeyDeviceFriendlyName, &var)) && var.vt == VT_LPWSTR && var.pwszVal) {
            deviceName_ = var.pwszVal;
        }
        PropVariantClear(&var);
    }
    if (deviceName_.empty()) deviceName_ = L"默认输出设备";

    ComPtr<IAudioClient> client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(hr)) {
        error = L"无法打开系统声音输出设备（" + util::FormatHResult(hr) + L"）";
        return false;
    }

    const DWORD baseFlags = AUDCLNT_STREAMFLAGS_LOOPBACK;
    const DWORD convertFlags = baseFlags | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    WAVEFORMATEX want{};
    want.wFormatTag = WAVE_FORMAT_PCM;
    want.nChannels = 2;
    want.nSamplesPerSec = kOutRate;
    want.wBitsPerSample = 16;
    want.nBlockAlign = 4;
    want.nAvgBytesPerSec = kOutRate * 4;
    want.cbSize = 0;

    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, convertFlags, 0, 0, &want, nullptr);
    if (SUCCEEDED(hr)) {
        converted_ = false;
        mixChannels_ = 2;
        mixRate_ = kOutRate;
        mixBits_ = 16;
        mixBlockAlign_ = 4;
        mixFloat_ = false;
    } else {
        // Fallback: capture the endpoint mix format and convert to 48 kHz stereo S16 ourselves.
        WAVEFORMATEX* mix = nullptr;
        hr = client->GetMixFormat(&mix);
        if (FAILED(hr) || !mix) {
            error = L"无法获取系统声音格式（" + util::FormatHResult(hr) + L"）";
            return false;
        }
        converted_ = true;
        mixChannels_ = mix->nChannels;
        mixRate_ = mix->nSamplesPerSec;
        mixBits_ = mix->wBitsPerSample;
        mixBlockAlign_ = mix->nBlockAlign;
        mixFloat_ = (mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
        if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix);
            mixFloat_ = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != FALSE;
        }
        const bool validBits = (mixBits_ == 16 || mixBits_ == 24 || mixBits_ == 32 ||
                                (mixBits_ == 64 && mixFloat_));
        if (mixChannels_ < 1 || mixRate_ < 8000 || !validBits) {
            CoTaskMemFree(mix);
            error = L"当前音频设备的混音格式不受支持";
            return false;
        }
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, baseFlags, 0, 0, mix, nullptr);
        CoTaskMemFree(mix);
        if (FAILED(hr)) {
            error = L"无法初始化系统声音回环捕获（" + util::FormatHResult(hr) + L"）";
            return false;
        }
    }

    ComPtr<IAudioCaptureClient> capture;
    hr = client->GetService(IID_PPV_ARGS(&capture));
    if (FAILED(hr)) {
        error = L"无法获取系统声音捕获接口（" + util::FormatHResult(hr) + L"）";
        return false;
    }

    enumerator_ = enumerator.Detach();
    device_ = device.Detach();
    client_ = client.Detach();
    captureClient_ = capture.Detach();
    propStore_ = store.Detach();

    resampleStep_ = static_cast<double>(kOutRate) / static_cast<double>(mixRate_);
    resamplePos_ = resampleStep_;
    hasPrev_ = false;
    prevL_ = prevR_ = 0.0f;
    return true;
}

void AudioCapture::CaptureLoop() {
    auto expectedFrames = [&]() -> uint64_t {
        const long long now = QpcNow();
        const double sec = static_cast<double>(now - startQpc_) / static_cast<double>(qpcFreq_);
        return sec > 0.0 ? static_cast<uint64_t>(sec * static_cast<double>(kOutRate)) : 0ull;
    };

    while (WaitForSingleObject(stopEvent_, 8) == WAIT_TIMEOUT) {
        DrainPackets();
        if (failed_.load(std::memory_order_acquire)) break;
        const uint64_t target = expectedFrames();
        // Loopback produces no packets while the system is silent. Fill long gaps with silence
        // so the audio track stays aligned with the video clock.
        constexpr uint64_t kSilenceThreshold = 1920;  // 40 ms
        constexpr uint64_t kKeepBack = 960;           // keep 20 ms of natural packet jitter
        if (target > writtenFrames_ + kSilenceThreshold) {
            const uint64_t until = target - kKeepBack;
            while (writtenFrames_ + kChunkFrames <= until) {
                EmitSilence(kChunkFrames);
            }
        }
    }
    if (!failed_.load(std::memory_order_acquire)) {
        DrainPackets();
    }
    // Trailing silence makes the audio stream end together with the video.
    const uint64_t target = expectedFrames();
    while (!failed_.load(std::memory_order_acquire) && writtenFrames_ < target) {
        const UINT chunk = static_cast<UINT>(std::min<uint64_t>(kChunkFrames, target - writtenFrames_));
        EmitSilence(chunk);
    }
}

void AudioCapture::DrainPackets() {
    auto* capture = As<IAudioCaptureClient>(captureClient_);
    for (;;) {
        if (failed_.load(std::memory_order_acquire)) return;
        UINT32 packetFrames = 0;
        HRESULT hr = capture->GetNextPacketSize(&packetFrames);
        if (FAILED(hr)) {
            SetFailed(L"读取系统声音失败（" + util::FormatHResult(hr) + L"）");
            return;
        }
        if (packetFrames == 0) return;

        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
        if (FAILED(hr)) {
            SetFailed(L"读取系统声音失败（" + util::FormatHResult(hr) + L"）");
            return;
        }
        const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        if (frames > 0) {
            if (!converted_) {
                if (silent) EmitSilence(frames);
                else EmitPcm(reinterpret_cast<const int16_t*>(data), frames);
            } else {
                ConvertPacket(data, frames, silent);
            }
        }
        hr = capture->ReleaseBuffer(frames);
        if (FAILED(hr)) {
            SetFailed(L"释放系统声音缓冲区失败（" + util::FormatHResult(hr) + L"）");
            return;
        }
    }
}

void AudioCapture::ConvertPacket(const BYTE* data, UINT frames, bool silent) {
    const UINT bytesPerSample = mixBits_ / 8;
    const UINT ch = mixChannels_;
    const UINT blockAlign = mixBlockAlign_;
    std::vector<int16_t> out;
    out.reserve(static_cast<size_t>(frames * resampleStep_) + 16);

    auto readChannel = [&](const BYTE* frameBase, UINT channel) -> float {
        if (silent || !frameBase) return 0.0f;
        const BYTE* p = frameBase + static_cast<size_t>(channel) * bytesPerSample;
        if (mixFloat_) {
            if (mixBits_ == 32) {
                float v = 0.0f;
                std::memcpy(&v, p, sizeof(v));
                return v;
            }
            if (mixBits_ == 64) {
                double v = 0.0;
                std::memcpy(&v, p, sizeof(v));
                return static_cast<float>(v);
            }
            return 0.0f;
        }
        if (mixBits_ == 16) {
            int16_t v = 0;
            std::memcpy(&v, p, sizeof(v));
            return static_cast<float>(v) / 32768.0f;
        }
        if (mixBits_ == 24) {
            int32_t v = static_cast<int32_t>(p[0]) |
                        (static_cast<int32_t>(p[1]) << 8) |
                        (static_cast<int32_t>(p[2]) << 16);
            if (v & 0x800000) v |= ~0xFFFFFF;
            return static_cast<float>(v) / 8388608.0f;
        }
        if (mixBits_ == 32) {
            int32_t v = 0;
            std::memcpy(&v, p, sizeof(v));
            return static_cast<float>(static_cast<double>(v) / 2147483648.0);
        }
        return 0.0f;
    };

    auto pushSample = [&](float l, float r) {
        const size_t old = out.size();
        out.resize(old + 2);
        out[old] = ToS16(l);
        out[old + 1] = ToS16(r);
    };

    for (UINT i = 0; i < frames; ++i) {
        const BYTE* base = (data && !silent) ? data + static_cast<size_t>(i) * blockAlign : nullptr;
        float l = 0.0f, r = 0.0f;
        if (ch == 1) {
            l = r = readChannel(base, 0);
        } else if (ch == 2) {
            l = readChannel(base, 0);
            r = readChannel(base, 1);
        } else {
            // Standard Windows channel order: FL, FR, FC, LFE, BL, BR, SL, SR, ...
            const float fl = readChannel(base, 0);
            const float fr = readChannel(base, 1);
            const float fc = readChannel(base, 2);
            const float lfe = ch > 3 ? readChannel(base, 3) : 0.0f;
            const float bl = ch > 4 ? readChannel(base, 4) : 0.0f;
            const float br = ch > 5 ? readChannel(base, 5) : 0.0f;
            const float sl = ch > 6 ? readChannel(base, 6) : 0.0f;
            const float sr = ch > 7 ? readChannel(base, 7) : 0.0f;
            constexpr float kM3 = 0.70710678f;
            l = fl + fc * kM3 + lfe * 0.5f + (bl + sl) * kM3;
            r = fr + fc * kM3 + lfe * 0.5f + (br + sr) * kM3;
        }

        if (!hasPrev_) {
            hasPrev_ = true;
            prevL_ = l;
            prevR_ = r;
            resamplePos_ = resampleStep_;
            continue;
        }
        while (resamplePos_ <= 1.0) {
            const float t = static_cast<float>(resamplePos_);
            pushSample(prevL_ + (l - prevL_) * t, prevR_ + (r - prevR_) * t);
            resamplePos_ += resampleStep_;
        }
        prevL_ = l;
        prevR_ = r;
        resamplePos_ -= 1.0;
    }

    // If the stream is pure silence, we still need the resampler state to advance. The loop
    // above already ran for silent frames (readChannel returns zeros), so just emit the result.
    if (!out.empty()) {
        EmitPcm(out.data(), static_cast<UINT>(out.size() / 2));
    }
}

void AudioCapture::EmitPcm(const int16_t* pcm, UINT frames) {
    if (!pcm || frames == 0) return;
    int peakValue = 0;
    const size_t samples = static_cast<size_t>(frames) * 2;
    for (size_t i = 0; i < samples; ++i) {
        const int v = pcm[i] < 0 ? -static_cast<int>(pcm[i]) : static_cast<int>(pcm[i]);
        if (v > peakValue) peakValue = v;
    }
    const float inst = std::min(1.0f, static_cast<float>(peakValue) / 32768.0f);
    const float prev = peak_.load(std::memory_order_relaxed);
    const float smoothed = inst > prev ? (prev * 0.25f + inst * 0.75f) : (prev * 0.82f + inst * 0.18f);
    peak_.store(std::max(0.0f, std::min(1.0f, smoothed)), std::memory_order_relaxed);

    if (callback_) {
        try {
            callback_(reinterpret_cast<const BYTE*>(pcm), frames);
        } catch (...) {
            SetFailed(L"写入系统声音时发生内部错误");
            return;
        }
    }
    writtenFrames_ += frames;
}

void AudioCapture::EmitSilence(UINT frames) {
    int16_t zeros[kChunkFrames * 2]{};
    while (frames > 0) {
        const UINT n = std::min<UINT>(frames, kChunkFrames);
        EmitPcm(zeros, n);
        frames -= n;
    }
}

bool AudioCapture::Probe(std::wstring& deviceName, std::wstring& error) {
    AudioCapture probe;
    std::wstring err;
    const bool ok = probe.Open(err);
    probe.Stop();
    if (!ok) {
        deviceName.clear();
        error = err;
        return false;
    }
    deviceName = probe.deviceName_;
    error.clear();
    return true;
}
