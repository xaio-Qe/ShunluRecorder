// Tiny animated test-pattern window used by the automated window-capture test.
// Build: cl /nologo /O2 /EHsc /std:c++20 /utf-8 /DUNICODE /D_UNICODE test_window.cpp /Fe:TestWindow.exe user32.lib gdi32.lib
#include <windows.h>
#include <cmath>
#include <cstdio>

namespace {
int g_tick = 0;

void Paint(HWND hwnd, HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right, h = rc.bottom;
    const int t = g_tick;
    // Animated background bands.
    for (int i = 0; i < 24; ++i) {
        const int hue = (i * 15 + t * 2) % 360;
        const int r = static_cast<int>(128 + 100 * std::sin(hue * 3.14159 / 180.0));
        const int g = static_cast<int>(128 + 100 * std::sin((hue + 120) * 3.14159 / 180.0));
        const int b = static_cast<int>(128 + 100 * std::sin((hue + 240) * 3.14159 / 180.0));
        RECT band{0, i * h / 24, w, (i + 1) * h / 24 + 1};
        HBRUSH brush = CreateSolidBrush(RGB(r, g, b));
        FillRect(hdc, &band, brush);
        DeleteObject(brush);
    }
    // Moving blocks and circle.
    HBRUSH dark = CreateSolidBrush(RGB(12, 16, 24));
    RECT center{w / 2 - 300, h / 2 - 130, w / 2 + 300, h / 2 + 130};
    FillRect(hdc, &center, dark);
    DeleteObject(dark);
    const int bx = (w - 140) * (t % 180) / 180;
    HBRUSH coral = CreateSolidBrush(RGB(255, 98, 91));
    RECT block{bx, h - 150, bx + 140, h - 60};
    FillRect(hdc, &block, coral);
    DeleteObject(coral);
    const double angle = t * 0.06;
    const int cx = w / 2 + static_cast<int>(160 * std::cos(angle));
    const int cy = h / 2 + static_cast<int>(60 * std::sin(angle * 1.7));
    HBRUSH white = CreateSolidBrush(RGB(245, 249, 255));
    HBRUSH old = static_cast<HBRUSH>(SelectObject(hdc, white));
    Ellipse(hdc, cx - 36, cy - 36, cx + 36, cy + 36);
    SelectObject(hdc, old);
    DeleteObject(white);
    // Labels.
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    HFONT font = CreateFontW(46, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(hdc, font);
    wchar_t line[128]{};
    swprintf_s(line, L"Shunlu Test Pattern   tick %05d", t);
    TextOutW(hdc, w / 2 - 270, h / 2 - 108, line, static_cast<int>(wcslen(line)));
    swprintf_s(line, L"Animated window capture check   %dx%d", w, h);
    TextOutW(hdc, w / 2 - 270, h / 2 + 70, line, static_cast<int>(wcslen(line)));
    SelectObject(hdc, oldFont);
    DeleteObject(font);
    // Top-left and bottom-right markers make vertical flips obvious.
    SetTextColor(hdc, RGB(255, 255, 255));
    RECT top{24, 16, 520, 56};
    HBRUSH badge = CreateSolidBrush(RGB(20, 26, 38));
    FillRect(hdc, &top, badge);
    DeleteObject(badge);
    const wchar_t* topLabel = L"TOP-LEFT / 左上角";
    TextOutW(hdc, 34, 22, topLabel, static_cast<int>(wcslen(topLabel)));
    RECT bottom{w - 260, h - 50, w - 20, h - 14};
    HBRUSH badge2 = CreateSolidBrush(RGB(20, 26, 38));
    FillRect(hdc, &bottom, badge2);
    DeleteObject(badge2);
    const wchar_t* bottomLabel = L"BOTTOM-RIGHT / 右下角";
    TextOutW(hdc, w - 246, h - 44, bottomLabel, static_cast<int>(wcslen(bottomLabel)));
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_TIMER:
            ++g_tick;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            Paint(hwnd, mem);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"ShunluTestPatternWindow";
    RegisterClassExW(&wc);
    RECT rc{0, 0, 960, 600};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Shunlu Test Pattern", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                220, 160, rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetTimer(hwnd, 1, 33, nullptr);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
