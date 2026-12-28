#include "app.h"

#include "audio_capture.h"
#include "recorder.h"
#include "sources.h"
#include "util.h"

#include <gdiplus.h>
#include <mfapi.h>
#include <winrt/Windows.Foundation.h>

#include <shellapi.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {

void EnsureParentConsole() {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
}

void Print(const std::wstring& text) {
    if (stdout) fwprintf(stdout, L"%s\n", text.c_str());
}

std::wstring JsonStr(const std::wstring& s) {
    return L"\"" + util::JsonEscape(s) + L"\"";
}

const wchar_t* JsonBool(bool b) {
    return b ? L"true" : L"false";
}

std::wstring Num(double v, int precision = 3) {
    wchar_t buf[64]{};
    swprintf_s(buf, L"%.*f", precision, v);
    return buf;
}

bool WriteJson(const std::wstring& text, const std::wstring& path) {
    if (path.empty()) {
        Print(text);
        return true;
    }
    const bool ok = util::SaveUtf8File(path, util::WideToUtf8(text + L"\n"));
    if (ok) Print(L"written: " + path);
    else Print(L"failed to write: " + path);
    return ok;
}

int RunDiagnose(const std::vector<std::wstring>& args) {
    const std::wstring outPath = args.size() >= 3 ? args[2] : L"";
    const bool wgc = Recorder::IsCaptureSupported();
    const std::wstring encoder = Recorder::DetectHardwareEncoder();
    const auto displays = EnumerateDisplays();
    const auto windows = EnumerateWindows(nullptr);
    std::wstring audioDevice, audioError;
    const bool audioOk = AudioCapture::Probe(audioDevice, audioError);

    std::wstring json = L"{\n";
    json += L"  \"wgcSupported\": " + std::wstring(JsonBool(wgc)) + L",\n";
    json += L"  \"hardwareEncoder\": " + JsonStr(encoder) + L",\n";
    json += L"  \"audioOk\": " + std::wstring(JsonBool(audioOk)) + L",\n";
    json += L"  \"audioDevice\": " + JsonStr(audioDevice) + L",\n";
    json += L"  \"audioError\": " + JsonStr(audioError) + L",\n";
    json += L"  \"displays\": [\n";
    for (size_t i = 0; i < displays.size(); ++i) {
        const auto& d = displays[i];
        json += L"    {\"title\": " + JsonStr(d.title) + L", \"width\": " + std::to_wstring(d.width) +
                L", \"height\": " + std::to_wstring(d.height) + L", \"refreshHz\": " + std::to_wstring(d.refreshHz) +
                L", \"primary\": " + JsonBool(d.primary) + L"}";
        json += (i + 1 < displays.size()) ? L",\n" : L"\n";
    }
    json += L"  ],\n";
    json += L"  \"windowCount\": " + std::to_wstring(windows.size()) + L"\n";
    json += L"}\n";
    const bool ok = WriteJson(json, outPath);
    return ok ? 0 : 1;
}

