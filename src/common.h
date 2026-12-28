#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

// Quality presets, indexed by RecordOptions::quality.
inline double QualityBitsPerPixel(int quality) {
    switch (quality) {
        case 0: return 0.08;   // 标准
        case 2: return 0.24;   // 极致
        default: return 0.14;  // 高画质
    }
}

// Resolution presets, indexed by RecordOptions::resolution.
// 0 = native, 1 = 2160p, 2 = 1440p, 3 = 1080p, 4 = 720p.
inline bool ResolutionCap(int option, int& capW, int& capH) {
    switch (option) {
        case 1: capW = 3840; capH = 2160; return true;
        case 2: capW = 2560; capH = 1440; return true;
        case 3: capW = 1920; capH = 1080; return true;
        case 4: capW = 1280; capH = 720;  return true;
        default: return false;
    }
}

struct RecordOptions {
    bool isWindow = false;
    HWND hwnd = nullptr;
    HMONITOR hmon = nullptr;
    int fps = 60;
    int quality = 1;
    int resolution = 0;
    bool recordAudio = true;
    bool showCursor = true;
    std::wstring outputPath;
};

struct RecordStats {
    int outW = 0;
    int outH = 0;
    int fps = 0;
    int quality = 1;
    uint32_t bitrate = 0;
    double elapsedSec = 0.0;
    uint64_t frames = 0;
    uint64_t duplicateFrames = 0;
    bool audioStream = false;
    bool audioActive = false;
    bool audioFailed = false;
    bool active = false;
    float audioPeak = 0.0f;
    std::wstring audioNote;
};
