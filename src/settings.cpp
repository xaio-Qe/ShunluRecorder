#include "settings.h"

#include "util.h"

#include <windows.h>

namespace {
constexpr wchar_t kKey[] = L"Software\\ShunluRecorder";
constexpr wchar_t kOutputDir[] = L"OutputDir";
constexpr wchar_t kFps[] = L"Fps";
constexpr wchar_t kQuality[] = L"Quality";
constexpr wchar_t kResolution[] = L"Resolution";
constexpr wchar_t kAudio[] = L"RecordAudio";
constexpr wchar_t kCursor[] = L"ShowCursor";
constexpr wchar_t kHotkey[] = L"HotkeyVk";
constexpr wchar_t kMinimize[] = L"MinimizeOnStart";
constexpr wchar_t kMode[] = L"CaptureMode";

int ReadDword(HKEY key, const wchar_t* name, int fallback, bool* found = nullptr) {
    DWORD type = 0, value = 0, size = sizeof(value);
    const LSTATUS st = RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size);
    if (found) *found = (st == ERROR_SUCCESS && type == REG_DWORD);
    if (st == ERROR_SUCCESS && type == REG_DWORD) return static_cast<int>(value);
    return fallback;
}

std::wstring ReadString(HKEY key, const wchar_t* name, const std::wstring& fallback) {
    DWORD type = 0, size = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS || type != REG_SZ || size < 2) {
        return fallback;
    }
    std::wstring out(size / sizeof(wchar_t), L'\0');
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(out.data()), &size) != ERROR_SUCCESS) {
        return fallback;
    }
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out.empty() ? fallback : out;
}

}  // namespace

AppSettings LoadSettings() {
    AppSettings s;
    s.outputDir = util::DefaultOutputDir();

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return s;
    }
    s.captureMode = ReadDword(key, kMode, 0) == 1 ? 1 : 0;
    s.fps = ReadDword(key, kFps, 60);
    static const int kFpsValues[] = {30, 60, 90, 120, 144, 165, 240};
    bool fpsOk = false;
    for (int v : kFpsValues) fpsOk = fpsOk || (s.fps == v);
    if (!fpsOk) s.fps = 60;
    s.quality = ReadDword(key, kQuality, 1);
    if (s.quality < 0 || s.quality > 2) s.quality = 1;
    s.resolution = ReadDword(key, kResolution, 0);
    if (s.resolution < 0 || s.resolution > 4) s.resolution = 0;
    s.recordAudio = ReadDword(key, kAudio, 1) != 0;
    s.showCursor = ReadDword(key, kCursor, 1) != 0;
    s.minimizeOnStart = ReadDword(key, kMinimize, 0, &s.minimizeOnStartSet) != 0;
    s.hotkeyVk = ReadDword(key, kHotkey, 0x78);
    if (s.hotkeyVk < 0x77 || s.hotkeyVk > 0x7A) s.hotkeyVk = 0x78;  // F8..F11
    s.outputDir = ReadString(key, kOutputDir, s.outputDir);
    if (s.outputDir.empty()) s.outputDir = util::DefaultOutputDir();
    RegCloseKey(key);
    util::EnsureDirectory(s.outputDir);
    return s;
}

void SaveSettings(const AppSettings& s) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    auto setDword = [&](const wchar_t* name, DWORD v) {
        RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
    };
    auto setString = [&](const wchar_t* name, const std::wstring& v) {
        RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()),
                       static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
    };
    setDword(kMode, static_cast<DWORD>(s.captureMode));
    setDword(kFps, static_cast<DWORD>(s.fps));
    setDword(kQuality, static_cast<DWORD>(s.quality));
    setDword(kResolution, static_cast<DWORD>(s.resolution));
    setDword(kAudio, s.recordAudio ? 1 : 0);
    setDword(kCursor, s.showCursor ? 1 : 0);
    setDword(kHotkey, static_cast<DWORD>(s.hotkeyVk));
    setDword(kMinimize, s.minimizeOnStart ? 1 : 0);
    setString(kOutputDir, s.outputDir);
    RegCloseKey(key);
}

std::wstring HotkeyName(int vk) {
    switch (vk) {
        case 0x77: return L"F8";
        case 0x78: return L"F9";
        case 0x79: return L"F10";
        case 0x7A: return L"F11";
        default: return L"F9";
    }
}
