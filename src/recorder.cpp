#include "recorder.h"

#include "audio_capture.h"
#include "util.h"

#include <d3d11_1.h>
#include <d3d10.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <codecapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <icodecapi.h>
#include <timeapi.h>

#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <limits>

using Microsoft::WRL::ComPtr;
namespace winrt {
using namespace ::winrt::Windows::Graphics::Capture;
using namespace ::winrt::Windows::Graphics::DirectX;
using namespace ::winrt::Windows::Graphics::DirectX::Direct3D11;
}  // namespace winrt

namespace {

constexpr DWORD kAudioBytesPerFrame = 4;  // stereo, 16-bit
constexpr UINT kAudioRate = 48000;

long long QpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

inline int EvenFloor(int v) {
    v &= ~1;
    return v < 2 ? 2 : v;
}

struct CallbackGuard {
    std::atomic<int>& counter;
    explicit CallbackGuard(std::atomic<int>& c) : counter(c) { counter.fetch_add(1, std::memory_order_acq_rel); }
    ~CallbackGuard() { counter.fetch_sub(1, std::memory_order_acq_rel); }
};

void ResizeBgraBilinear(const BYTE* src, int srcPitch, int sw, int sh, uint8_t* dst, int ow, int oh) {
    std::memset(dst, 0, static_cast<size_t>(ow) * oh * 4);
    if (sw <= 0 || sh <= 0 || ow <= 0 || oh <= 0) return;
    const double scale = std::min(static_cast<double>(ow) / sw, static_cast<double>(oh) / sh);
    const int dw = std::max(1, static_cast<int>(std::llround(sw * scale)));
    const int dh = std::max(1, static_cast<int>(std::llround(sh * scale)));
    const int dx = (ow - dw) / 2;
    const int dy = (oh - dh) / 2;
    std::vector<int> x0s(static_cast<size_t>(dw)), x1s(static_cast<size_t>(dw)), wxs(static_cast<size_t>(dw));
    for (int x = 0; x < dw; ++x) {
        double sx = (x + 0.5) * sw / dw - 0.5;
        if (sx < 0.0) sx = 0.0;
        if (sx > sw - 1.0) sx = sw - 1.0;
        const int x0 = static_cast<int>(sx);
        x0s[x] = x0;
        x1s[x] = std::min(x0 + 1, sw - 1);
        wxs[x] = static_cast<int>((sx - x0) * 256.0 + 0.5);
    }
    for (int y = 0; y < dh; ++y) {
        double sy = (y + 0.5) * sh / dh - 0.5;
        if (sy < 0.0) sy = 0.0;
        if (sy > sh - 1.0) sy = sh - 1.0;
        const int y0 = static_cast<int>(sy);
        const int y1 = std::min(y0 + 1, sh - 1);
        const int wy = static_cast<int>((sy - y0) * 256.0 + 0.5);
        const BYTE* row0 = src + static_cast<size_t>(y0) * srcPitch;
        const BYTE* row1 = src + static_cast<size_t>(y1) * srcPitch;
        BYTE* outRow = dst + (static_cast<size_t>(dy + y) * ow + dx) * 4;
        for (int x = 0; x < dw; ++x) {
            const int wx = wxs[x];
            const BYTE* p00 = row0 + static_cast<size_t>(x0s[x]) * 4;
            const BYTE* p10 = row0 + static_cast<size_t>(x1s[x]) * 4;
            const BYTE* p01 = row1 + static_cast<size_t>(x0s[x]) * 4;
            const BYTE* p11 = row1 + static_cast<size_t>(x1s[x]) * 4;
            const int w00 = (256 - wx) * (256 - wy);
            const int w10 = wx * (256 - wy);
            const int w01 = (256 - wx) * wy;
            const int w11 = wx * wy;
            for (int c = 0; c < 4; ++c) {
                const int v = p00[c] * w00 + p10[c] * w10 + p01[c] * w01 + p11[c] * w11 + 32768;
                outRow[x * 4 + c] = static_cast<BYTE>(v >> 16);
            }
        }
    }
}

size_t Nv12Size(int width, int height) {
    return static_cast<size_t>(width) * height + static_cast<size_t>(width) * (height / 2);
}

// CPU fallback: BT.709 limited-range NV12 conversion (only used when the D3D11 video processor
// is unavailable). The source is BGRA with even dimensions; the destination is tightly packed
// Y plane followed by the interleaved UV plane expected by Media Foundation and H.264 encoders.
void ConvertBgraToNv12(const uint8_t* bgra, int width, int height, uint8_t* nv12) {
    const size_t ySize = static_cast<size_t>(width) * height;
    uint8_t* yPlane = nv12;
    uint8_t* uvPlane = nv12 + ySize;
    auto clampByte = [](int v) -> uint8_t { return static_cast<uint8_t>(std::clamp(v, 0, 255)); };
    for (int y = 0; y < height; ++y) {
        const uint8_t* row = bgra + static_cast<size_t>(y) * width * 4;
        uint8_t* out = yPlane + static_cast<size_t>(y) * width;
        for (int x = 0; x < width; ++x) {
            const int b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2];
            out[x] = clampByte(static_cast<int>(std::lround(16.0 + 0.182586 * r + 0.614231 * g + 0.062007 * b)));
        }
    }
    for (int y = 0; y < height; y += 2) {
        const uint8_t* row0 = bgra + static_cast<size_t>(y) * width * 4;
        const uint8_t* row1 = bgra + static_cast<size_t>(y + 1) * width * 4;
        uint8_t* out = uvPlane + static_cast<size_t>(y / 2) * width;
        for (int x = 0; x < width; x += 2) {
            int b = 0, g = 0, r = 0;
            for (int dy = 0; dy < 2; ++dy) {
                const uint8_t* row = dy == 0 ? row0 : row1;
                for (int dx = 0; dx < 2; ++dx) {
                    const uint8_t* p = row + (x + dx) * 4;
                    b += p[0]; g += p[1]; r += p[2];
                }
            }
            const double rd = r * 0.25, gd = g * 0.25, bd = b * 0.25;
            const int u = static_cast<int>(std::lround(128.0 - 0.10065 * rd - 0.33857 * gd + 0.43922 * bd));
            const int v = static_cast<int>(std::lround(128.0 + 0.43922 * rd - 0.39896 * gd - 0.04027 * bd));
            out[x] = static_cast<uint8_t>(std::clamp(u, 16, 240));
            out[x + 1] = static_cast<uint8_t>(std::clamp(v, 16, 240));
        }
    }
}

long long RectArea(const RECT& r) {
    const long long w = static_cast<long long>(r.right) - r.left;
    const long long h = static_cast<long long>(r.bottom) - r.top;
    return w > 0 && h > 0 ? w * h : 0;
}

long long RectIntersectArea(const RECT& a, const RECT& b) {
    RECT r{std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
    return RectArea(r);
}

// Picks the smallest H.264 level that can carry width x height at fps. The Media Foundation
// encoder otherwise guesses a level from the resolution alone and rejects high frame rates
// such as 1920x1200@240 (which is legal at Level 6.1).
uint32_t PickH264Level(int width, int height, int fps) {
    const long long frameMbs = static_cast<long long>((width + 15) / 16) * ((height + 15) / 16);
    const long long mbsPerSecond = frameMbs * std::max(1, fps);
    struct LevelLimit { long long maxFrameMbs; long long maxMbsPerSec; uint32_t level; };
    static const LevelLimit kLimits[] = {
        {3600, 108000, eAVEncH264VLevel3_1},
        {8192, 245760, eAVEncH264VLevel4},
        {8704, 522240, eAVEncH264VLevel4_2},
        {22080, 589824, eAVEncH264VLevel5},
        {36864, 983040, eAVEncH264VLevel5_1},
        {36864, 2073600, eAVEncH264VLevel5_2},
        {139264, 8355840, eAVEncH264VLevel6_1},
        {139264, 16711680, eAVEncH264VLevel6_2},
    };
    for (const auto& limit : kLimits) {
        if (frameMbs <= limit.maxFrameMbs && mbsPerSecond <= limit.maxMbsPerSec) return limit.level;
    }
    return eAVEncH264VLevel6_2;
}

bool GetWindowFrameRect(HWND hwnd, RECT& out) {
    if (!IsWindow(hwnd)) return false;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &out, sizeof(out))) &&
        out.right > out.left && out.bottom > out.top) {
        return true;
    }
    return GetWindowRect(hwnd, &out) != FALSE;
}

}  // namespace

Recorder::Recorder() = default;

Recorder::~Recorder() {
    Stop();
}

bool Recorder::IsCaptureSupported() {
    try {
        return winrt::GraphicsCaptureSession::IsSupported();
    } catch (...) {
        return false;
    }
}