int RunSelfTest(const std::vector<std::wstring>& args) {
    if (args.size() < 4) {
        Print(L"usage: ShunluRecorder.exe --selftest OUT.mp4 SECONDS [FPS] [QUALITY] [RES] [AUDIO] [MODE] [WINDOW_TITLE]");
        return 2;
    }
    const std::wstring outPath = args[2];
    const double seconds = std::max(0.5, _wtof(args[3].c_str()));
    const int fps = args.size() > 4 ? _wtoi(args[4].c_str()) : 60;
    const int quality = args.size() > 5 ? _wtoi(args[5].c_str()) : 1;
    const int res = args.size() > 6 ? _wtoi(args[6].c_str()) : 0;
    const bool audio = args.size() > 7 ? _wtoi(args[7].c_str()) != 0 : true;
    const std::wstring mode = args.size() > 8 ? util::Lower(args[8]) : L"display";
    const std::wstring needle = args.size() > 9 ? util::Lower(args[9]) : L"";

    RecordOptions opt;
    opt.fps = fps;
    opt.quality = std::clamp(quality, 0, 2);
    opt.resolution = std::clamp(res, 0, 4);
    opt.recordAudio = audio;
    opt.showCursor = true;
    opt.outputPath = outPath;
    std::wstring targetError;

    if (mode == L"window") {
        opt.isWindow = true;
        HWND chosen = nullptr;
        const auto windows = EnumerateWindows(nullptr);
        if (!needle.empty()) {
            for (const auto& w : windows) {
                if (util::Lower(w.title).find(needle) != std::wstring::npos) {
                    chosen = w.hwnd;
                    break;
                }
            }
        } else {
            const HWND fg = GetForegroundWindow();
            for (const auto& w : windows) {
                if (w.hwnd == fg) {
                    chosen = fg;
                    break;
                }
            }
            if (!chosen && !windows.empty()) chosen = windows.front().hwnd;
        }
        if (!chosen) targetError = L"no matching visible window";
        opt.hwnd = chosen;
    } else {
        const auto displays = EnumerateDisplays();
        if (displays.empty()) targetError = L"no display found";
        else opt.hmon = displays.front().hmon;
    }

    const std::wstring resultPath = outPath + L".result.json";
    auto writeFailure = [&](const std::wstring& error) -> int {
        std::wstring json = L"{\n  \"ok\": false,\n  \"path\": " + JsonStr(outPath) +
                            L",\n  \"error\": " + JsonStr(error) + L"\n}\n";
        WriteJson(json, resultPath);
        return 1;
    };
    if (!targetError.empty()) return writeFailure(targetError);

    util::EnsureDirectory(util::ParentPath(outPath));
    Recorder rec;
    std::wstring startError;
    if (!rec.Start(opt, startError)) return writeFailure(startError);
    const std::wstring backend = rec.CaptureBackendName();

    const auto begin = std::chrono::steady_clock::now();
    while (true) {
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        if (elapsed >= seconds) break;
        if (rec.StopRequested()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    const RecordStats live = rec.Stats();
    const std::wstring autoReason = rec.StopReason();
    rec.Stop();
    const RecordStats finalStats = rec.Stats();
    const std::wstring error = rec.LastError();
    const std::wstring audioNote = rec.AudioNote();
    const uint64_t size = rec.LastFileSize();
    const std::wstring encoder = rec.EncoderName().empty() ? Recorder::DetectHardwareEncoder() : rec.EncoderName();
    const bool ok = error.empty() && size > 0 && util::FileExists(outPath);

    std::wstring json = L"{\n";
    json += L"  \"ok\": " + std::wstring(JsonBool(ok)) + L",\n";
    json += L"  \"path\": " + JsonStr(outPath) + L",\n";
    json += L"  \"sizeBytes\": " + std::to_wstring(size) + L",\n";
    json += L"  \"requestedSeconds\": " + Num(seconds) + L",\n";
    json += L"  \"duration\": " + Num(rec.LastDuration()) + L",\n";
    json += L"  \"elapsedAtStop\": " + Num(live.elapsedSec) + L",\n";
    json += L"  \"frames\": " + std::to_wstring(finalStats.frames) + L",\n";
    json += L"  \"duplicateFrames\": " + std::to_wstring(finalStats.duplicateFrames) + L",\n";
    json += L"  \"fps\": " + std::to_wstring(opt.fps) + L",\n";
    json += L"  \"quality\": " + std::to_wstring(opt.quality) + L",\n";
    json += L"  \"resolutionOption\": " + std::to_wstring(opt.resolution) + L",\n";
    json += L"  \"outWidth\": " + std::to_wstring(finalStats.outW) + L",\n";
    json += L"  \"outHeight\": " + std::to_wstring(finalStats.outH) + L",\n";
    json += L"  \"bitrate\": " + std::to_wstring(finalStats.bitrate) + L",\n";
    json += L"  \"audioRequested\": " + std::wstring(JsonBool(audio)) + L",\n";
    json += L"  \"audioStream\": " + std::wstring(JsonBool(finalStats.audioStream)) + L",\n";
    json += L"  \"audioNote\": " + JsonStr(audioNote) + L",\n";
    json += L"  \"stopReason\": " + JsonStr(autoReason) + L",\n";
    json += L"  \"encoder\": " + JsonStr(encoder) + L",\n";
    json += L"  \"backend\": " + JsonStr(backend) + L",\n";
    json += L"  \"error\": " + JsonStr(error) + L"\n";
    json += L"}\n";
    WriteJson(json, resultPath);
    return ok ? 0 : 1;
}

int RunHelp() {
    Print(L"瞬录 Shunlu Recorder 1.0.0");
    Print(L"");
    Print(L"用法：");
    Print(L"  ShunluRecorder.exe                                 打开录制界面");
    Print(L"  ShunluRecorder.exe --diagnose [out.json]           检测 WGC、硬件编码器、显示器与系统声音");
    Print(L"  ShunluRecorder.exe --selftest OUT.mp4 SEC [FPS] [QUALITY] [RES] [AUDIO] [MODE] [WINDOW_TITLE]");
    Print(L"  ShunluRecorder.exe --screenshot OUT.png [record|settings] [scale]");
    Print(L"  ShunluRecorder.exe --uitest OUT_DIR [SECONDS]   真实窗口+真实点击的端到端界面自测");
    Print(L"  ShunluRecorder.exe --help                          显示此帮助");
    return 0;
}

int RunScreenshot(const std::vector<std::wstring>& args) {
    if (args.size() < 3) {
        Print(L"usage: ShunluRecorder.exe --screenshot OUT.png [record|settings] [scale]");
        return 2;
    }
    const int page = (args.size() > 3 && util::Lower(args[3]) == L"settings") ? 1 : 0;
    float scale = args.size() > 4 ? static_cast<float>(_wtof(args[4].c_str())) : 1.25f;
    if (scale < 0.5f || scale > 3.0f) scale = 1.25f;
    App app;
    const bool ok = app.RenderUiToPng(args[2], page, scale);
    Print(ok ? L"screenshot written: " + args[2] : L"failed to write screenshot: " + args[2]);
    return ok ? 0 : 1;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    if (argv) {
        args.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i) args.emplace_back(argv[i]);
        LocalFree(argv);
    }
    const bool cli = args.size() > 1 &&
                     (args[1] == L"--diagnose" || args[1] == L"--selftest" || args[1] == L"--help" ||
                      args[1] == L"--screenshot" || args[1] == L"-h" || args[1] == L"/?");
    const bool isUiTest = args.size() > 1 && args[1] == L"--uitest";

    if (cli || isUiTest) EnsureParentConsole();
    if (args.size() > 1 && (args[1] == L"--help" || args[1] == L"-h" || args[1] == L"/?")) {
        return RunHelp();
    }

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    const HRESULT mfHr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    if (FAILED(mfHr)) {
        Print(L"Media Foundation 初始化失败：" + util::FormatHResult(mfHr));
        return 1;
    }

    int result = 0;
    if (isUiTest) {
        const std::wstring outDir = args.size() > 2 ? args[2] : util::JoinPath(util::ExeDirectory(), L"uitest");
        const double seconds = args.size() > 3 ? std::max(1.0, _wtof(args[3].c_str())) : 3.0;
        Gdiplus::GdiplusStartupInput gdiInput;
        ULONG_PTR gdiToken = 0;
        Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);
        {
            App app;
            if (app.Create(instance, SW_SHOWNOACTIVATE)) {
                app.RunUiSelfTest(outDir, seconds);
                result = app.Run();
            } else {
                result = 1;
            }
        }
        Gdiplus::GdiplusShutdown(gdiToken);
        MFShutdown();
        winrt::uninit_apartment();
        return result;
    }
    if (cli) {
        if (args[1] == L"--diagnose") result = RunDiagnose(args);
        else if (args[1] == L"--selftest") result = RunSelfTest(args);
        else if (args[1] == L"--screenshot") {
            Gdiplus::GdiplusStartupInput gdiInput;
            ULONG_PTR gdiToken = 0;
            Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);
            result = RunScreenshot(args);
            Gdiplus::GdiplusShutdown(gdiToken);
        }
        MFShutdown();
        winrt::uninit_apartment();
        return result;
    }

    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);
    {
        App app;
        if (app.Create(instance, showCmd)) {
            result = app.Run();
        } else {
            result = 1;
        }
    }
    Gdiplus::GdiplusShutdown(gdiToken);
    MFShutdown();
    winrt::uninit_apartment();
    return result;
}
