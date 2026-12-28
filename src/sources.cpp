#include "sources.h"

#include "util.h"

#include <dwmapi.h>
#include <algorithm>
#include <cwctype>

namespace {

struct DisplayEnumState {
    std::vector<SourceItem> items;
};

BOOL CALLBACK DisplayEnumProc(HMONITOR hmon, HDC, LPRECT, LPARAM lp) {
    auto* state = reinterpret_cast<DisplayEnumState*>(lp);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hmon, &mi)) return TRUE;

    SourceItem item;
    item.kind = SourceKind::Display;
    item.hmon = hmon;
    item.width = mi.rcMonitor.right - mi.rcMonitor.left;
    item.height = mi.rcMonitor.bottom - mi.rcMonitor.top;
    item.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;

    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
        item.refreshHz = static_cast<int>(dm.dmDisplayFrequency);
        if (item.width <= 0) item.width = static_cast<int>(dm.dmPelsWidth);
        if (item.height <= 0) item.height = static_cast<int>(dm.dmPelsHeight);
    }
    wchar_t name[128]{};
    wcscpy_s(name, mi.szDevice);
    item.processName = name;
    state->items.push_back(std::move(item));
    return TRUE;
}

bool IsExcludedClass(const std::wstring& cls) {
    static const wchar_t* kExcluded[] = {
        L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
        L"Windows.UI.Core.CoreWindow", L"MultitaskingViewFrame", L"ForegroundStaging",
        L"SysShadow", L"ApplicationManager_DesktopShellWindow", L"Xaml_WindowedPopupClass",
        L"TaskListThumbnailWnd", L"EdgeUiInputTopWndClass", L"Nvidia Share Overlay",
        L"CEF-OSC-WIDGET"
    };
    for (auto* s : kExcluded) {
        if (_wcsicmp(cls.c_str(), s) == 0) return true;
    }
    return false;
}

struct WindowEnumState {
    std::vector<SourceItem> items;
    HWND excludeHwnd = nullptr;
    DWORD ownPid = 0;
    std::wstring ownExeLower;
};

BOOL CALLBACK WindowEnumProc(HWND hwnd, LPARAM lp) {
    auto* state = reinterpret_cast<WindowEnumState*>(lp);
    if (!hwnd || hwnd == state->excludeHwnd) return TRUE;
    if (state->items.size() >= 48) return FALSE;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TOOLWINDOW) return TRUE;

    wchar_t cls[256]{};
    GetClassNameW(hwnd, cls, 256);
    if (IsExcludedClass(cls)) return TRUE;

    const int titleLen = GetWindowTextLengthW(hwnd);
    if (titleLen <= 0) return TRUE;
    std::wstring title(static_cast<size_t>(titleLen) + 1, L'\0');
    const int got = GetWindowTextW(hwnd, title.data(), titleLen + 1);
    if (got <= 0) return TRUE;
    title.resize(static_cast<size_t>(got));
    if (title == L"Program Manager") return TRUE;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == state->ownPid) return TRUE;

    std::wstring processName;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (proc) {
        wchar_t exePath[MAX_PATH * 2]{};
        DWORD cch = static_cast<DWORD>(std::size(exePath));
        if (QueryFullProcessImageNameW(proc, 0, exePath, &cch)) {
            processName = util::FileNameOf(exePath);
            const std::wstring lower = util::Lower(processName);
            if (lower == state->ownExeLower) {
                CloseHandle(proc);
                return TRUE;
            }
        }
        CloseHandle(proc);
    }

    RECT rc{};
    HRESULT hr = DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc));
    if (FAILED(hr) || rc.right <= rc.left || rc.bottom <= rc.top) {
        if (!GetWindowRect(hwnd, &rc)) return TRUE;
    }
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    if (width < 200 || height < 120) return TRUE;

    SourceItem item;
    item.kind = SourceKind::Window;
    item.hwnd = hwnd;
    item.title = title;
    item.processName = processName;
    item.width = width;
    item.height = height;
    wchar_t sub[512]{};
    if (processName.empty()) {
        swprintf_s(sub, L"应用窗口 · %d × %d", width, height);
    } else {
        swprintf_s(sub, L"%s · %d × %d", processName.c_str(), width, height);
    }
    item.subtitle = sub;
    state->items.push_back(std::move(item));
    return TRUE;
}

}  // namespace

std::vector<SourceItem> EnumerateDisplays() {
    DisplayEnumState state;
    EnumDisplayMonitors(nullptr, nullptr, DisplayEnumProc, reinterpret_cast<LPARAM>(&state));
    std::stable_sort(state.items.begin(), state.items.end(), [](const SourceItem& a, const SourceItem& b) {
        return a.primary && !b.primary;
    });
    int n = 0;
    for (auto& item : state.items) {
        ++n;
        wchar_t title[64]{};
        swprintf_s(title, L"显示器 %d", n);
        item.title = title;
        wchar_t sub[128]{};
        if (item.primary) {
            swprintf_s(sub, L"主显示器 · %d × %d", item.width, item.height);
        } else {
            swprintf_s(sub, L"%d × %d", item.width, item.height);
        }
        if (item.refreshHz > 1) {
            wchar_t hz[32]{};
            swprintf_s(hz, L" · %d Hz", item.refreshHz);
            item.subtitle = std::wstring(sub) + hz;
        } else {
            item.subtitle = sub;
        }
    }
    return state.items;
}

std::vector<SourceItem> EnumerateWindows(HWND excludeHwnd) {
    WindowEnumState state;
    state.excludeHwnd = excludeHwnd;
    state.ownPid = GetCurrentProcessId();
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    state.ownExeLower = util::Lower(util::FileNameOf(exe));
    EnumWindows(WindowEnumProc, reinterpret_cast<LPARAM>(&state));
    return state.items;
}