std::wstring Recorder::DetectHardwareEncoder() {
    MFT_REGISTER_TYPE_INFO inInfo{MFMediaType_Video, MFVideoFormat_NV12};
    MFT_REGISTER_TYPE_INFO outInfo{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** activates = nullptr;
    UINT32 count = 0;
    std::wstring best;
    const HRESULT hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER,
                                 MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
                                 &inInfo, &outInfo, &activates, &count);
    if (SUCCEEDED(hr) && activates) {
        for (UINT32 i = 0; i < count; ++i) {
            WCHAR* name = nullptr;
            UINT32 cch = 0;
            if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &cch)) && name) {
                if (best.empty()) best = name;
                CoTaskMemFree(name);
            }
            activates[i]->Release();
        }
        CoTaskMemFree(activates);
    }
    return best;
}

std::pair<int, int> Recorder::ComputeOutputSize(int srcW, int srcH, int resolutionOption) {
    srcW = std::max(2, srcW);
    srcH = std::max(2, srcH);
    int capW = 0, capH = 0;
    if (!ResolutionCap(resolutionOption, capW, capH)) {
        return {EvenFloor(srcW), EvenFloor(srcH)};
    }
    const double scale = std::min(1.0, std::min(static_cast<double>(capW) / srcW, static_cast<double>(capH) / srcH));
    int w = static_cast<int>(std::llround(srcW * scale));
    int h = static_cast<int>(std::llround(srcH * scale));
    return {EvenFloor(w), EvenFloor(h)};
}

uint32_t Recorder::ComputeBitrate(int width, int height, int fps, int quality) {
    const double raw = static_cast<double>(width) * height * std::max(1, fps) * QualityBitsPerPixel(quality);
    const double clamped = std::clamp(raw, 4000000.0, 160000000.0);
    return static_cast<uint32_t>(std::llround(clamped / 1000.0) * 1000.0);
}

std::wstring Recorder::StopReason() const {
    std::lock_guard<std::mutex> lk(reasonMutex_);
    return autoStopReason_;
}

std::wstring Recorder::LastError() const {
    std::lock_guard<std::mutex> lk(reasonMutex_);
    return finalError_;
}

std::wstring Recorder::AudioNote() const {
    std::lock_guard<std::mutex> lk(reasonMutex_);
    return audioNote_;
}

RecordStats Recorder::Stats() const {
    RecordStats s;
    s.outW = outW_;
    s.outH = outH_;
    s.fps = opt_.fps;
    s.quality = opt_.quality;
    s.bitrate = bitrate_;
    s.frames = framesWritten_.load(std::memory_order_relaxed);
    s.duplicateFrames = duplicateFrames_.load(std::memory_order_relaxed);
    s.audioStream = hasAudioStream_;
    if (audio_) {
        s.audioActive = audio_->IsCapturing();
        s.audioFailed = audio_->Failed();
        s.audioPeak = audio_->Peak();
    }
    {
        std::lock_guard<std::mutex> lk(reasonMutex_);
        s.audioNote = audioNote_;
    }
    const long long t0 = startQpc_.load(std::memory_order_acquire);
    if (t0 != 0 && qpcFreq_ > 0) {
        s.elapsedSec = std::max(0.0, static_cast<double>(QpcNow() - t0) / static_cast<double>(qpcFreq_));
    }
    s.active = active_.load(std::memory_order_acquire);
    return s;
}

void Recorder::Fail(const std::wstring& message) {
    util::DebugLog(L"Fail: " + message);
    {
        std::lock_guard<std::mutex> lk(reasonMutex_);
        if (finalError_.empty()) finalError_ = message;
    }
    stopRequested_.store(true, std::memory_order_release);
}

void Recorder::RequestAutoStop(const std::wstring& reason, bool isError) {
    util::DebugLog(L"RequestAutoStop: " + reason + L" error=" + std::to_wstring(isError ? 1 : 0));
    {
        std::lock_guard<std::mutex> lk(reasonMutex_);
        if (autoStopReason_.empty()) autoStopReason_ = reason;
        if (isError && finalError_.empty()) finalError_ = reason;
    }
    stopRequested_.store(true, std::memory_order_release);
}

bool Recorder::CreateD3DDevice(std::wstring& error) {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                   static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                                   &d3d_, nullptr, &ctx_);
    if (FAILED(hr)) {
        flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                               static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                               &d3d_, nullptr, &ctx_);
    }
    if (FAILED(hr)) {
        flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels,
                               static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                               &d3d_, nullptr, &ctx_);
    }
    if (FAILED(hr) || !d3d_ || !ctx_) {
        error = L"无法创建 Direct3D 11 设备（" + util::FormatHResult(hr) + L"）";
        return false;
    }
    // The immediate context is touched by the capture thread and the pacer thread (serialized
    // by gpuMutex_). D3D11 still requires multithread protection for correct per-thread state
    // when a context is used from more than one thread.
    {
        ComPtr<ID3D10Multithread> multithread;
        if (SUCCEEDED(ctx_.As(&multithread)) && multithread) {
            multithread->SetMultithreadProtected(TRUE);
        }
    }
    // Video processor is optional; the CPU scaler covers devices without it.
    d3d_.As(&videoDevice_);
    ctx_.As(&videoContext_);
    if (!videoDevice_ || !videoContext_) {
        videoDevice_.Reset();
        videoContext_.Reset();
    }
    return true;
}

bool Recorder::CreateOutputTextures() {
    nv12Tex_.Reset();
    nv12Staging_.Reset();

    D3D11_TEXTURE2D_DESC d{};
    d.Width = static_cast<UINT>(outW_);
    d.Height = static_cast<UINT>(outH_);
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_NV12;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_RENDER_TARGET;
    HRESULT hr = d3d_->CreateTexture2D(&d, nullptr, &nv12Tex_);
    if (FAILED(hr)) return false;

    D3D11_TEXTURE2D_DESC s = d;
    s.Usage = D3D11_USAGE_STAGING;
    s.BindFlags = 0;
    s.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = d3d_->CreateTexture2D(&s, nullptr, &nv12Staging_);
    if (FAILED(hr)) {
        nv12Tex_.Reset();
        nv12Staging_.Reset();
        return false;
    }
    return true;
}

bool Recorder::EnsureLatestTextureLocked(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    if (latestTex_ && latestW_ == width && latestH_ == height) return true;
    latestTex_.Reset();
    vpInView_.Reset();
    vpOutView_.Reset();
    vp_.Reset();
    vpEnum_.Reset();
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    const HRESULT hr = d3d_->CreateTexture2D(&td, nullptr, &latestTex_);
    if (FAILED(hr)) {
        latestTex_.Reset();
        return false;
    }
    latestW_ = width;
    latestH_ = height;
    return true;
}

bool Recorder::EnsureNv12PipelineLocked(int srcW, int srcH) {
    if (!videoDevice_ || !videoContext_ || !nv12Tex_ || !nv12Staging_ || !latestTex_) return false;
    if (vp_ && vpEnum_ && vpInView_ && vpOutView_ && vpInW_ == srcW && vpInH_ == srcH) return true;

    vp_.Reset();
    vpInView_.Reset();
    vpOutView_.Reset();
    vpEnum_.Reset();

    D3D11_VIDEO_PROCESSOR_CONTENT_DESC cd{};
    cd.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    cd.InputFrameRate.Numerator = 1;
    cd.InputFrameRate.Denominator = 1;
    cd.InputWidth = static_cast<UINT>(srcW);
    cd.InputHeight = static_cast<UINT>(srcH);
    cd.OutputFrameRate.Numerator = 1;
    cd.OutputFrameRate.Denominator = 1;
    cd.OutputWidth = static_cast<UINT>(outW_);
    cd.OutputHeight = static_cast<UINT>(outH_);
    cd.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;

    HRESULT hr = videoDevice_->CreateVideoProcessorEnumerator(&cd, &vpEnum_);
    if (FAILED(hr)) return false;
    hr = videoDevice_->CreateVideoProcessor(vpEnum_.Get(), 0, &vp_);
    if (FAILED(hr)) { vpEnum_.Reset(); return false; }

    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd{};
    ivd.FourCC = 0;
    ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    ivd.Texture2D.MipSlice = 0;
    ivd.Texture2D.ArraySlice = 0;
    hr = videoDevice_->CreateVideoProcessorInputView(latestTex_.Get(), vpEnum_.Get(), &ivd, &vpInView_);
    if (FAILED(hr)) { vp_.Reset(); vpEnum_.Reset(); return false; }

    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd{};
    ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    ovd.Texture2D.MipSlice = 0;
    hr = videoDevice_->CreateVideoProcessorOutputView(nv12Tex_.Get(), vpEnum_.Get(), &ovd, &vpOutView_);
    if (FAILED(hr)) {
        vp_.Reset();
        vpEnum_.Reset();
        vpInView_.Reset();
        return false;
    }
    // RGB (full range) -> BT.709 limited-range NV12. This conversion happens on the GPU and is
    // what removes the expensive CPU colour conversion from the capture pipeline.
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE inSpace{};
    inSpace.RGB_Range = 0;       // full 0-255
    inSpace.YCbCr_Matrix = 1;    // BT.709
    inSpace.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE outSpace{};
    outSpace.RGB_Range = 0;
    outSpace.YCbCr_Matrix = 1;   // BT.709
    outSpace.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
    videoContext_->VideoProcessorSetStreamColorSpace(vp_.Get(), 0, &inSpace);
    videoContext_->VideoProcessorSetOutputColorSpace(vp_.Get(), &outSpace);
    D3D11_VIDEO_COLOR black{};
    black.YCbCr.Y = 16.0f / 255.0f;
    black.YCbCr.Cb = 0.5f;
    black.YCbCr.Cr = 0.5f;
    black.YCbCr.A = 1.0f;
    videoContext_->VideoProcessorSetOutputBackgroundColor(vp_.Get(), TRUE, &black);
    vpInW_ = srcW;
    vpInH_ = srcH;
    return true;
}

