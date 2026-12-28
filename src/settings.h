#pragma once

#include <string>

struct AppSettings {
    int captureMode = 0;       // 0 = display, 1 = window
    int fps = 60;
    int quality = 1;           // 0 standard, 1 high, 2 ultra
    int resolution = 0;        // 0 native, 1 2160p, 2 1440p, 3 1080p, 4 720p
    bool recordAudio = true;
    bool showCursor = true;
    int hotkeyVk = 0x78;       // F9
    bool minimizeOnStart = false;
    bool minimizeOnStartSet = false;
    std::wstring outputDir;
};

AppSettings LoadSettings();
void SaveSettings(const AppSettings& s);
std::wstring HotkeyName(int vk);
