#pragma once

#include "common.h"

enum class SourceKind { Display, Window };

struct SourceItem {
    SourceKind kind = SourceKind::Display;
    std::wstring title;
    std::wstring subtitle;
    std::wstring processName;
    HMONITOR hmon = nullptr;
    HWND hwnd = nullptr;
    int width = 0;
    int height = 0;
    int refreshHz = 0;
    bool primary = false;
};

std::vector<SourceItem> EnumerateDisplays();
std::vector<SourceItem> EnumerateWindows(HWND excludeHwnd);