bool Recorder::EnsureSourceReadbackLocked(int width, int height) {
    if (srcReadback_ && srcRbW_ == width && srcRbH_ == height) return true;
    srcReadback_.Reset();
    D3D11_TEXTURE2D_DESC d{};
    d.Width = static_cast<UINT>(width);
    d.Height = static_cast<UINT>(height);
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    const HRESULT hr = d3d_->CreateTexture2D(&d, nullptr, &srcReadback_);
    if (FAILED(hr)) {
        Fail(L"创建缩放缓冲失败（" + util::FormatHResult(hr) + L"）");
        return false;
    }
    srcRbW_ = width;
    srcRbH_ = height;
    return true;
}

bool Recorder::GrabLatestToBuffer(uint64_t& seqOut) {
    std::lock_guard<std::mutex> lk(gpuMutex_);
    if (closing_.load(std::memory_order_acquire)) return false;
    if (!latestTex_) return false;

    D3D11_TEXTURE2D_DESC sd{};
    latestTex_->GetDesc(&sd);
    const int sw = static_cast<int>(sd.Width);
    const int sh = static_cast<int>(sd.Height);
    seqOut = gpuSeq_;

    // Preferred path: GPU colour conversion + scaling to NV12, then a compact 1.5-bpp readback.
    if (videoDevice_ && videoContext_ && EnsureNv12PipelineLocked(sw, sh)) {
        RECT srcRect{0, 0, sw, sh};
        const double scale = std::min(static_cast<double>(outW_) / sw, static_cast<double>(outH_) / sh);
        const LONG dw = std::max<LONG>(1, static_cast<LONG>(std::llround(sw * scale)));
        const LONG dh = std::max<LONG>(1, static_cast<LONG>(std::llround(sh * scale)));
        const LONG dx = (outW_ - dw) / 2;
        const LONG dy = (outH_ - dh) / 2;
        RECT dstRect{dx, dy, dx + dw, dy + dh};
        RECT outRect{0, 0, outW_, outH_};
        videoContext_->VideoProcessorSetOutputTargetRect(vp_.Get(), TRUE, &outRect);
        videoContext_->VideoProcessorSetStreamSourceRect(vp_.Get(), 0, TRUE, &srcRect);
        videoContext_->VideoProcessorSetStreamDestRect(vp_.Get(), 0, TRUE, &dstRect);
        videoContext_->VideoProcessorSetStreamAlpha(vp_.Get(), 0, TRUE, 1.0f);
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = vpInView_.Get();
        const HRESULT hr = videoContext_->VideoProcessorBlt(vp_.Get(), vpOutView_.Get(), 0, 1, &stream);
        if (SUCCEEDED(hr)) {
            ctx_->CopyResource(nv12Staging_.Get(), nv12Tex_.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT mapHr = ctx_->Map(nv12Staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
            if (FAILED(mapHr)) {
                Fail(L"读取画面缓冲失败（" + util::FormatHResult(mapHr) + L"）");
                return false;
            }
            BYTE* dst = frameBytes_.data();
            const BYTE* src = static_cast<const BYTE*>(mapped.pData);
            const size_t ySize = static_cast<size_t>(outW_) * outH_;
            for (int y = 0; y < outH_; ++y) {
                std::memcpy(dst + static_cast<size_t>(y) * outW_, src + static_cast<size_t>(y) * mapped.RowPitch,
                            static_cast<size_t>(outW_));
            }
            // For a mappable NV12 texture the interleaved UV plane begins after RowPitch * height.
            const BYTE* uvSrc = src + static_cast<size_t>(mapped.RowPitch) * outH_;
            for (int y = 0; y < outH_ / 2; ++y) {
                std::memcpy(dst + ySize + static_cast<size_t>(y) * outW_,
                            uvSrc + static_cast<size_t>(y) * mapped.RowPitch, static_cast<size_t>(outW_));
            }
            ctx_->Unmap(nv12Staging_.Get(), 0);
            return true;
        }
        // Fall through to the CPU converter if the video processor rejected this frame.
    }

    // CPU fallback: BGRA staging readback, bilinear resize/letterbox, then BT.709 NV12 conversion.
    if (!EnsureSourceReadbackLocked(sw, sh)) return false;
    ctx_->CopyResource(srcReadback_.Get(), latestTex_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    const HRESULT hr = ctx_->Map(srcReadback_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        Fail(L"读取缩放画面失败（" + util::FormatHResult(hr) + L"）");
        return false;
    }
    scratchFrame_.resize(static_cast<size_t>(outW_) * outH_ * 4);
    ResizeBgraBilinear(static_cast<const BYTE*>(mapped.pData), static_cast<int>(mapped.RowPitch),
                       sw, sh, scratchFrame_.data(), outW_, outH_);
    ctx_->Unmap(srcReadback_.Get(), 0);
    ConvertBgraToNv12(scratchFrame_.data(), outW_, outH_, frameBytes_.data());
    return true;
}

bool Recorder::CreateSampleFromMemory(const BYTE* data, DWORD bytes, LONGLONG timestamp, LONGLONG duration,
                                      ComPtr<IMFSample>& sample) {
    ComPtr<IMFMediaBuffer> buffer;
    HRESULT hr = MFCreateMemoryBuffer(bytes, &buffer);
    if (FAILED(hr)) return false;
    BYTE* dst = nullptr;
    hr = buffer->Lock(&dst, nullptr, nullptr);
    if (FAILED(hr)) return false;
    std::memcpy(dst, data, bytes);
    buffer->Unlock();
    buffer->SetCurrentLength(bytes);
    hr = MFCreateSample(&sample);
    if (FAILED(hr)) return false;
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(timestamp);
    sample->SetSampleDuration(duration);
    return true;
}

bool Recorder::WriteVideoSample(uint64_t frameIndex, LONGLONG timestamp, LONGLONG duration) {
    if (frameIndex == 0) {
        util::DebugLog(L"WriteVideoSample frame 0 enter, bytes=" + std::to_wstring(Nv12Size(outW_, outH_)) +
                       L" stop=" + std::to_wstring(stopRequested_.load() ? 1 : 0));
    }
    const DWORD bytes = static_cast<DWORD>(Nv12Size(outW_, outH_));
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer))) {
        Fail(L"创建视频帧缓冲失败");
        return false;
    }
    BYTE* dst = nullptr;
    if (FAILED(buffer->Lock(&dst, nullptr, nullptr))) {
        Fail(L"锁定视频帧缓冲失败");
        return false;
    }
    {
        std::lock_guard<std::mutex> lk(publishMutex_);
        std::memcpy(dst, publishedFrame_.data(), bytes);
    }
    buffer->Unlock();
    buffer->SetCurrentLength(bytes);
    ComPtr<IMFSample> sample;
    if (FAILED(MFCreateSample(&sample))) { Fail(L"创建视频采样失败"); return false; }
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(timestamp);
    sample->SetSampleDuration(duration);
    if (!EnqueueSample(videoStream_, std::move(sample))) return false;
    framesWritten_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void Recorder::OnFrameArrived(winrt::Direct3D11CaptureFramePool const& sender,
                              winrt::Windows::Foundation::IInspectable const&) {
    if (closing_.load(std::memory_order_acquire)) return;
    CallbackGuard guard(activeCallbacks_);
    try {
        auto frame = sender.TryGetNextFrame();
        if (!frame) return;
        auto surface = frame.Surface();
        winrt::com_ptr<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
        winrt::check_hresult(winrt::get_unknown(surface)->QueryInterface(
            winrt::guid_of<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>(),
            access.put_void()));
        winrt::com_ptr<ID3D11Texture2D> tex;
        winrt::check_hresult(access->GetInterface(winrt::guid_of<ID3D11Texture2D>(), tex.put_void()));

        D3D11_TEXTURE2D_DESC desc{};
        tex->GetDesc(&desc);
        const int fw = static_cast<int>(desc.Width);
        const int fh = static_cast<int>(desc.Height);
        if (fw > 0 && fh > 0) {
            bool copied = false;
            uint64_t seqCopy = 0;
            {
                std::lock_guard<std::mutex> lk(gpuMutex_);
                if (closing_.load(std::memory_order_acquire)) return;
                if (!EnsureLatestTextureLocked(fw, fh)) {
                    Fail(L"创建采集纹理失败");
                    return;
                }
                ctx_->CopyResource(latestTex_.Get(), tex.get());
                ++gpuSeq_;
                seqCopy = gpuSeq_;
                copied = true;
            }
            if (copied) {
                latestSeq_.store(seqCopy, std::memory_order_release);
                if (!firstFrameSignaled_) {
                    firstFrameSignaled_ = true;
                    SetEvent(firstFrameEvent_);
                }
            }
        }

        const auto cs = frame.ContentSize();
        if (cs.Width > 0 && cs.Height > 0 && (cs.Width != poolW_ || cs.Height != poolH_)) {
            try {
                sender.Recreate(winrtDevice_, winrt::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, cs);
                poolW_ = cs.Width;
                poolH_ = cs.Height;
            } catch (winrt::hresult_error const& e) {
                RequestAutoStop(L"调整采集尺寸失败：" + std::wstring(e.message()), true);
            }
        }
        frame.Close();
    } catch (winrt::hresult_error const& e) {
        if (!closing_.load(std::memory_order_acquire)) {
            RequestAutoStop(L"画面捕获中断：" + std::wstring(e.message()), true);
        }
    } catch (...) {
        if (!closing_.load(std::memory_order_acquire)) {
            RequestAutoStop(L"画面捕获发生未知错误", true);
        }
    }
}

void Recorder::OnItemClosed(winrt::GraphicsCaptureItem const&, winrt::Windows::Foundation::IInspectable const&) {
    if (!closing_.load(std::memory_order_acquire)) {
        RequestAutoStop(L"录制目标已关闭", false);
    }
}

void Recorder::OnAudioData(const BYTE* data, UINT frames) {
    if (!data || frames == 0) return;
    if (closing_.load(std::memory_order_acquire) || stopRequested_.load(std::memory_order_acquire)) return;
    if (!hasAudioStream_) return;
    const DWORD bytes = frames * kAudioBytesPerFrame;
    const LONGLONG timestamp = static_cast<LONGLONG>((static_cast<unsigned long long>(audioFrames_) * 10000000ull) / kAudioRate);
    const LONGLONG duration = static_cast<LONGLONG>((static_cast<unsigned long long>(frames) * 10000000ull) / kAudioRate);
    ComPtr<IMFSample> sample;
    if (!CreateSampleFromMemory(data, bytes, timestamp, duration, sample)) {
        Fail(L"创建音频采样失败");
        return;
    }
    if (!EnqueueSample(audioStream_, std::move(sample))) return;
    audioFrames_ += frames;
}

bool Recorder::AcquireDxgiOutput(std::wstring& error, bool updateSourceSize) {
    dxgiDup_.Reset();
    if (!d3d_) {
        error = L"Direct3D 设备不可用";
        return false;
    }
    RECT target{};
    if (opt_.isWindow) {
        if (!GetWindowFrameRect(opt_.hwnd, target)) {
            error = L"目标窗口已关闭";
            return false;
        }
    } else {
        if (!opt_.hmon) {
            error = L"未选择显示器";
            return false;
        }
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(opt_.hmon, &mi)) {
            error = L"无法获取显示器信息";
            return false;
        }
        target = mi.rcMonitor;
    }
    if (RectArea(target) <= 0) {
        error = L"录制目标的尺寸无效";
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    HRESULT hr = d3d_.As(&dxgiDevice);
    if (FAILED(hr)) {
        error = L"无法获取 DXGI 设备（" + util::FormatHResult(hr) + L"）";
        return false;
    }
    ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(&adapter);
    if (FAILED(hr) || !adapter) {
        error = L"无法获取 DXGI 显示适配器";
        return false;
    }

    ComPtr<IDXGIOutput> chosen;
    RECT chosenRect{};
    long long bestScore = -1;
    const POINT center{target.left + (target.right - target.left) / 2, target.top + (target.bottom - target.top) / 2};
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIOutput> output;
        hr = adapter->EnumOutputs(i, &output);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr) || !output) continue;
        DXGI_OUTPUT_DESC od{};
        if (FAILED(output->GetDesc(&od))) continue;
        const RECT r = od.DesktopCoordinates;
        if (RectArea(r) <= 0) continue;
        const bool containsCenter = center.x >= r.left && center.x < r.right && center.y >= r.top && center.y < r.bottom;
        const long long score = RectIntersectArea(target, r) + (containsCenter ? (1LL << 50) : 0);
        if (score > bestScore) {
            bestScore = score;
            chosen = output;
            chosenRect = r;
        }
    }
    if (!chosen) {
        error = L"当前显示适配器没有可用的桌面输出";
        return false;
    }
    ComPtr<IDXGIOutput1> output1;
    hr = chosen.As(&output1);
    if (FAILED(hr) || !output1) {
        error = L"DXGI 输出不支持桌面复制（" + util::FormatHResult(hr) + L"）";
        return false;
    }
    hr = output1->DuplicateOutput(d3d_.Get(), &dxgiDup_);
    if (FAILED(hr) || !dxgiDup_) {
        error = L"DXGI 桌面复制不可用（" + util::FormatHResult(hr) + L"）";
        return false;
    }
    dxgiOutputRect_ = chosenRect;
    if (updateSourceSize) {
        if (opt_.isWindow) {
            srcW_ = static_cast<int>(target.right - target.left);
            srcH_ = static_cast<int>(target.bottom - target.top);
        } else {
            srcW_ = static_cast<int>(chosenRect.right - chosenRect.left);
            srcH_ = static_cast<int>(chosenRect.bottom - chosenRect.top);
        }
        if (srcW_ < 2 || srcH_ < 2) {
            dxgiDup_.Reset();
            error = L"桌面输出的尺寸无效";
            return false;
        }
    }
    error.clear();
    return true;
}

bool Recorder::InitDxgiFallback(std::wstring& error) {
    fallbackWindow_ = opt_.isWindow;
    return AcquireDxgiOutput(error, true);
}

bool Recorder::InitGdiFallback(std::wstring& error) {
    fallbackWindow_ = opt_.isWindow;
    RECT target{};
    if (opt_.isWindow) {
        if (!GetWindowFrameRect(opt_.hwnd, target)) {
            error = L"目标窗口已关闭";
            return false;
        }
    } else {
        if (!opt_.hmon) {
            error = L"未选择显示器";
            return false;
        }
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(opt_.hmon, &mi)) {
            error = L"无法获取显示器信息";
            return false;
        }
        target = mi.rcMonitor;
    }
    gdiDisplayRect_ = target;
    srcW_ = static_cast<int>(target.right - target.left);
    srcH_ = static_cast<int>(target.bottom - target.top);
    if (srcW_ < 2 || srcH_ < 2) {
        error = L"录制目标的尺寸无效";
        return false;
    }
    error.clear();
    return true;
}

void Recorder::DxgiProc() {
    util::DebugLog(L"DxgiProc enter");
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int loopCount = 0;
    while (!stopRequested_.load(std::memory_order_acquire) && !closing_.load(std::memory_order_acquire)) {
        if ((loopCount++ % 120) == 0) {
            util::DebugLog(L"DxgiProc loop iter=" + std::to_wstring(loopCount) + L" dup=" + std::to_wstring(dxgiDup_ ? 1 : 0));
        }
        if (!dxgiDup_) {
            std::wstring err;
            if (!AcquireDxgiOutput(err, false)) {
                Fail(L"桌面捕获连接中断：" + err);
                break;
            }
        }
        DXGI_OUTDUPL_FRAME_INFO frameInfo{};
        ComPtr<IDXGIResource> resource;
        if (stopRequested_.load(std::memory_order_acquire) || closing_.load(std::memory_order_acquire)) {
            util::DebugLog(L"DxgiProc stopping before Acquire");
        }
        HRESULT hr = dxgiDup_->AcquireNextFrame(0, &frameInfo, &resource);
        if (stopRequested_.load(std::memory_order_acquire) || closing_.load(std::memory_order_acquire)) {
            util::DebugLog(L"DxgiProc Acquire returned hr=" + util::FormatHResult(hr));
        }
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            Sleep(4);
            continue;
        }
        if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL) {
            util::DebugLog(L"DXGI access lost, reacquiring");
            dxgiDup_.Reset();
            Sleep(40);
            continue;
        }
        if (FAILED(hr)) {
            Fail(L"DXGI 桌面捕获失败（" + util::FormatHResult(hr) + L"）");
            break;
        }

        ComPtr<ID3D11Texture2D> desktop;
        if (resource) resource.As(&desktop);
        bool ok = true;
        bool published = false;
        RECT windowRect{};
        const bool cropMode = fallbackWindow_;
        if (cropMode) {
            if (!IsWindowVisible(opt_.hwnd) || !GetWindowFrameRect(opt_.hwnd, windowRect)) {
                dxgiDup_->ReleaseFrame();
                RequestAutoStop(L"录制目标已关闭", false);
                break;
            }
        }
        if (desktop) {
            D3D11_TEXTURE2D_DESC dd{};
            desktop->GetDesc(&dd);
            {
                std::lock_guard<std::mutex> lk(gpuMutex_);
                if (closing_.load(std::memory_order_acquire)) ok = false;
                if (ok && cropMode) {
                    const int destW = srcW_;
                    const int destH = srcH_;
                    if (!EnsureLatestTextureLocked(destW, destH)) {
                        ok = false;
                    } else {
                        const RECT rel{windowRect.left - dxgiOutputRect_.left, windowRect.top - dxgiOutputRect_.top,
                                       windowRect.right - dxgiOutputRect_.left, windowRect.bottom - dxgiOutputRect_.top};
                        RECT src{std::max<LONG>(rel.left, 0), std::max<LONG>(rel.top, 0),
                                 std::min<LONG>(rel.right, static_cast<LONG>(dd.Width)),
                                 std::min<LONG>(rel.bottom, static_cast<LONG>(dd.Height))};
                        const LONG dx = rel.left < 0 ? -rel.left : 0;
                        const LONG dy = rel.top < 0 ? -rel.top : 0;
                        if (dx + (src.right - src.left) > destW) src.right = src.left + std::max<LONG>(0, destW - dx);
                        if (dy + (src.bottom - src.top) > destH) src.bottom = src.top + std::max<LONG>(0, destH - dy);
                        if (src.right > src.left && src.bottom > src.top) {
                            const D3D11_BOX box{static_cast<UINT>(src.left), static_cast<UINT>(src.top), 0,
                                                static_cast<UINT>(src.right), static_cast<UINT>(src.bottom), 1};
                            ctx_->CopySubresourceRegion(latestTex_.Get(), 0, static_cast<UINT>(dx), static_cast<UINT>(dy),
                                                        0, desktop.Get(), 0, &box);
                        }
                        ++gpuSeq_;
                        latestSeq_.store(gpuSeq_, std::memory_order_release);
                        published = true;
                    }
                } else if (ok) {
                    const int destW = static_cast<int>(dd.Width);
                    const int destH = static_cast<int>(dd.Height);
                    if (!EnsureLatestTextureLocked(destW, destH)) {
                        ok = false;
                    } else {
                        ctx_->CopyResource(latestTex_.Get(), desktop.Get());
                        ++gpuSeq_;
                        latestSeq_.store(gpuSeq_, std::memory_order_release);
                        published = true;
                    }
                }
            }
        }
        if (stopRequested_.load(std::memory_order_acquire) || closing_.load(std::memory_order_acquire)) {
            util::DebugLog(L"DxgiProc before ReleaseFrame");
        }
        dxgiDup_->ReleaseFrame();
        if (stopRequested_.load(std::memory_order_acquire) || closing_.load(std::memory_order_acquire)) {
            util::DebugLog(L"DxgiProc after ReleaseFrame");
        }
        if (!ok) {
            if (closing_.load(std::memory_order_acquire)) break;
            Fail(L"创建 DXGI 采集纹理失败");
            break;
        }
        if (published && !firstFrameSignaled_) {
            firstFrameSignaled_ = true;
            SetEvent(firstFrameEvent_);
            util::DebugLog(L"DxgiProc first frame " + std::to_wstring(latestW_) + L"x" + std::to_wstring(latestH_));
        }
    }
    util::DebugLog(L"DxgiProc exit stop=" + std::to_wstring(stopRequested_.load() ? 1 : 0) +
                   L" closing=" + std::to_wstring(closing_.load() ? 1 : 0));
    if (SUCCEEDED(coHr)) CoUninitialize();
}

void Recorder::GdiProc() {
    util::DebugLog(L"GdiProc enter");
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HDC screen = GetDC(nullptr);
    if (!screen) {
        Fail(L"无法访问桌面画面");
        if (SUCCEEDED(coHr)) CoUninitialize();
        return;
    }
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = srcW_;
    bmi.bmiHeader.biHeight = -srcH_;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = nullptr;
    if (mem && bitmap && bits) old = SelectObject(mem, bitmap);
    if (!mem || !bitmap || !bits || !old) {
        if (old && mem) SelectObject(mem, old);
        if (bitmap) DeleteObject(bitmap);
        if (mem) DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        Fail(L"无法创建 GDI 采集缓冲");
        if (SUCCEEDED(coHr)) CoUninitialize();
        return;
    }

    const int targetFps = std::clamp(opt_.fps, 30, 240);
    const int interval = std::clamp(1000 / targetFps, 4, 16);
    int failures = 0;
    while (!stopRequested_.load(std::memory_order_acquire) && !closing_.load(std::memory_order_acquire)) {
        RECT sourceRect = gdiDisplayRect_;
        if (fallbackWindow_) {
            RECT wr{};
            if (!IsWindowVisible(opt_.hwnd) || !GetWindowFrameRect(opt_.hwnd, wr)) {
                RequestAutoStop(L"录制目标已关闭", false);
                break;
            }
            sourceRect = wr;
        }
        const BOOL copied = BitBlt(mem, 0, 0, srcW_, srcH_, screen, sourceRect.left, sourceRect.top, SRCCOPY);
        if (copied) {
            failures = 0;
            bool texOk = false;
            {
                std::lock_guard<std::mutex> lk(gpuMutex_);
                if (closing_.load(std::memory_order_acquire)) break;
                texOk = EnsureLatestTextureLocked(srcW_, srcH_);
                if (texOk) {
                    ctx_->UpdateSubresource(latestTex_.Get(), 0, nullptr, bits, static_cast<UINT>(srcW_ * 4), 0);
                    ++gpuSeq_;
                    latestSeq_.store(gpuSeq_, std::memory_order_release);
                }
            }
            if (!texOk) {
                Fail(L"创建 GDI 采集纹理失败");
                break;
            }
            if (!firstFrameSignaled_) {
                firstFrameSignaled_ = true;
                SetEvent(firstFrameEvent_);
            }
        } else if (++failures >= 20) {
            Fail(L"GDI 屏幕捕获失败");
            break;
        }
        for (int slept = 0; slept < interval && !stopRequested_.load(std::memory_order_acquire) &&
                            !closing_.load(std::memory_order_acquire); slept += 2) {
            Sleep(static_cast<DWORD>(std::min(2, interval - slept)));
        }
    }
    SelectObject(mem, old);
    DeleteObject(bitmap);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    util::DebugLog(L"GdiProc exit");
    if (SUCCEEDED(coHr)) CoUninitialize();
}

bool Recorder::EnqueueSample(DWORD stream, ComPtr<IMFSample> sample) {
    std::unique_lock<std::mutex> lk(queueMutex_);
    queueSpaceCv_.wait(lk, [&]() {
        return encodeQueue_.size() < 96 || finalizeRequested_ || writeFailed_ ||
               stopRequested_.load(std::memory_order_acquire);
    });
    if (finalizeRequested_ || writeFailed_ || stopRequested_.load(std::memory_order_acquire)) return false;
    encodeQueue_.push_back(EncodeTask{stream, std::move(sample)});
    queueCv_.notify_one();
    return true;
}

void Recorder::WriterProc() {
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::wstring err;
    const bool ok = CreateWriter(err);
    {
        std::lock_guard<std::mutex> lk(queueMutex_);
        writerInitOk_ = ok;
        writerError_ = err;
    }
    SetEvent(writerReadyEvent_);
    if (!ok) {
        if (SUCCEEDED(coHr)) CoUninitialize();
        return;
    }

    for (;;) {
        EncodeTask task;
        bool skip = false;
        {
            std::unique_lock<std::mutex> lk(queueMutex_);
            queueCv_.wait(lk, [&]() { return !encodeQueue_.empty() || finalizeRequested_; });
            if (encodeQueue_.empty() && finalizeRequested_) break;
            task = std::move(encodeQueue_.front());
            encodeQueue_.pop_front();
            skip = writeFailed_;
            queueSpaceCv_.notify_all();
        }
        if (skip) continue;
        const uint64_t start = GetTickCount64();
        const HRESULT hr = writer_->WriteSample(task.stream, task.sample.Get());
        const uint64_t elapsed = GetTickCount64() - start;
        if (elapsed > 100) {
            util::DebugLog(L"WriterProc slow WriteSample stream=" + std::to_wstring(task.stream) + L" took=" +
                           std::to_wstring(elapsed) + L"ms hr=" + util::FormatHResult(hr));
        }
        if (FAILED(hr)) {
            {
                std::lock_guard<std::mutex> lk(queueMutex_);
                writeFailed_ = true;
            }
            queueSpaceCv_.notify_all();
            Fail(L"写入编码采样失败（" + util::FormatHResult(hr) + L"）");
        }
    }
    finalizeHr_ = writer_ ? writer_->Finalize() : E_FAIL;
    writer_.Reset();
    util::DebugLog(L"WriterProc finalize hr=" + util::FormatHResult(finalizeHr_));
    if (SUCCEEDED(coHr)) CoUninitialize();
}

void Recorder::StopWriterThread() {
    {
        std::lock_guard<std::mutex> lk(queueMutex_);
        finalizeRequested_ = true;
    }
    queueCv_.notify_all();
    queueSpaceCv_.notify_all();
    if (writerThread_.joinable()) writerThread_.join();
}

bool Recorder::CreateWriter(std::wstring& error) {
    auto fail = [&](const wchar_t* what, HRESULT hr) -> bool {
        error = std::wstring(what) + L"（" + util::FormatHResult(hr) + L"）";
        return false;
    };

    util::EnsureDirectory(util::ParentPath(opt_.outputPath));
    DeleteFileW(opt_.outputPath.c_str());

    ComPtr<IMFAttributes> attrs;
    HRESULT hr = MFCreateAttributes(&attrs, 2);
    if (FAILED(hr)) return fail(L"创建编码器配置失败", hr);
    attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    hr = MFCreateSinkWriterFromURL(opt_.outputPath.c_str(), nullptr, attrs.Get(), &writer_);
    if (FAILED(hr)) return fail(L"无法创建 MP4 文件（请检查录制文件夹是否可写）", hr);

    // --- Video output type: H.264 High Profile ---
    ComPtr<IMFMediaType> outVideo;
    hr = MFCreateMediaType(&outVideo);
    if (FAILED(hr)) return fail(L"创建视频输出类型失败", hr);
    outVideo->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    outVideo->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    outVideo->SetUINT32(MF_MT_AVG_BITRATE, bitrate_);
    outVideo->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    outVideo->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    outVideo->SetUINT32(MF_MT_MPEG2_LEVEL, PickH264Level(outW_, outH_, opt_.fps));
    MFSetAttributeSize(outVideo.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(outW_), static_cast<UINT32>(outH_));
    MFSetAttributeRatio(outVideo.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(opt_.fps), 1);
    MFSetAttributeRatio(outVideo.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = writer_->AddStream(outVideo.Get(), &videoStream_);
    if (FAILED(hr)) return fail(L"无法添加 H.264 视频流", hr);

    // --- Video input type: NV12 (already converted and scaled on the GPU) ---
    ComPtr<IMFMediaType> inVideo;
    hr = MFCreateMediaType(&inVideo);
    if (FAILED(hr)) return fail(L"创建视频输入类型失败", hr);
    inVideo->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    inVideo->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    inVideo->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(inVideo.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(outW_), static_cast<UINT32>(outH_));
    MFSetAttributeRatio(inVideo.Get(), MF_MT_FRAME_RATE, static_cast<UINT32>(opt_.fps), 1);
    MFSetAttributeRatio(inVideo.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    hr = writer_->SetInputMediaType(videoStream_, inVideo.Get(), nullptr);
    if (FAILED(hr)) return fail(L"初始化 H.264 视频编码输入失败", hr);

    // --- Audio: AAC-LC 48 kHz stereo, 256 kbps ---
    if (hasAudioStream_) {
        ComPtr<IMFMediaType> outAudio;
        hr = MFCreateMediaType(&outAudio);
        if (FAILED(hr)) return fail(L"创建音频输出类型失败", hr);
        outAudio->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        outAudio->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        outAudio->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
        outAudio->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        outAudio->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 32000);  // 256 kbps
        outAudio->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        outAudio->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 2);
        outAudio->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);
        outAudio->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
        hr = writer_->AddStream(outAudio.Get(), &audioStream_);
        if (FAILED(hr)) return fail(L"无法添加 AAC 音频流", hr);
        ComPtr<IMFMediaType> inAudio;
        hr = MFCreateMediaType(&inAudio);
        if (FAILED(hr)) return fail(L"创建音频输入类型失败", hr);
        inAudio->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        inAudio->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        inAudio->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
        inAudio->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        inAudio->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        inAudio->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        inAudio->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioRate * 4);
        hr = writer_->SetInputMediaType(audioStream_, inAudio.Get(), nullptr);
        if (FAILED(hr)) return fail(L"初始化 AAC 音频编码输入失败", hr);
    }

    hr = writer_->BeginWriting();
    if (FAILED(hr)) return fail(L"启动视频编码器失败", hr);

    return true;
}

bool Recorder::Start(const RecordOptions& opt, std::wstring& error) {
    util::DebugLog(L"Recorder::Start enter, path=" + opt.outputPath);
    if (active_.load(std::memory_order_acquire)) {
        error = L"录制已在进行中";
        return false;
    }
    if (pacerThread_.joinable() || readbackThread_.joinable() || fallbackThread_.joinable() || writer_ || session_ ||
        audio_ || dxgiDup_) {
        Stop();
    }
    opt_ = opt;
    outW_ = outH_ = 0;
    srcW_ = srcH_ = 0;
    backend_ = Backend::None;
    backendName_.clear();
    fallbackWindow_ = false;
    dxgiDup_.Reset();
    dxgiOutputRect_ = RECT{};
    gdiDisplayRect_ = RECT{};
    bitrate_ = 0;
    audioNote_.clear();
    {
        std::lock_guard<std::mutex> lk(reasonMutex_);
        finalError_.clear();
        autoStopReason_.clear();
    }
    lastPath_ = opt.outputPath;
    lastFileSize_ = 0;
    lastDuration_ = 0.0;
    stopRequested_.store(false, std::memory_order_release);
    closing_.store(false, std::memory_order_release);
    framesWritten_.store(0, std::memory_order_release);
    duplicateFrames_.store(0, std::memory_order_release);
    latestSeq_.store(0, std::memory_order_release);
    publishedSeq_.store(0, std::memory_order_release);
    gpuSeq_ = 0;
    processedSeq_ = 0;
    audioFrames_ = 0;
    latestW_ = latestH_ = 0;
    srcRbW_ = srcRbH_ = 0;
    vpInW_ = vpInH_ = 0;
    hasAudioStream_ = false;
    videoStream_ = 0;
    audioStream_ = 0;
    {
        std::lock_guard<std::mutex> lk(queueMutex_);
        encodeQueue_.clear();
        finalizeRequested_ = false;
        writeFailed_ = false;
        writerInitOk_ = false;
        writerError_.clear();
        finalizeHr_ = S_OK;
    }
    activeCallbacks_.store(0);
    firstFrameSignaled_ = false;
    encoderName_.clear();

    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    qpcFreq_ = freq.QuadPart;
    startQpc_.store(0, std::memory_order_release);
    firstFrameEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!firstFrameEvent_) {
        error = L"无法创建采集同步事件";
        return false;
    }
    writerReadyEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!writerReadyEvent_) {
        CloseHandle(firstFrameEvent_);
        firstFrameEvent_ = nullptr;
        error = L"无法创建编码器同步事件";
        return false;
    }
    timeBeginPeriod(1);
    timePeriodActive_ = true;

    auto fail = [&](const std::wstring& message) -> bool {
        error = message;
        {
            std::lock_guard<std::mutex> lk(reasonMutex_);
            if (finalError_.empty()) finalError_ = message;
        }
        CleanupPartialStart();
        return false;
    };

    try {
        std::wstring derr;
        if (!CreateD3DDevice(derr)) return fail(derr);
        util::DebugLog(L"D3D device created");

        // 1) Preferred backend: Windows Graphics Capture (GPU texture capture, event driven).
        std::wstring wgcError;
        if (IsCaptureSupported()) {
            try {
                winrt::com_ptr<IGraphicsCaptureItemInterop> interop;
                winrt::hstring captureItemClass(L"Windows.Graphics.Capture.GraphicsCaptureItem");
                winrt::check_hresult(RoGetActivationFactory(
                    reinterpret_cast<HSTRING>(winrt::get_abi(captureItemClass)),
                    winrt::guid_of<IGraphicsCaptureItemInterop>(), interop.put_void()));
                if (opt_.isWindow) {
                    if (!IsWindow(opt_.hwnd) || !IsWindowVisible(opt_.hwnd)) {
                        return fail(L"所选窗口已关闭或不可见，请刷新列表后重试");
                    }
                    winrt::check_hresult(interop->CreateForWindow(
                        opt_.hwnd, winrt::guid_of<winrt::GraphicsCaptureItem>(), winrt::put_abi(item_)));
                } else {
                    if (!opt_.hmon) return fail(L"未选择要录制的显示器");
                    winrt::check_hresult(interop->CreateForMonitor(
                        opt_.hmon, winrt::guid_of<winrt::GraphicsCaptureItem>(), winrt::put_abi(item_)));
                }
                if (!item_) throw winrt::hresult_error(E_FAIL);
                const auto srcSize = item_.Size();
                if (srcSize.Width <= 0 || srcSize.Height <= 0) throw winrt::hresult_error(E_INVALIDARG);

                ComPtr<IDXGIDevice> dxgiDevice;
                winrt::check_hresult(d3d_.As(&dxgiDevice));
                winrt::com_ptr<IInspectable> inspectable;
                winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.Get(), inspectable.put()));
                winrtDevice_ = inspectable.as<winrt::IDirect3DDevice>();

                poolW_ = srcSize.Width;
                poolH_ = srcSize.Height;
                framePool_ = winrt::Direct3D11CaptureFramePool::CreateFreeThreaded(
                    winrtDevice_, winrt::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, srcSize);
                frameToken_ = framePool_.FrameArrived({this, &Recorder::OnFrameArrived});
                frameHandlerAttached_ = true;
                closedToken_ = item_.Closed({this, &Recorder::OnItemClosed});
                closedHandlerAttached_ = true;
                session_ = framePool_.CreateCaptureSession(item_);
                try { session_.IsCursorCaptureEnabled(opt_.showCursor); } catch (...) {}
                try { session_.IsBorderRequired(false); } catch (...) {}
                srcW_ = srcSize.Width;
                srcH_ = srcSize.Height;
                backend_ = Backend::Wgc;
                backendName_ = L"Windows Graphics Capture";
            } catch (winrt::hresult_error const& e) {
                wgcError = std::wstring(e.message()) + L"（" + util::FormatHResult(e.code()) + L"）";
                util::DebugLog(L"WGC unavailable: " + wgcError);
                CloseCaptureObjects();
                backend_ = Backend::None;
                backendName_.clear();
            } catch (...) {
                wgcError = L"Windows Graphics Capture 不可用";
                CloseCaptureObjects();
                backend_ = Backend::None;
                backendName_.clear();
            }
        }

        // 2) Compatibility fallbacks: DXGI Desktop Duplication, then GDI BitBlt.
        //    These keep recording working in remote / virtual desktop sessions where WGC denies access.
        if (backend_ == Backend::None) {
            std::wstring ferr;
            if (InitDxgiFallback(ferr)) {
                backend_ = Backend::Dxgi;
                backendName_ = L"DXGI Desktop Duplication";
            } else if (InitGdiFallback(ferr)) {
                backend_ = Backend::Gdi;
                backendName_ = L"GDI BitBlt";
            } else {
                return fail(L"无法启动画面捕获：" + ferr);
            }
        }
        util::DebugLog(L"capture backend=" + backendName_ + L" src=" + std::to_wstring(srcW_) + L"x" + std::to_wstring(srcH_));
        if (srcW_ <= 0 || srcH_ <= 0) return fail(L"录制目标的画面尺寸无效");

        const auto outputSize = ComputeOutputSize(srcW_, srcH_, opt_.resolution);
        outW_ = outputSize.first;
        outH_ = outputSize.second;
        util::DebugLog(L"output=" + std::to_wstring(outW_) + L"x" + std::to_wstring(outH_) + L" bitrate=" + std::to_wstring(bitrate_));
        bitrate_ = ComputeBitrate(outW_, outH_, opt_.fps, opt_.quality);
        frameBytes_.assign(Nv12Size(outW_, outH_), 0);
        publishedFrame_.assign(Nv12Size(outW_, outH_), 0);
        scratchFrame_.clear();
        if (!CreateOutputTextures()) return fail(L"无法创建视频输出缓冲");

        // System sound is optional: if no endpoint exists we continue with video only.
        if (opt_.recordAudio) {
            auto audioProbe = std::make_unique<AudioCapture>();
            std::wstring aerr;
            if (audioProbe->Open(aerr)) {
                audio_ = std::move(audioProbe);
                hasAudioStream_ = true;
            } else {
                std::lock_guard<std::mutex> lk(reasonMutex_);
                audioNote_ = L"系统声音不可用，仅录制画面";
                // Keep the detailed reason available to callers through diagnostics.
                autoStopReason_ = L"";
                (void)aerr;
            }
        }

        // The Sink Writer is owned by one dedicated MTA thread. Producers enqueue samples;
        // this avoids cross-apartment/throttling stalls and keeps WriteSample off hot paths.
        writerThread_ = std::thread(&Recorder::WriterProc, this);
        const bool ready = WaitForSingleObject(writerReadyEvent_, 10000) == WAIT_OBJECT_0;
        bool writerOk = false;
        std::wstring werr;
        {
            std::lock_guard<std::mutex> lk(queueMutex_);
            writerOk = writerInitOk_;
            werr = writerError_;
        }
        if (!ready) return fail(L"初始化视频编码器超时");
        if (!writerOk) return fail(werr.empty() ? L"初始化视频编码器失败" : werr);
        util::DebugLog(L"writer thread ready and BeginWriting done");
        encoderName_ = DetectHardwareEncoder();

        // Start capture, wait briefly for the first frame, then anchor the A/V clock.
        startQpc_.store(QpcNow(), std::memory_order_release);
        if (backend_ == Backend::Wgc) {
            session_.StartCapture();
            WaitForSingleObject(firstFrameEvent_, 180);
        } else {
            if (backend_ == Backend::Dxgi) {
                fallbackThread_ = std::thread(&Recorder::DxgiProc, this);
            } else {
                fallbackThread_ = std::thread(&Recorder::GdiProc, this);
            }
            WaitForSingleObject(firstFrameEvent_, 400);
        }
        util::DebugLog(L"capture started, firstFrame=" + std::to_wstring(firstFrameSignaled_ ? 1 : 0));
        if (stopRequested_.load(std::memory_order_acquire)) {
            const std::wstring why = LastError();
            return fail(why.empty() ? L"画面捕获启动失败" : why);
        }
        // The readback thread decouples GPU sync (CopyResource + staging Map) from the pacing
        // clock. At 240 fps on a 165 Hz display the pacer must duplicate frames on time even
        // while the next captured frame is still being read back.
        readbackThread_ = std::thread(&Recorder::ReadbackProc, this);
        for (int i = 0; i < 300 && publishedSeq_.load(std::memory_order_acquire) == 0 &&
                        !stopRequested_.load(std::memory_order_acquire); ++i) {
            Sleep(1);
        }
        if (stopRequested_.load(std::memory_order_acquire)) {
            const std::wstring why = LastError();
            return fail(why.empty() ? L"读取首帧画面失败" : why);
        }
        const long long t0 = QpcNow();
        startQpc_.store(t0, std::memory_order_release);

        if (audio_) {
            std::wstring aerr;
            if (!audio_->Start([this](const BYTE* data, UINT frames) { OnAudioData(data, frames); }, t0, aerr)) {
                return fail(L"系统声音捕获启动失败：" + aerr);
            }
            util::DebugLog(L"audio capture started");
        }

        pacerThread_ = std::thread(&Recorder::PacerProc, this);
        active_.store(true, std::memory_order_release);
        util::DebugLog(L"Recorder::Start OK");
        error.clear();
        return true;
    } catch (winrt::hresult_error const& e) {
        return fail(L"启动录制失败：" + std::wstring(e.message()) + L"（" + util::FormatHResult(e.code()) + L"）");
    } catch (const std::exception& e) {
        std::wstring msg = L"启动录制失败：";
        const char* what = e.what();
        msg += what ? std::wstring(what, what + std::strlen(what)) : L"未知错误";
        return fail(msg);
    } catch (...) {
        return fail(L"启动录制失败：未知错误");
    }
}

void Recorder::ReadbackProc() {
    util::DebugLog(L"ReadbackProc enter");
    uint64_t lastReadSeq = 0;
    bool firstPublished = false;
    while (!stopRequested_.load(std::memory_order_acquire) && !closing_.load(std::memory_order_acquire)) {
        const uint64_t seq = latestSeq_.load(std::memory_order_acquire);
        if (seq != 0 && seq != lastReadSeq) {
            uint64_t grabbed = lastReadSeq;
            if (GrabLatestToBuffer(grabbed)) {
                lastReadSeq = grabbed;
                {
                    std::lock_guard<std::mutex> lk(publishMutex_);
                    std::swap(frameBytes_, publishedFrame_);
                }
                publishedSeq_.fetch_add(1, std::memory_order_release);
                if (!firstPublished) {
                    firstPublished = true;
                    util::DebugLog(L"ReadbackProc first frame published");
                }
            } else if (stopRequested_.load(std::memory_order_acquire) || closing_.load(std::memory_order_acquire)) {
                break;
            }
        } else {
            Sleep(1);
        }
    }
    util::DebugLog(L"ReadbackProc exit, published=" + std::to_wstring(publishedSeq_.load()));
}

void Recorder::PacerProc() {
    util::DebugLog(L"PacerProc enter");
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);

    const int fps = std::max(1, opt_.fps);
    const long long t0 = startQpc_.load(std::memory_order_acquire);
    const LONGLONG duration = 10000000LL / fps;
    uint64_t frameIndex = 0;

    while (!stopRequested_.load(std::memory_order_acquire)) {
        const LONGLONG dueOffset = static_cast<LONGLONG>((static_cast<long double>(frameIndex) * freq.QuadPart) / fps);
        const long long due = t0 + dueOffset;
        const long long now = QpcNow();
        if (now < due) {
            if (timer) {
                long long wait100 = static_cast<long long>((static_cast<long double>(due - now) * 10000000.0L) / freq.QuadPart);
                if (wait100 < 1) wait100 = 1;
                LARGE_INTEGER li{};
                li.QuadPart = -wait100;
                SetWaitableTimer(timer, &li, 0, nullptr, nullptr, FALSE);
                WaitForSingleObject(timer, INFINITE);
            } else {
                SwitchToThread();
            }
            continue;
        }
        if (stopRequested_.load(std::memory_order_acquire)) break;

        const uint64_t pub = publishedSeq_.load(std::memory_order_acquire);
        const bool fresh = (pub != processedSeq_);
        if (fresh) processedSeq_ = pub;
        const LONGLONG timestamp = static_cast<LONGLONG>((static_cast<unsigned long long>(frameIndex) * 10000000ull) / fps);
        if (!fresh) {
            duplicateFrames_.fetch_add(1, std::memory_order_relaxed);
        }
        if (!WriteVideoSample(frameIndex, timestamp, duration)) break;
        ++frameIndex;
    }

    if (timer) CloseHandle(timer);
    util::DebugLog(L"PacerProc exit, frames=" + std::to_wstring(framesWritten_.load()) + L" dup=" +
                   std::to_wstring(duplicateFrames_.load()) + L" stop=" + std::to_wstring(stopRequested_.load() ? 1 : 0) +
                   L" processing=" + std::to_wstring(processedSeq_) + L" latest=" + std::to_wstring(latestSeq_.load()));
    if (SUCCEEDED(coHr)) CoUninitialize();
}

void Recorder::CloseCaptureObjects() {
    try { if (session_) session_.Close(); } catch (...) {}
    if (framePool_) {
        try { if (frameHandlerAttached_) framePool_.FrameArrived(frameToken_); } catch (...) {}
        try { framePool_.Close(); } catch (...) {}
    }
    if (item_) {
        try { if (closedHandlerAttached_) item_.Closed(closedToken_); } catch (...) {}
    }
    frameHandlerAttached_ = false;
    closedHandlerAttached_ = false;
    session_ = nullptr;
    framePool_ = nullptr;
    item_ = nullptr;
    for (int i = 0; i < 1000 && activeCallbacks_.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(1);
    }
    winrtDevice_ = nullptr;
}

void Recorder::ReleaseGraphics() {
    dxgiDup_.Reset();
    vpInView_.Reset();
    vpOutView_.Reset();
    vp_.Reset();
    vpEnum_.Reset();
    nv12Tex_.Reset();
    nv12Staging_.Reset();
    srcReadback_.Reset();
    latestTex_.Reset();
    videoContext_.Reset();
    videoDevice_.Reset();
    ctx_.Reset();
    d3d_.Reset();
    latestW_ = latestH_ = 0;
    srcRbW_ = srcRbH_ = 0;
    vpInW_ = vpInH_ = 0;
    std::vector<uint8_t>().swap(frameBytes_);
    std::vector<uint8_t>().swap(publishedFrame_);
    std::vector<uint8_t>().swap(scratchFrame_);
}

void Recorder::CleanupPartialStart() {
    util::DebugLog(L"CleanupPartialStart enter");
    closing_.store(true, std::memory_order_release);
    stopRequested_.store(true, std::memory_order_release);
    queueSpaceCv_.notify_all();
    if (pacerThread_.joinable()) pacerThread_.join();
    if (readbackThread_.joinable()) readbackThread_.join();
    if (fallbackThread_.joinable()) fallbackThread_.join();
    if (audio_) {
        audio_->Stop();
        audio_.reset();
    }
    CloseCaptureObjects();
    StopWriterThread();
    writer_.Reset();
    ReleaseGraphics();
    if (firstFrameEvent_) {
        CloseHandle(firstFrameEvent_);
        firstFrameEvent_ = nullptr;
    }
    if (writerReadyEvent_) {
        CloseHandle(writerReadyEvent_);
        writerReadyEvent_ = nullptr;
    }
    if (!lastPath_.empty()) DeleteFileW(lastPath_.c_str());
    if (timePeriodActive_) {
        timeEndPeriod(1);
        timePeriodActive_ = false;
    }
    active_.store(false, std::memory_order_release);
    stopRequested_.store(false, std::memory_order_release);
    closing_.store(false, std::memory_order_release);
    util::DebugLog(L"CleanupPartialStart exit");
}

void Recorder::Stop() {
    util::DebugLog(L"Recorder::Stop enter");
    closing_.store(true, std::memory_order_release);
    stopRequested_.store(true, std::memory_order_release);
    queueSpaceCv_.notify_all();

    if (pacerThread_.joinable()) pacerThread_.join();
    util::DebugLog(L"pacer joined");
    if (readbackThread_.joinable()) readbackThread_.join();
    util::DebugLog(L"readback joined");
    if (fallbackThread_.joinable()) fallbackThread_.join();
    util::DebugLog(L"fallback capture joined");
    if (audio_) {
        audio_->Stop();
        if (audio_->Failed()) {
            std::lock_guard<std::mutex> lk(reasonMutex_);
            audioNote_ = L"系统声音中断（音频设备可能已更改）";
        }
        audio_.reset();
    }
    util::DebugLog(L"audio stopped");
    CloseCaptureObjects();
    util::DebugLog(L"capture objects closed");

    StopWriterThread();
    util::DebugLog(L"writer thread joined, finalizeHr=" + util::FormatHResult(finalizeHr_));
    if (FAILED(finalizeHr_)) {
        std::lock_guard<std::mutex> lk(reasonMutex_);
        if (finalError_.empty()) finalError_ = L"封装 MP4 文件失败（" + util::FormatHResult(finalizeHr_) + L"）";
    }
    writer_.Reset();
    // Keep hasAudioStream_/outW_/outH_ readable through Stats() after Stop for reports.

    if (qpcFreq_ > 0 && startQpc_.load(std::memory_order_acquire) != 0) {
        lastDuration_ = std::max(0.0, static_cast<double>(QpcNow() - startQpc_.load(std::memory_order_acquire)) /
                                           static_cast<double>(qpcFreq_));
    }
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!lastPath_.empty() && GetFileAttributesExW(lastPath_.c_str(), GetFileExInfoStandard, &fad)) {
        lastFileSize_ = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    } else {
        lastFileSize_ = 0;
    }
    active_.store(false, std::memory_order_release);
    ReleaseGraphics();
    if (firstFrameEvent_) {
        CloseHandle(firstFrameEvent_);
        firstFrameEvent_ = nullptr;
    }
    if (writerReadyEvent_) {
        CloseHandle(writerReadyEvent_);
        writerReadyEvent_ = nullptr;
    }
    if (timePeriodActive_) {
        timeEndPeriod(1);
        timePeriodActive_ = false;
    }
    closing_.store(false, std::memory_order_release);
    stopRequested_.store(false, std::memory_order_release);
    util::DebugLog(L"Recorder::Stop exit, size=" + std::to_wstring(lastFileSize_));
}
