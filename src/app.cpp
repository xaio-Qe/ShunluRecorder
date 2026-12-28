#include "app.h"

#include "resource.h"
#include "util.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <objbase.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

using namespace Gdiplus;

namespace {

constexpr float kW = 1040.0f;
constexpr float kH = 680.0f;
constexpr UINT kTimerId = 1;
constexpr UINT kHotkeyId = 1;
constexpr UINT kMsgRecorderStopped = WM_APP + 17;

// Layout in logical pixels (96 DPI).
const App::R kNavRecord{16, 100, 168, 42};
const App::R kNavFiles{16, 146, 168, 42};
const App::R kNavSettings{16, 192, 168, 42};
const App::R kTopFolder{796, 32, 220, 38};
const App::R kSourceCard{222, 104, 368, 452};
const App::R kParamCard{606, 104, 410, 392};
const App::R kHotkeyStrip{606, 512, 410, 44};
const App::R kActionBar{222, 572, 794, 84};
const App::R kActionLeft{236, 580, 548, 68};
const App::R kRecordBtn{788, 587, 212, 54};
const App::R kListView{236, 206, 340, 292};
const App::R kModeDisplay{244, 158, 160, 36};
const App::R kModeWindow{406, 158, 162, 36};
const App::R kRefresh{536, 122, 32, 32};
const App::R kCursorRow{244, 512, 324, 32};
const App::R kFpsArea{628, 174, 366, 38};
const App::R kQualityArea{628, 250, 366, 38};
const App::R kResArea{628, 326, 366, 38};
const App::R kAudioRow{628, 380, 366, 72};
const App::R kAudioToggle{950, 404, 42, 24};
const App::R kSettingsBack{884, 34, 132, 38};
const App::R kSettingsCard{222, 104, 794, 528};
const App::R kPathBox{246, 154, 544, 42};
const App::R kChooseFolder{800, 154, 104, 42};
const App::R kOpenFolder{912, 154, 80, 42};
const App::R kMinimizeRow{246, 220, 746, 52};
const App::R kMinToggle{950, 234, 42, 24};

constexpr float kItemX = 244.0f;
constexpr float kItemStartY = 206.0f;
constexpr float kItemW = 324.0f;
constexpr float kItemH = 64.0f;
constexpr float kItemGap = 8.0f;
constexpr float kItemPitch = kItemH + kItemGap;

const int kFpsValues[7] = {30, 60, 90, 120, 144, 165, 240};
const wchar_t* kFpsLabels[7] = {L"30", L"60", L"90", L"120", L"144", L"165", L"240"};
const wchar_t* kQualityLabels[3] = {L"标准", L"高画质", L"极致"};
const wchar_t* kQualityNames[3] = {L"标准", L"高画质", L"极致"};
const wchar_t* kResLabels[5] = {L"原始", L"4K", L"2K", L"1080p", L"720p"};
const wchar_t* kHotkeyLabels[4] = {L"F8", L"F9", L"F10", L"F11"};

inline Color Col(uint32_t rgb, BYTE alpha = 255) {
    return Color(alpha, static_cast<BYTE>((rgb >> 16) & 0xFF), static_cast<BYTE>((rgb >> 8) & 0xFF),
                 static_cast<BYTE>(rgb & 0xFF));
}

uint64_t NowMs() {
    return GetTickCount64();
}

void AddRound(GraphicsPath& path, float x, float y, float w, float h, float r) {
    r = std::min(r, std::min(w, h) * 0.5f);
    if (r <= 0.01f) {
        path.AddRectangle(RectF(x, y, w, h));
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRound(Graphics& g, App::R r, float rad, const Color& color) {
    if (color.GetA() == 0) return;
    GraphicsPath path;
    AddRound(path, r.x, r.y, r.w, r.h, rad);
    SolidBrush brush(color);
    g.FillPath(&brush, &path);
}

void StrokeRound(Graphics& g, App::R r, float rad, const Color& color, float width = 1.0f) {
    if (color.GetA() == 0) return;
    GraphicsPath path;
    AddRound(path, r.x + width * 0.5f, r.y + width * 0.5f, std::max(0.0f, r.w - width),
             std::max(0.0f, r.h - width), std::max(0.0f, rad - width * 0.5f));
    Pen pen(color, width);
    pen.SetLineJoin(LineJoinRound);
    g.DrawPath(&pen, &path);
}

void Card(Graphics& g, App::R r, float rad = 18.0f, uint32_t fill = 0x111923, uint32_t border = 0x1E2C3C) {
    FillRound(g, r, rad, Col(fill));
    StrokeRound(g, r, rad, Col(border), 1.0f);
}

void T(Graphics& g, const std::wstring& s, float x, float y, float w, float h, float size, const Color& color,
       bool bold = false, int align = 0, int trim = 0, const wchar_t* family = L"Microsoft YaHei UI") {
    if (s.empty() || color.GetA() == 0) return;
    Font font(family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat fmt;
    fmt.SetAlignment(align == 0 ? StringAlignmentNear : (align == 1 ? StringAlignmentCenter : StringAlignmentFar));
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(trim == 1 ? StringTrimmingEllipsisCharacter
                              : (trim == 2 ? StringTrimmingEllipsisPath : StringTrimmingNone));
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    fmt.SetHotkeyPrefix(HotkeyPrefixNone);
    SolidBrush brush(color);
    g.DrawString(s.c_str(), static_cast<INT>(s.size()), &font, RectF(x, y, w, h), &fmt, &brush);
}

float Measure(Graphics& g, const std::wstring& s, float size, bool bold, const wchar_t* family = L"Microsoft YaHei UI") {
    Font font(family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    RectF bounds;
    g.MeasureString(s.c_str(), static_cast<INT>(s.size()), &font, PointF(0, 0), &bounds);
    return bounds.Width;
}

void IconMonitor(Graphics& g, App::R r, const Color& c, float pw = 1.6f) {
    Pen pen(c, pw);
    pen.SetLineJoin(LineJoinRound);
    const App::R scr{r.x + r.w * 0.09f, r.y + r.h * 0.12f, r.w * 0.82f, r.h * 0.56f};
    GraphicsPath path;
    AddRound(path, scr.x, scr.y, scr.w, scr.h, r.w * 0.10f);
    g.DrawPath(&pen, &path);
    g.DrawLine(&pen, r.x + r.w * 0.50f, r.y + r.h * 0.68f, r.x + r.w * 0.50f, r.y + r.h * 0.86f);
    g.DrawLine(&pen, r.x + r.w * 0.32f, r.y + r.h * 0.87f, r.x + r.w * 0.68f, r.y + r.h * 0.87f);
}

void IconWindow(Graphics& g, App::R r, const Color& c, float pw = 1.6f) {
    Pen pen(c, pw);
    pen.SetLineJoin(LineJoinRound);
    const App::R box{r.x + r.w * 0.12f, r.y + r.h * 0.16f, r.w * 0.76f, r.h * 0.68f};
    GraphicsPath path;
    AddRound(path, box.x, box.y, box.w, box.h, r.w * 0.10f);
    g.DrawPath(&pen, &path);
    g.DrawLine(&pen, box.x, box.y + box.h * 0.28f, box.x + box.w, box.y + box.h * 0.28f);
    SolidBrush b(c);
    const float dy = box.y + box.h * 0.14f;
    g.FillEllipse(&b, box.x + box.w * 0.10f - 1.2f, dy - 1.2f, 2.4f, 2.4f);
    g.FillEllipse(&b, box.x + box.w * 0.19f - 1.2f, dy - 1.2f, 2.4f, 2.4f);
}

void IconFolder(Graphics& g, App::R r, const Color& c) {
    FillRound(g, App::R{r.x + r.w * 0.08f, r.y + r.h * 0.20f, r.w * 0.42f, r.h * 0.30f}, r.w * 0.05f, c);
    FillRound(g, App::R{r.x + r.w * 0.08f, r.y + r.h * 0.34f, r.w * 0.84f, r.h * 0.48f}, r.w * 0.09f, c);
}

void IconRefresh(Graphics& g, App::R r, const Color& c, float pw = 1.6f) {
    Pen pen(c, pw);
    pen.SetLineJoin(LineJoinRound);
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f, rad = r.w * 0.34f;
    g.DrawArc(&pen, cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, -42.0f, 286.0f);
    const float endDeg = 244.0f;
    const float a = endDeg * 3.14159265f / 180.0f;
    const float ex = cx + rad * std::cos(a), ey = cy + rad * std::sin(a);
    const float tx = -std::sin(a), ty = std::cos(a);
    const float px = -ty, py = tx;
    PointF tri[3] = {
        PointF(ex + tx * 4.6f, ey + ty * 4.6f),
        PointF(ex - tx * 1.8f + px * 3.8f, ey - ty * 1.8f + py * 3.8f),
        PointF(ex - tx * 1.8f - px * 3.8f, ey - ty * 1.8f - py * 3.8f),
    };
    SolidBrush b(c);
    g.FillPolygon(&b, tri, 3);
}

void IconCheck(Graphics& g, App::R r, const Color& c, float width = 2.0f) {
    Pen pen(c, width);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    PointF pts[3] = {
        PointF(r.x + r.w * 0.20f, r.y + r.h * 0.52f),
        PointF(r.x + r.w * 0.42f, r.y + r.h * 0.74f),
        PointF(r.x + r.w * 0.80f, r.y + r.h * 0.28f),
    };
    g.DrawLines(&pen, pts, 3);
}

void IconSpeaker(Graphics& g, App::R r, const Color& c, float pw = 1.6f) {
    SolidBrush b(c);
    PointF poly[6] = {
        PointF(r.x + r.w * 0.10f, r.y + r.h * 0.36f),
        PointF(r.x + r.w * 0.26f, r.y + r.h * 0.36f),
        PointF(r.x + r.w * 0.46f, r.y + r.h * 0.17f),
        PointF(r.x + r.w * 0.46f, r.y + r.h * 0.83f),
        PointF(r.x + r.w * 0.26f, r.y + r.h * 0.64f),
        PointF(r.x + r.w * 0.10f, r.y + r.h * 0.64f),
    };
    g.FillPolygon(&b, poly, 6);
    Pen pen(c, pw);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawArc(&pen, RectF(r.x + r.w * 0.42f, r.y + r.h * 0.30f, r.w * 0.30f, r.h * 0.40f), -50.0f, 100.0f);
    g.DrawArc(&pen, RectF(r.x + r.w * 0.40f, r.y + r.h * 0.16f, r.w * 0.56f, r.h * 0.68f), -50.0f, 100.0f);
}

void IconGear(Graphics& g, App::R r, const Color& c, float pw = 1.6f) {
    Pen pen(c, pw * 1.9f);
    pen.SetLineJoin(LineJoinRound);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    const float r1 = r.w * 0.17f, r2 = r.w * 0.25f, r3 = r.w * 0.42f;
    for (int i = 0; i < 8; ++i) {
        const float a = i * 3.14159265f / 4.0f;
        g.DrawLine(&pen, cx + r2 * std::cos(a), cy + r2 * std::sin(a), cx + r3 * std::cos(a), cy + r3 * std::sin(a));
    }
    Pen ring(c, pw * 1.5f);
    g.DrawEllipse(&ring, cx - r2, cy - r2, r2 * 2.0f, r2 * 2.0f);
    g.DrawEllipse(&ring, cx - r1, cy - r1, r1 * 2.0f, r1 * 2.0f);
}

void IconClock(Graphics& g, float cx, float cy, float radius, const Color& c, float pw = 1.8f) {
    Pen pen(c, pw);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawEllipse(&pen, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    g.DrawLine(&pen, cx, cy, cx, cy - radius * 0.52f);
    g.DrawLine(&pen, cx, cy, cx + radius * 0.42f, cy + radius * 0.20f);
}

void IconArrowUpRight(Graphics& g, App::R r, const Color& c, float pw = 1.6f) {
    Pen pen(c, pw);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    g.DrawLine(&pen, r.x + r.w * 0.24f, r.y + r.h * 0.76f, r.x + r.w * 0.76f, r.y + r.h * 0.24f);
    PointF pts[3] = {
        PointF(r.x + r.w * 0.34f, r.y + r.h * 0.24f),
        PointF(r.x + r.w * 0.76f, r.y + r.h * 0.24f),
        PointF(r.x + r.w * 0.76f, r.y + r.h * 0.66f),
    };
    g.DrawLines(&pen, pts, 3);
}

void IconChevronLeft(Graphics& g, App::R r, const Color& c, float pw = 1.8f) {
    Pen pen(c, pw);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    PointF pts[3] = {
        PointF(r.x + r.w * 0.62f, r.y + r.h * 0.16f),
        PointF(r.x + r.w * 0.30f, r.y + r.h * 0.50f),
        PointF(r.x + r.w * 0.62f, r.y + r.h * 0.84f),
    };
    g.DrawLines(&pen, pts, 3);
}

void IconBolt(Graphics& g, App::R r, const Color& c) {
    PointF pts[6] = {
        PointF(r.x + r.w * 0.58f, r.y + r.h * 0.08f),
        PointF(r.x + r.w * 0.27f, r.y + r.h * 0.56f),
        PointF(r.x + r.w * 0.47f, r.y + r.h * 0.56f),
        PointF(r.x + r.w * 0.40f, r.y + r.h * 0.92f),
        PointF(r.x + r.w * 0.75f, r.y + r.h * 0.43f),
        PointF(r.x + r.w * 0.54f, r.y + r.h * 0.43f),
    };
    SolidBrush b(c);
    g.FillPolygon(&b, pts, 6);
}

void DrawToggle(Graphics& g, App::R r, bool on, bool hover, bool enabled = true) {
    const Color track = on ? Col(0xFF625B, enabled ? 255 : 125)
                           : Col(hover && enabled ? 0x31465E : 0x253447, enabled ? 255 : 145);
    FillRound(g, r, r.h * 0.5f, track);
    const float knob = r.h - 6.0f;
    const float kx = on ? r.x + r.w - 3.0f - knob : r.x + 3.0f;
    SolidBrush kb(on ? Col(0xFFFFFF, enabled ? 255 : 190) : Col(0x9AACC1, enabled ? 255 : 145));
    g.FillEllipse(&kb, kx, r.y + 3.0f, knob, knob);
}

App::R ChipRect(const App::R& area, int count, float gap, int index) {
    const float w = (area.w - gap * (count - 1)) / count;
    return App::R{area.x + index * (w + gap), area.y, w, area.h};
}

float ItemY(int index, float scroll) {
    return kItemStartY + index * kItemPitch - scroll;
}

int GetEncoderClsid(const wchar_t* mimeType, CLSID* clsid) {
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<BYTE> buffer(size);
    auto* info = reinterpret_cast<ImageCodecInfo*>(buffer.data());
    if (GetImageEncoders(num, size, info) != Ok) return -1;
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, mimeType) == 0) {
            *clsid = info[i].Clsid;
            return static_cast<int>(i);
        }
    }
    return -1;
}

}  // namespace

App::App() = default;

App::~App() {
    if (recorder_.IsActive()) recorder_.Stop();
    delete backbuffer_;
    backbuffer_ = nullptr;
}

bool App::Create(HINSTANCE instance, int showCmd) {
    instance_ = instance;

    cfg_ = LoadSettings();
    mode_ = cfg_.captureMode == 1 ? 1 : 0;
    displays_ = EnumerateDisplays();
    windows_ = EnumerateWindows(nullptr);
    if (!displays_.empty()) selectedHmon_ = displays_.front().hmon;
    if (!windows_.empty()) selectedHwnd_ = windows_.front().hwnd;
    encoderName_ = Recorder::DetectHardwareEncoder();
    captureSupported_ = Recorder::IsCaptureSupported();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &App::WndProc;
    wc.hInstance = instance;
    wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"ShunluRecorderWindow";
    RegisterClassExW(&wc);

    dpi_ = GetDpiForSystem();
    if (dpi_ == 0) dpi_ = 96;
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{0, 0, ScaleInt(static_cast<int>(kW)), ScaleInt(static_cast<int>(kH))};
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi_);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    HMONITOR mon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    const int wx = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2;
    const int wy = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2;

    hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"瞬录 Shunlu · 高性能游戏录制", style, wx, wy, winW, winH,
                            nullptr, nullptr, instance, this);
    if (!hwnd_) return false;

    // Native dark frame with rounded corners on Windows 11.
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
    const DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));
    const COLORREF caption = RGB(11, 17, 25);
    DwmSetWindowAttribute(hwnd_, 35, &caption, sizeof(caption));
    const COLORREF textColor = RGB(242, 246, 251);
    DwmSetWindowAttribute(hwnd_, 36, &textColor, sizeof(textColor));
    const COLORREF borderColor = RGB(30, 44, 60);
    DwmSetWindowAttribute(hwnd_, 34, &borderColor, sizeof(borderColor));

    ShowWindow(hwnd_, showCmd);
    UpdateWindow(hwnd_);

    hotkeyRegistered_ = RegisterHotKey(hwnd_, kHotkeyId, MOD_NOREPEAT, cfg_.hotkeyVk) != FALSE;
    if (!hotkeyRegistered_) {
        hotkeyError_ = L"热键 " + HotkeyName(cfg_.hotkeyVk) + L" 已被其他程序占用，请更换热键";
    }
    SetTimer(hwnd_, kTimerId, 100, nullptr);
    return true;
}

int App::Run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK App::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        app = static_cast<App*>(cs->lpCreateParams);
        app->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (app) return app->HandleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT App::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            OnPaint();
            return 0;
        case WM_SIZE:
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wp);
            const RECT* suggested = reinterpret_cast<const RECT*>(lp);
            if (suggested) {
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
            RECT rc{0, 0, ScaleInt(static_cast<int>(kW)), ScaleInt(static_cast<int>(kH))};
            AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi_);
            mmi->ptMinTrackSize.x = mmi->ptMaxTrackSize.x = rc.right - rc.left;
            mmi->ptMinTrackSize.y = mmi->ptMaxTrackSize.y = rc.bottom - rc.top;
            return 0;
        }
        case WM_MOUSEMOVE: {
            OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (!trackingLeave_) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd_;
                TrackMouseEvent(&tme);
                trackingLeave_ = true;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingLeave_ = false;
            if (hover_.kind != HitKind::None) {
                hover_ = Hit{};
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            SetFocus(hwnd_);
            OnLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            return 0;
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd_, &pt);
            OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wp), pt.x, pt.y);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, hover_.kind != HitKind::None ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_TIMER:
            if (wp == kTimerId) OnTimer();
            return 0;
        case WM_HOTKEY:
            if (wp == kHotkeyId) OnHotkey();
            return 0;
        case kMsgRecorderStopped:
            OnRecorderStopped();
            return 0;
        case WM_CLOSE:
            if (state_ == RecState::Recording) {
                const int r = MessageBoxW(hwnd_, L"正在录制中。\n停止并保存后退出吗？", L"瞬录 Shunlu",
                                          MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1);
                if (r != IDYES) return 0;
                pendingAutoReason_.clear();
                exitAfterStop_ = true;
                StopRecordingAsync();
                return 0;
            }
            if (state_ == RecState::Stopping) {
                exitAfterStop_ = true;
                return 0;
            }
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            OnDestroy();
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

void App::OnDestroy() {
    KillTimer(hwnd_, kTimerId);
    UnregisterHotKey(hwnd_, kHotkeyId);
    if (!uiTestMode_) Persist();
}

void App::RunUiSelfTest(const std::wstring& outputDir, double seconds) {
    uiTestMode_ = true;
    uiTestActive_ = true;
    uiTestStopRequested_ = false;
    uiTestSeconds_ = std::max(1.0, seconds);
    cfg_.outputDir = outputDir;
    util::EnsureDirectory(cfg_.outputDir);
    cfg_.fps = 60;
    cfg_.quality = 1;
    cfg_.resolution = 0;
    cfg_.recordAudio = true;
    cfg_.showCursor = true;
    cfg_.minimizeOnStart = false;
    mode_ = 0;
    page_ = Page::Record;
    if (!displays_.empty()) selectedHmon_ = displays_.front().hmon;
    listScroll_ = 0.0f;
    hover_ = Hit{};
    uiTestResultPath_ = util::JoinPath(outputDir, L"uitest_result.json");
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);

    // Trigger the real click path: record button center in logical pixels -> client pixels.
    OnLButtonDown(ScaleInt(894), ScaleInt(614));
    if (state_ != RecState::Recording) {
        uiTestActive_ = false;
        const std::wstring err = statusKind_ == 2 && !statusSub_.empty() ? statusSub_ : L"start failed";
        std::wstring json = L"{\n  \"ok\": false,\n  \"error\": \"" + util::JsonEscape(err) + L"\"\n}\n";
        util::SaveUtf8File(uiTestResultPath_, util::WideToUtf8(json));
        DestroyWindow(hwnd_);
    }
}

void App::Persist() const {
    SaveSettings(cfg_);
}

const SourceItem* App::SelectedItem() const {
    if (mode_ == 0) {
        for (const auto& d : displays_) {
            if (d.hmon == selectedHmon_) return &d;
        }
        return nullptr;
    }
    for (const auto& w : windows_) {
        if (w.hwnd == selectedHwnd_) return &w;
    }
    return nullptr;
}

App::Summary App::GetSummary() const {
    Summary s;
    const SourceItem* item = SelectedItem();
    if (!item) return s;
    const auto out = Recorder::ComputeOutputSize(item->width, item->height, cfg_.resolution);
    s.outW = out.first;
    s.outH = out.second;
    s.bitrate = Recorder::ComputeBitrate(s.outW, s.outH, cfg_.fps, cfg_.quality);
    s.valid = true;
    return s;
}

std::wstring App::SummaryText(const Summary& s) const {
    if (!s.valid) return mode_ == 0 ? L"未找到可用的显示器" : L"请选择一个应用窗口";
    wchar_t buf[256]{};
    swprintf_s(buf, L"%d × %d · %d FPS · %s · 约 %s", s.outW, s.outH, cfg_.fps,
               kQualityNames[std::clamp(cfg_.quality, 0, 2)], util::FormatMbps(s.bitrate).c_str());
    return buf;
}

void App::RefreshSources() {
    if (state_ != RecState::Idle) return;
    displays_ = EnumerateDisplays();
    windows_ = EnumerateWindows(hwnd_);
    bool haveDisplay = false;
    for (const auto& d : displays_) haveDisplay = haveDisplay || d.hmon == selectedHmon_;
    if (!haveDisplay) selectedHmon_ = displays_.empty() ? nullptr : displays_.front().hmon;
    bool haveWindow = false;
    for (const auto& w : windows_) haveWindow = haveWindow || w.hwnd == selectedHwnd_;
    if (!haveWindow) selectedHwnd_ = windows_.empty() ? nullptr : windows_.front().hwnd;
    listScroll_ = 0.0f;
    hover_ = Hit{};
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::SetMode(int mode) {
    if (state_ != RecState::Idle || mode == mode_) return;
    mode_ = mode;
    cfg_.captureMode = mode;
    listScroll_ = 0.0f;
    hover_ = Hit{};
    // Refresh when switching views so newly opened games/apps show up without a manual reload.
    RefreshSources();
    Persist();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::SetStatus(int kind, const std::wstring& title, const std::wstring& sub, uint64_t durationMs) {
    statusKind_ = kind;
    statusTitle_ = title;
    statusSub_ = sub;
    statusUntilMs_ = NowMs() + durationMs;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::StartRecording() {
    if (state_ != RecState::Idle) return;
    if (page_ != Page::Record) {
        page_ = Page::Record;
        hover_ = Hit{};
    }
    const SourceItem* sel = SelectedItem();
    if (!sel) {
        SetStatus(2, L"无法开始录制", mode_ == 0 ? L"未找到可录制的显示器" : L"请先选择一个应用窗口", 6000);
        return;
    }
    if (mode_ == 1 && (!IsWindow(sel->hwnd) || !IsWindowVisible(sel->hwnd))) {
        RefreshSources();
        SetStatus(2, L"无法开始录制", L"所选窗口已关闭，请重新选择", 6000);
        return;
    }

    util::EnsureDirectory(cfg_.outputDir);
    const std::wstring base = util::JoinPath(cfg_.outputDir, L"Shunlu_" + util::TimestampForFile());
    std::wstring path = base + L".mp4";
    int suffix = 2;
    while (util::FileExists(path)) {
        path = base + L"_" + std::to_wstring(suffix++) + L".mp4";
    }

    RecordOptions opt;
    opt.isWindow = mode_ == 1;
    opt.hwnd = sel->hwnd;
    opt.hmon = sel->hmon;
    opt.fps = cfg_.fps;
    opt.quality = cfg_.quality;
    opt.resolution = cfg_.resolution;
    opt.recordAudio = cfg_.recordAudio;
    opt.showCursor = cfg_.showCursor;
    opt.outputPath = path;

    state_ = RecState::Starting;
    statusKind_ = 0;
    pendingAutoReason_.clear();
    lastSavedPath_.clear();
    hover_ = Hit{};
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);

    std::wstring err;
    const bool ok = recorder_.Start(opt, err);
    if (!ok) {
        state_ = RecState::Idle;
        SetStatus(2, L"无法开始录制", err.empty() ? L"未知错误" : err, 10000);
        return;
    }
    state_ = RecState::Recording;
    lastTitleSec_ = -1;
    lastRecPaintMs_ = 0;
    runningSinceMs_ = NowMs();
    SetWindowTextW(hwnd_, L"● 正在录制 00:00 — 瞬录 Shunlu");
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (cfg_.minimizeOnStart) {
        ShowWindow(hwnd_, SW_MINIMIZE);
    }
}

void App::StopRecordingAsync() {
    if (state_ != RecState::Recording) return;
    state_ = RecState::Stopping;
    hover_ = Hit{};
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
    std::thread([this]() {
        recorder_.Stop();
        if (hwnd_) PostMessageW(hwnd_, kMsgRecorderStopped, 0, 0);
    }).detach();
}

void App::OnHotkey() {
    if (state_ == RecState::Idle) {
        StartRecording();
    } else if (state_ == RecState::Recording) {
        pendingAutoReason_.clear();
        StopRecordingAsync();
    }
}

void App::OnRecorderStopped() {
    if (state_ != RecState::Stopping) return;
    state_ = RecState::Idle;
    const std::wstring path = recorder_.LastPath();
    const uint64_t size = recorder_.LastFileSize();
    const std::wstring err = recorder_.LastError();
    const std::wstring anote = recorder_.AudioNote();
    lastSavedPath_ = path;
    SetWindowTextW(hwnd_, L"瞬录 Shunlu · 高性能游戏录制");

    if (size == 0) {
        SetStatus(2, L"保存失败", err.empty() ? L"录制文件没有写入任何数据" : err, 12000);
    } else if (!err.empty()) {
        SetStatus(2, L"录制中断，已保存可用部分 · " + util::FormatFileSize(size), err, 15000);
    } else {
        std::wstring title, sub;
        if (!pendingAutoReason_.empty()) {
            title = L"已自动停止并保存 · " + util::FormatFileSize(size);
            sub = pendingAutoReason_ + L" · 点击打开文件夹";
        } else {
            title = L"录制完成 · " + util::FormatFileSize(size);
            sub = util::FileNameOf(path) + L" · 点击打开文件夹";
        }
        if (!anote.empty()) sub = anote + L" · 点击打开文件夹";
        SetStatus(1, title, sub, 20000);
    }
    pendingAutoReason_.clear();
    hover_ = Hit{};
    if (uiTestActive_) {
        uiTestActive_ = false;
        const RecordStats st = recorder_.Stats();
        const bool ok = size > 0 && err.empty();
        std::wstring json = L"{\n";
        json += L"  \"ok\": " + std::wstring(ok ? L"true" : L"false") + L",\n";
        json += L"  \"path\": \"" + util::JsonEscape(path) + L"\",\n";
        json += L"  \"sizeBytes\": " + std::to_wstring(size) + L",\n";
        json += L"  \"width\": " + std::to_wstring(st.outW) + L",\n";
        json += L"  \"height\": " + std::to_wstring(st.outH) + L",\n";
        json += L"  \"fps\": " + std::to_wstring(st.fps) + L",\n";
        json += L"  \"bitrate\": " + std::to_wstring(st.bitrate) + L",\n";
        json += L"  \"frames\": " + std::to_wstring(st.frames) + L",\n";
        json += L"  \"audioStream\": " + std::wstring(st.audioStream ? L"true" : L"false") + L",\n";
        json += L"  \"audioNote\": \"" + util::JsonEscape(anote) + L"\",\n";
        json += L"  \"backend\": \"" + util::JsonEscape(recorder_.CaptureBackendName()) + L"\",\n";
        json += L"  \"error\": \"" + util::JsonEscape(err) + L"\"\n";
        json += L"}\n";
        util::SaveUtf8File(uiTestResultPath_, util::WideToUtf8(json));
        DestroyWindow(hwnd_);
        return;
    }
    if (exitAfterStop_) {
        exitAfterStop_ = false;
        DestroyWindow(hwnd_);
        return;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OnTimer() {
    const uint64_t now = NowMs();
    if (state_ == RecState::Recording) {
        if (recorder_.StopRequested()) {
            pendingAutoReason_ = recorder_.StopReason();
            if (pendingAutoReason_.empty()) pendingAutoReason_ = L"录制已停止";
            StopRecordingAsync();
            return;
        }
        if (uiTestActive_ && !uiTestStopRequested_) {
            const RecordStats live = recorder_.Stats();
            if (live.elapsedSec >= uiTestSeconds_) {
                uiTestStopRequested_ = true;
                OnLButtonDown(ScaleInt(894), ScaleInt(614));  // stop click path
                return;
            }
        }
        if (!IsIconic(hwnd_)) {
            const RecordStats stats = recorder_.Stats();
            const int sec = static_cast<int>(stats.elapsedSec);
            if (sec != lastTitleSec_) {
                lastTitleSec_ = sec;
                const std::wstring title = L"● 正在录制 " + util::FormatDuration(stats.elapsedSec) + L" — 瞬录 Shunlu";
                SetWindowTextW(hwnd_, title.c_str());
            }
            if (now - lastRecPaintMs_ >= 140) {
                lastRecPaintMs_ = now;
                if (page_ == Page::Record) InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        return;
    }
    if (state_ == RecState::Idle && statusKind_ != 0 && now >= statusUntilMs_) {
        statusKind_ = 0;
        statusTitle_.clear();
        statusSub_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

App::Hit App::HitTest(float x, float y) const {
    if (kNavRecord.contains(x, y)) return {HitKind::NavRecord, -1};
    if (kNavFiles.contains(x, y)) return {HitKind::NavFiles, -1};
    if (kNavSettings.contains(x, y) && state_ == RecState::Idle) return {HitKind::NavSettings, -1};

    if (page_ == Page::Record) {
        if (kTopFolder.contains(x, y)) return {HitKind::TopFolder, -1};
        if (state_ != RecState::Idle) {
            if (state_ == RecState::Recording && kRecordBtn.contains(x, y)) return {HitKind::RecordBtn, -1};
            return {};
        }
        if (kModeDisplay.contains(x, y)) return {HitKind::ModeDisplay, -1};
        if (kModeWindow.contains(x, y)) return {HitKind::ModeWindow, -1};
        if (kRefresh.contains(x, y)) return {HitKind::Refresh, -1};
        if (kListView.contains(x, y)) {
            const auto& list = mode_ == 0 ? displays_ : windows_;
            const int count = static_cast<int>(list.size());
            if (count > 0) {
                const float localY = y - kItemStartY + listScroll_;
                const int idx = static_cast<int>(std::floor(localY / kItemPitch));
                if (idx >= 0 && idx < count) {
                    const float top = idx * kItemPitch;
                    if (localY >= top && localY <= top + kItemH) return {HitKind::ListItem, idx};
                }
            }
        }
        if (kCursorRow.contains(x, y)) return {HitKind::CursorToggle, -1};
        for (int i = 0; i < 7; ++i) {
            if (ChipRect(kFpsArea, 7, 6.0f, i).contains(x, y)) return {HitKind::Fps, i};
        }
        for (int i = 0; i < 3; ++i) {
            if (ChipRect(kQualityArea, 3, 8.0f, i).contains(x, y)) return {HitKind::Quality, i};
        }
        for (int i = 0; i < 5; ++i) {
            if (ChipRect(kResArea, 5, 6.0f, i).contains(x, y)) return {HitKind::Res, i};
        }
        if (kAudioRow.contains(x, y)) return {HitKind::AudioToggle, -1};
        if (kHotkeyStrip.contains(x, y)) return {HitKind::HotkeyHint, -1};
        if (kActionLeft.contains(x, y)) return {HitKind::ActionStatus, -1};
        if (kRecordBtn.contains(x, y)) return {HitKind::RecordBtn, -1};
        return {};
    }

    // Settings page.
    if (kSettingsBack.contains(x, y)) return {HitKind::SettingsBack, -1};
    if (state_ != RecState::Idle) return {};
    if (kChooseFolder.contains(x, y)) return {HitKind::ChooseFolder, -1};
    if (kOpenFolder.contains(x, y)) return {HitKind::OpenFolder, -1};
    if (kMinimizeRow.contains(x, y)) return {HitKind::MinimizeToggle, -1};
    for (int i = 0; i < 4; ++i) {
        const App::R chip{246.0f + i * 78.0f, 322.0f, 70.0f, 38.0f};
        if (chip.contains(x, y)) return {HitKind::HotkeyChip, i};
    }
    return {};
}

void App::OnMouseMove(int px, int py) {
    const Hit h = HitTest(ToDipX(px), ToDipY(py));
    if (h != hover_) {
        hover_ = h;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void App::OnMouseWheel(int delta, int screenX, int screenY) {
    if (page_ != Page::Record || state_ != RecState::Idle) return;
    const float x = ToDipX(screenX);
    const float y = ToDipY(screenY);
    if (!kListView.contains(x, y)) return;
    const int count = static_cast<int>((mode_ == 0 ? displays_ : windows_).size());
    const float total = count > 0 ? count * kItemPitch - kItemGap : 0.0f;
    const float maxScroll = std::max(0.0f, total - kListView.h);
    if (maxScroll <= 0.0f) return;
    const float steps = static_cast<float>(delta) / static_cast<float>(WHEEL_DELTA);
    listScroll_ = std::clamp(listScroll_ - steps * 3.0f * kItemPitch, 0.0f, maxScroll);
    hover_ = HitTest(ToDipX(screenX), ToDipY(screenY));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OnLButtonDown(int px, int py) {
    const float x = ToDipX(px), y = ToDipY(py);
    const Hit h = HitTest(x, y);
    bool changed = false;
    switch (h.kind) {
        case HitKind::NavRecord:
            if (page_ != Page::Record) {
                page_ = Page::Record;
                hover_ = Hit{};
                changed = true;
            }
            break;
        case HitKind::NavFiles:
            util::OpenFolder(cfg_.outputDir);
            break;
        case HitKind::NavSettings:
            if (state_ == RecState::Idle) {
                page_ = Page::Settings;
                hover_ = Hit{};
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::TopFolder:
        case HitKind::OpenFolder:
            util::OpenFolder(cfg_.outputDir);
            break;
        case HitKind::ModeDisplay:
            SetMode(0);
            break;
        case HitKind::ModeWindow:
            SetMode(1);
            break;
        case HitKind::Refresh:
            RefreshSources();
            break;
        case HitKind::ListItem: {
            const auto& list = mode_ == 0 ? displays_ : windows_;
            if (h.index >= 0 && h.index < static_cast<int>(list.size())) {
                if (mode_ == 0) selectedHmon_ = list[h.index].hmon;
                else selectedHwnd_ = list[h.index].hwnd;
                changed = true;
            }
            break;
        }
        case HitKind::CursorToggle:
            cfg_.showCursor = !cfg_.showCursor;
            Persist();
            changed = true;
            break;
        case HitKind::Fps:
            if (h.index >= 0 && h.index < 7) {
                cfg_.fps = kFpsValues[h.index];
                Persist();
                changed = true;
            }
            break;
        case HitKind::Quality:
            if (h.index >= 0 && h.index < 3) {
                cfg_.quality = h.index;
                Persist();
                changed = true;
            }
            break;
        case HitKind::Res:
            if (h.index >= 0 && h.index < 5) {
                cfg_.resolution = h.index;
                Persist();
                changed = true;
            }
            break;
        case HitKind::AudioToggle:
            cfg_.recordAudio = !cfg_.recordAudio;
            Persist();
            changed = true;
            break;
        case HitKind::HotkeyHint:
            if (state_ == RecState::Idle) {
                page_ = Page::Settings;
                hover_ = Hit{};
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::ActionStatus:
            if (!lastSavedPath_.empty() && util::FileExists(lastSavedPath_)) {
                util::RevealFile(lastSavedPath_);
            }
            break;
        case HitKind::RecordBtn:
            if (state_ == RecState::Idle) {
                StartRecording();
            } else if (state_ == RecState::Recording) {
                pendingAutoReason_.clear();
                StopRecordingAsync();
            }
            break;
        case HitKind::SettingsBack:
            if (state_ == RecState::Idle) {
                page_ = Page::Record;
                hover_ = Hit{};
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case HitKind::ChooseFolder:
            ChooseFolderDialog();
            break;
        case HitKind::MinimizeToggle:
            cfg_.minimizeOnStart = !cfg_.minimizeOnStart;
            Persist();
            changed = true;
            break;
        case HitKind::HotkeyChip:
            if (h.index >= 0 && h.index < 4) ChangeHotkey(h.index);
            break;
        default:
            break;
    }
    if (changed) {
        hover_ = HitTest(x, y);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void App::ChangeHotkey(int index) {
    static const int kVks[4] = {0x77, 0x78, 0x79, 0x7A};
    if (index < 0 || index >= 4) return;
    const int vk = kVks[index];
    const int oldVk = cfg_.hotkeyVk;
    if (vk == oldVk) return;
    UnregisterHotKey(hwnd_, kHotkeyId);
    hotkeyRegistered_ = RegisterHotKey(hwnd_, kHotkeyId, MOD_NOREPEAT, vk) != FALSE;
    if (hotkeyRegistered_) {
        cfg_.hotkeyVk = vk;
        hotkeyError_.clear();
        Persist();
    } else {
        hotkeyError_ = std::wstring(L"热键 ") + HotkeyName(vk) + L" 已被其他程序占用，请选择其他热键";
        hotkeyRegistered_ = RegisterHotKey(hwnd_, kHotkeyId, MOD_NOREPEAT, oldVk) != FALSE;
        if (hotkeyRegistered_) {
            hotkeyError_ += L"（已恢复 " + HotkeyName(oldVk) + L"）";
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::ChooseFolderDialog() {
    if (state_ != RecState::Idle) return;
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || !dialog) {
        SetStatus(2, L"无法打开文件夹选择器", util::FormatHResult(hr), 6000);
        page_ = Page::Record;
        return;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"选择录制保存位置");
    hr = dialog->Show(hwnd_);
    if (SUCCEEDED(hr)) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                cfg_.outputDir = path;
                CoTaskMemFree(path);
                util::EnsureDirectory(cfg_.outputDir);
                Persist();
            }
            item->Release();
        }
    }
    dialog->Release();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OnPaint() {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd_, &ps);
    if (!hdc) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int pw = rc.right - rc.left;
    const int ph = rc.bottom - rc.top;
    if (pw <= 0 || ph <= 0) {
        EndPaint(hwnd_, &ps);
        return;
    }
    if (!backbuffer_ || bufferW_ != pw || bufferH_ != ph) {
        delete backbuffer_;
        backbuffer_ = new Bitmap(pw, ph, PixelFormat32bppPARGB);
        bufferW_ = pw;
        bufferH_ = ph;
    }
    Graphics g(backbuffer_);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const float scale = static_cast<float>(dpi_) / 96.0f;
    g.ScaleTransform(scale, scale);
    g.SetClip(RectF(0, 0, kW, kH), CombineModeReplace);
    RenderScene(g);

    Graphics screen(hdc);
    screen.DrawImage(backbuffer_, 0, 0);
    EndPaint(hwnd_, &ps);
}

void App::RenderScene(Graphics& g) {
    PaintBackground(g);
    PaintSidebar(g);
    if (page_ == Page::Record) PaintRecordPage(g);
    else PaintSettingsPage(g);
}

bool App::RenderUiToPng(const std::wstring& path, int page, float scale) {
    cfg_ = LoadSettings();
    mode_ = cfg_.captureMode == 1 ? 1 : 0;
    displays_ = EnumerateDisplays();
    windows_ = EnumerateWindows(nullptr);
    if (!displays_.empty()) selectedHmon_ = displays_.front().hmon;
    if (!windows_.empty()) selectedHwnd_ = windows_.front().hwnd;
    encoderName_ = Recorder::DetectHardwareEncoder();
    captureSupported_ = Recorder::IsCaptureSupported();
    hotkeyRegistered_ = true;  // visual-only rendering; no window/hotkey is created here
    hotkeyError_.clear();
    page_ = page == 1 ? Page::Settings : Page::Record;
    state_ = RecState::Idle;
    hover_ = Hit{};
    listScroll_ = 0.0f;
    scale = std::clamp(scale, 0.5f, 3.0f);
    const int pw = static_cast<int>(std::lround(kW * scale));
    const int ph = static_cast<int>(std::lround(kH * scale));
    Bitmap bmp(pw, ph, PixelFormat32bppPARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(scale, scale);
    g.SetClip(RectF(0, 0, kW, kH), CombineModeReplace);
    RenderScene(g);
    CLSID clsid{};
    if (GetEncoderClsid(L"image/png", &clsid) < 0) return false;
    return bmp.Save(path.c_str(), &clsid, nullptr) == Ok;
}

void App::PaintBackground(Graphics& g) {
    LinearGradientBrush bg(PointF(0, 0), PointF(kW, kH), Col(0x0B1119), Col(0x090E15));
    g.FillRectangle(&bg, 0.0f, 0.0f, kW, kH);

    // Soft accent glow in the top-right of the content area.
    GraphicsPath glow;
    glow.AddEllipse(720.0f, -210.0f, 520.0f, 430.0f);
    PathGradientBrush pgb(&glow);
    pgb.SetCenterColor(Col(0xFF625B, 20));
    Color surround[1] = {Col(0xFF625B, 0)};
    INT count = 1;
    pgb.SetSurroundColors(surround, &count);
    g.FillPath(&pgb, &glow);
}

void App::PaintSidebar(Graphics& g) {
    LinearGradientBrush side(PointF(0, 0), PointF(0, kH), Col(0x0D141D), Col(0x0A1017));
    g.FillRectangle(&side, 0.0f, 0.0f, 196.0f, kH);
    Pen line(Col(0x1A2636), 1.0f);
    g.DrawLine(&line, 195.5f, 0.0f, 195.5f, kH);

    // Brand mark.
    const App::R logo{22, 22, 38, 38};
    {
        LinearGradientBrush lg(PointF(logo.x, logo.y), PointF(logo.x + logo.w, logo.y + logo.h),
                               Col(0xFF5D5D), Col(0xFF8B4A));
        GraphicsPath path;
        AddRound(path, logo.x, logo.y, logo.w, logo.h, 11.0f);
        g.FillPath(&lg, &path);
        IconBolt(g, App::R{logo.x + 3, logo.y + 2, logo.w - 6, logo.h - 4}, Col(0xFFFFFF));
    }
    T(g, L"瞬录", 70, 18, 100, 28, 20, Col(0xF3F7FB), true);
    T(g, L"SHUNLU RECORDER", 71, 43, 120, 14, 7.4f, Col(0x7C8EA5), true, 0, 0, L"Segoe UI");

    // Navigation.
    const bool idle = state_ == RecState::Idle;
    struct NavDef { App::R r; HitKind kind; const wchar_t* label; int icon; };
    const NavDef navs[3] = {
        {kNavRecord, HitKind::NavRecord, L"录制", 0},
        {kNavFiles, HitKind::NavFiles, L"录制文件", 1},
        {kNavSettings, HitKind::NavSettings, L"设置", 2},
    };
    for (const auto& n : navs) {
        const bool active = (n.kind == HitKind::NavRecord && page_ == Page::Record) ||
                            (n.kind == HitKind::NavSettings && page_ == Page::Settings);
        const bool enabled = n.kind != HitKind::NavSettings || idle;
        const bool hov = enabled && hover_.kind == n.kind;
        if (active) {
            FillRound(g, n.r, 12.0f, Col(0x192536));
            StrokeRound(g, n.r, 12.0f, Col(0x2A4058), 1.0f);
            FillRound(g, App::R{n.r.x + 3, n.r.y + 11, 3, 20}, 1.5f, Col(0xFF625B));
        } else if (hov) {
            FillRound(g, n.r, 12.0f, Col(0x121C28));
        }
        const Color fg = !enabled ? Col(0x4E5E72) : (active ? Col(0xF2F6FB) : (hov ? Col(0xD5E0ED) : Col(0xA5B4C8)));
        const Color ic = !enabled ? Col(0x4E5E72) : (active ? Col(0xFF7C6E) : (hov ? Col(0xCDB8C0) : Col(0x7E90A7)));
        const App::R ir{n.r.x + 16, n.r.y + 11, 20, 20};
        if (n.icon == 0) {
            SolidBrush b(ic);
            g.FillEllipse(&b, ir.x + 4.0f, ir.y + 4.0f, 12.0f, 12.0f);
        } else if (n.icon == 1) {
            IconFolder(g, ir, ic);
        } else {
            IconGear(g, ir, ic, 1.5f);
        }
        T(g, n.label, n.r.x + 48, n.r.y + 9, 108, 24, 12.5f, fg, active);
    }

    // Bottom status card.
    const App::R sc{16, 586, 164, 58};
    FillRound(g, sc, 14.0f, Col(0x0F1722));
    StrokeRound(g, sc, 14.0f, Col(0x1E2C3D), 1.0f);

    Color dotColor = Col(0x44D6A0);
    std::wstring title = L"引擎就绪";
    std::wstring sub = util::GetEncoderShortName(encoderName_);
    if (state_ == RecState::Recording) {
        const RecordStats stats = recorder_.Stats();
        dotColor = Col(0xFF625B);
        title = L"正在录制";
        sub = util::FormatDuration(stats.elapsedSec) + L" · " + std::to_wstring(stats.fps) + L" FPS";
    } else if (state_ == RecState::Starting) {
        dotColor = Col(0xFFC857);
        title = L"正在启动…";
        sub = L"初始化编码器";
    } else if (state_ == RecState::Stopping) {
        dotColor = Col(0xFFC857);
        title = L"正在保存…";
        sub = L"封装 MP4 文件";
    } else if (!captureSupported_) {
        dotColor = Col(0xFFC857);
        title = L"兼容捕获模式";
        sub = L"DXGI / GDI 自动回退";
    }
    const float pulse = state_ == RecState::Recording
                            ? 0.5f + 0.5f * std::sin(static_cast<float>(NowMs() % 1400) / 1400.0f * 6.2831853f)
                            : 0.0f;
    if (state_ == RecState::Recording) {
        SolidBrush halo(Col(0xFF625B, static_cast<BYTE>(35 + pulse * 55)));
        g.FillEllipse(&halo, 28.0f, 599.0f, 14.0f, 14.0f);
    }
    SolidBrush db(dotColor);
    g.FillEllipse(&db, 32.0f, 603.0f, 6.0f, 6.0f);
    T(g, title, 44, 596, 122, 18, 11, Col(0xE8EFF7), true);
    T(g, sub, 30, 618, 138, 16, 9.2f, Col(0x7C8EA4));

    T(g, L"v1.0.0  ·  Windows", 24, 651, 150, 16, 9.2f, Col(0x5D6E84));
}

void App::PaintRecordPage(Graphics& g) {
    const bool locked = state_ != RecState::Idle;
    const bool recording = state_ == RecState::Recording;
    const RecordStats stats = recording ? recorder_.Stats() : RecordStats{};
    const Summary summary = GetSummary();

    // Header.
    T(g, L"开始录制", 222, 24, 420, 40, 26, Col(0xF2F6FB), true);
    T(g, L"高画质 · 高帧率 · 低占用，为游戏录制而生", 222, 64, 520, 18, 10.5f, Col(0x92A4BA));

    // Top-right folder pill.
    {
        const bool hov = hover_.kind == HitKind::TopFolder;
        FillRound(g, kTopFolder, 19.0f, hov ? Col(0x172535) : Col(0x111923));
        StrokeRound(g, kTopFolder, 19.0f, hov ? Col(0x36506E) : Col(0x223247), 1.0f);
        IconFolder(g, App::R{810, 41, 20, 20}, Col(0xFF8071));
        T(g, L"录制文件夹", 838, 39, 120, 24, 11, Col(0xDFE7F0), true);
        IconArrowUpRight(g, App::R{988, 43, 16, 16}, Col(0x8497AD), 1.6f);
    }

    // ---------------- Source card ----------------
    Card(g, kSourceCard, 18.0f);
    T(g, L"录制画面", 244, 120, 200, 26, 14, Col(0xF0F5FA), true);
    {
        const bool hov = !locked && hover_.kind == HitKind::Refresh;
        if (hov) FillRound(g, App::R{536, 120, 32, 32}, 9.0f, Col(0x1A2738));
        IconRefresh(g, App::R{544, 128, 16, 16}, hov ? Col(0xF0F5FA) : (locked ? Col(0x56677C) : Col(0x8FA2B9)), 1.6f);
    }

    // Segmented mode switch.
    FillRound(g, App::R{244, 158, 324, 36}, 10.0f, Col(0x0A1119));
    StrokeRound(g, App::R{244, 158, 324, 36}, 10.0f, Col(0x1A2838), 1.0f);
    {
        const App::R sel0{247, 161, 158, 30};
        const App::R sel1{405, 161, 160, 30};
        if (mode_ == 0) {
            FillRound(g, sel0, 8.0f, Col(0x223248, locked ? 160 : 255));
            StrokeRound(g, sel0, 8.0f, Col(0x36516F, locked ? 140 : 255), 1.0f);
        } else if (!locked && hover_.kind == HitKind::ModeDisplay) {
            FillRound(g, sel0, 8.0f, Col(0x111C29));
        }
        if (mode_ == 1) {
            FillRound(g, sel1, 8.0f, Col(0x223248, locked ? 160 : 255));
            StrokeRound(g, sel1, 8.0f, Col(0x36516F, locked ? 140 : 255), 1.0f);
        } else if (!locked && hover_.kind == HitKind::ModeWindow) {
            FillRound(g, sel1, 8.0f, Col(0x111C29));
        }
        const Color c0 = mode_ == 0 ? Col(0xF2F6FB, locked ? 190 : 255) : Col(0x92A4BA, locked ? 150 : 255);
        const Color c1 = mode_ == 1 ? Col(0xF2F6FB, locked ? 190 : 255) : Col(0x92A4BA, locked ? 150 : 255);
        const Color i0 = mode_ == 0 ? Col(0xFF7C6E, locked ? 160 : 255) : Col(0x71849B, locked ? 150 : 255);
        const Color i1 = mode_ == 1 ? Col(0xFF7C6E, locked ? 160 : 255) : Col(0x71849B, locked ? 150 : 255);
        IconMonitor(g, App::R{291, 167, 18, 18}, i0, 1.5f);
        T(g, L"显示器", 316, 163, 80, 26, 11.5f, c0, mode_ == 0);
        IconWindow(g, App::R{450, 167, 18, 18}, i1, 1.5f);
        T(g, L"应用窗口", 475, 163, 90, 26, 11.5f, c1, mode_ == 1);
    }

    // Source list.
    const auto& list = mode_ == 0 ? displays_ : windows_;
    const int count = static_cast<int>(list.size());
    const float total = count > 0 ? count * kItemPitch - kItemGap : 0.0f;
    const float maxScroll = std::max(0.0f, total - kListView.h);
    g.SetClip(RectF(kListView.x, kListView.y, kListView.w, kListView.h), CombineModeReplace);
    if (count == 0) {
        const Color muted = Col(0x66798F);
        if (mode_ == 0) IconMonitor(g, App::R{382, 288, 48, 48}, muted, 1.8f);
        else IconWindow(g, App::R{382, 288, 48, 48}, muted, 1.8f);
        T(g, mode_ == 0 ? L"未找到可用的显示器" : L"没有可录制的窗口", 258, 350, 296, 26, 12.5f, Col(0xB5C3D5), true, 1);
        T(g, mode_ == 0 ? L"请检查显示器连接后重试" : L"先打开游戏或应用，再点击右上角刷新",
          268, 378, 276, 22, 10, muted, false, 1);
    }
    for (int i = 0; i < count; ++i) {
        const float y = ItemY(i, listScroll_);
        if (y + kItemH < kListView.y - 2 || y > kListView.y + kListView.h + 2) continue;
        const SourceItem& item = list[i];
        const bool selected = mode_ == 0 ? (item.hmon == selectedHmon_) : (item.hwnd == selectedHwnd_);
        const bool hov = !locked && hover_.kind == HitKind::ListItem && hover_.index == i;
        const App::R r{kItemX, y, kItemW, kItemH};
        if (selected) {
            FillRound(g, r, 12.0f, Col(0x1A283B, locked ? 220 : 255));
            StrokeRound(g, r, 12.0f, Col(0xFF625B, locked ? 105 : 205), 1.4f);
        } else {
            FillRound(g, r, 12.0f, hov ? Col(0x142030) : Col(0x0D151F));
            StrokeRound(g, r, 12.0f, hov ? Col(0x2C4159) : Col(0x1C2A3A), 1.0f);
        }
        const App::R tile{r.x + 12, r.y + 14, 36, 36};
        FillRound(g, tile, 10.0f, selected ? Col(0x2C2230) : Col(0x1A2635));
        const App::R ir{tile.x + 8, tile.y + 8, 20, 20};
        const Color ic = selected ? Col(0xFF8778, locked ? 170 : 255) : Col(0x93A8C0, locked ? 160 : 255);
        if (item.kind == SourceKind::Display) IconMonitor(g, ir, ic, 1.5f);
        else IconWindow(g, ir, ic, 1.5f);
        T(g, item.title, r.x + 60, r.y + 9, 224, 22, 12.2f, selected ? Col(0xF4F7FB) : Col(0xDCE5EF), selected, 0, 1);
        T(g, item.subtitle, r.x + 60, r.y + 31, 240, 18, 9.4f, selected ? Col(0x9FB3CA) : Col(0x7F92A8), false, 0, 1);
        if (selected) {
            SolidBrush cb(Col(0xFF625B, locked ? 150 : 255));
            g.FillEllipse(&cb, r.x + kItemW - 31.0f, r.y + 23.0f, 18.0f, 18.0f);
            IconCheck(g, App::R{r.x + kItemW - 28, r.y + 26, 12, 12}, Col(0xFFFFFF, locked ? 190 : 255), 1.8f);
        }
    }
    g.ResetClip();
    if (maxScroll > 0.0f) {
        const float trackX = 571.5f, trackY = kListView.y + 2, trackH = kListView.h - 4;
        const float thumbH = std::max(28.0f, trackH * kListView.h / total);
        const float thumbY = trackY + (maxScroll > 0 ? (listScroll_ / maxScroll) * (trackH - thumbH) : 0.0f);
        FillRound(g, App::R{trackX, thumbY, 4, thumbH}, 2.0f, Col(0x31445B));
    }

    // Capture cursor checkbox.
    {
        const bool hov = !locked && hover_.kind == HitKind::CursorToggle;
        const App::R box{246, 518, 18, 18};
        if (cfg_.showCursor) {
            FillRound(g, box, 5.0f, Col(0xFF625B, locked ? 145 : 255));
            IconCheck(g, App::R{248.5f, 520.5f, 13, 13}, Col(0xFFFFFF, locked ? 180 : 255), 1.8f);
        } else {
            FillRound(g, box, 5.0f, Col(0x0C141D));
            StrokeRound(g, box, 5.0f, hov ? Col(0xFF8578) : Col(0x40546B), 1.2f);
        }
        T(g, L"捕获鼠标指针", 274, 513, 210, 28, 11, locked ? Col(0x67788D) : Col(0xB7C5D7));
    }

    // ---------------- Parameter card ----------------
    Card(g, kParamCard, 18.0f);
    T(g, L"录制参数", 628, 120, 200, 26, 14, Col(0xF0F5FA), true);

    // FPS.
    T(g, L"帧率", 628, 149, 120, 20, 11, Col(0x9EAEC2));
    T(g, L"越高越流畅", 828, 149, 166, 20, 9.4f, Col(0x63768D), false, 2);
    for (int i = 0; i < 7; ++i) {
        const App::R r = ChipRect(kFpsArea, 7, 6.0f, i);
        const bool sel = cfg_.fps == kFpsValues[i];
        const bool hov = !locked && hover_.kind == HitKind::Fps && hover_.index == i;
        if (sel) {
            FillRound(g, r, 10.0f, Col(0xFF625B, locked ? 22 : 34));
            StrokeRound(g, r, 10.0f, Col(0xFF625B, locked ? 85 : 200), 1.2f);
        } else {
            FillRound(g, r, 10.0f, Col(0x0C141D));
            StrokeRound(g, r, 10.0f, hov ? Col(0x3B5472) : Col(0x1F2D3F), 1.0f);
        }
        const Color tc = sel ? Col(0xFFDAD5, locked ? 150 : 255) : (locked ? Col(0x5D6E82) : Col(0xA9B8CB));
        T(g, kFpsLabels[i], r.x, r.y + 1, r.w, r.h - 2, 13.0f, tc, sel, 1, 0, L"Bahnschrift");
    }

    // Quality.
    T(g, L"画质", 628, 225, 120, 20, 11, Col(0x9EAEC2));
    if (summary.valid) {
        T(g, L"约 " + util::FormatMbps(summary.bitrate), 800, 225, 194, 20, 10, Col(0xFF9C8F), true, 2);
    } else {
        T(g, L"—", 800, 225, 194, 20, 10, Col(0x63768D), false, 2);
    }
    for (int i = 0; i < 3; ++i) {
        const App::R r = ChipRect(kQualityArea, 3, 8.0f, i);
        const bool sel = cfg_.quality == i;
        const bool hov = !locked && hover_.kind == HitKind::Quality && hover_.index == i;
        if (sel) {
            FillRound(g, r, 10.0f, Col(0xFF625B, locked ? 22 : 34));
            StrokeRound(g, r, 10.0f, Col(0xFF625B, locked ? 85 : 200), 1.2f);
        } else {
            FillRound(g, r, 10.0f, Col(0x0C141D));
            StrokeRound(g, r, 10.0f, hov ? Col(0x3B5472) : Col(0x1F2D3F), 1.0f);
        }
        const Color tc = sel ? Col(0xFFDAD5, locked ? 150 : 255) : (locked ? Col(0x5D6E82) : Col(0xA9B8CB));
        T(g, kQualityLabels[i], r.x, r.y + 1, r.w, r.h - 2, 11.6f, tc, sel, 1);
    }

    // Resolution.
    T(g, L"输出分辨率", 628, 301, 120, 20, 11, Col(0x9EAEC2));
    if (summary.valid) {
        const std::wstring dims = std::to_wstring(summary.outW) + L" × " + std::to_wstring(summary.outH);
        T(g, dims, 790, 301, 204, 20, 10.4f, Col(0xA5B4C8), false, 2, 0, L"Segoe UI");
    } else {
        T(g, L"—", 790, 301, 204, 20, 10.4f, Col(0x63768D), false, 2);
    }
    for (int i = 0; i < 5; ++i) {
        const App::R r = ChipRect(kResArea, 5, 6.0f, i);
        const bool sel = cfg_.resolution == i;
        const bool hov = !locked && hover_.kind == HitKind::Res && hover_.index == i;
        if (sel) {
            FillRound(g, r, 10.0f, Col(0xFF625B, locked ? 22 : 34));
            StrokeRound(g, r, 10.0f, Col(0xFF625B, locked ? 85 : 200), 1.2f);
        } else {
            FillRound(g, r, 10.0f, Col(0x0C141D));
            StrokeRound(g, r, 10.0f, hov ? Col(0x3B5472) : Col(0x1F2D3F), 1.0f);
        }
        const Color tc = sel ? Col(0xFFDAD5, locked ? 150 : 255) : (locked ? Col(0x5D6E82) : Col(0xA9B8CB));
        T(g, kResLabels[i], r.x, r.y + 1, r.w, r.h - 2, 11.2f, tc, sel, 1);
    }

    // System sound row.
    {
        const bool hov = !locked && hover_.kind == HitKind::AudioToggle;
        FillRound(g, kAudioRow, 14.0f, Col(0x0D1620));
        StrokeRound(g, kAudioRow, 14.0f, hov ? Col(0x3B5370) : Col(0x203044), 1.0f);
        FillRound(g, App::R{642, 396, 40, 40}, 10.0f, Col(0x1A2636));
        IconSpeaker(g, App::R{651, 405, 22, 22}, cfg_.recordAudio ? Col(0xFF8778, locked ? 170 : 255) : Col(0x72859C), 1.6f);
        T(g, L"录制电脑声音", 694, 386, 220, 24, 12, Col(0xE9F0F7, locked ? 185 : 255), true);
        std::wstring sub;
        if (recording) {
            if (!cfg_.recordAudio) sub = L"未启用系统声音";
            else if (stats.audioFailed) sub = L"系统声音已中断";
            else if (!stats.audioNote.empty()) sub = stats.audioNote;
            else sub = L"正在捕获系统声音";
        } else if (cfg_.recordAudio) {
            sub = L"WASAPI 回环 · 捕获系统正在播放的声音";
        } else {
            sub = L"已关闭 · 视频将不包含系统声音";
        }
        T(g, sub, 694, 410, 248, 18, 9.3f, Col(0x7F93AA, locked ? 180 : 255), false, 0, 1);
        if (recording && cfg_.recordAudio && stats.audioStream && !stats.audioFailed) {
            const float level = std::sqrt(std::clamp(stats.audioPeak, 0.0f, 1.0f));
            const float t = static_cast<float>(NowMs() % 2000) / 2000.0f * 6.2831853f;
            for (int i = 0; i < 10; ++i) {
                const float wobble = 0.55f + 0.45f * std::sin(t + i * 0.9f) * std::sin(t * 0.6f + i * 0.37f);
                const float h = 3.0f + 13.0f * level * std::clamp(wobble, 0.15f, 1.0f);
                FillRound(g, App::R{866.0f + i * 6.0f, 420.0f - h * 0.5f, 3.0f, h}, 1.5f, Col(0xFF8175, 210));
            }
        }
        DrawToggle(g, kAudioToggle, cfg_.recordAudio, hov, !locked);
    }

    // Hotkey strip.
    {
        const bool hov = !locked && hover_.kind == HitKind::HotkeyHint;
        FillRound(g, kHotkeyStrip, 14.0f, hov ? Col(0x162331) : Col(0x111A25));
        StrokeRound(g, kHotkeyStrip, 14.0f, hov ? Col(0x2F4661) : Col(0x1F2E40), 1.0f);
        const App::R key{620, 521, 44, 26};
        FillRound(g, key, 7.0f, Col(0x1B293B));
        StrokeRound(g, key, 7.0f, Col(0x344A64), 1.0f);
        T(g, HotkeyName(cfg_.hotkeyVk), key.x, key.y, key.w, key.h, 11.2f, Col(0xF2F6FB), true, 1, 0, L"Segoe UI");
        T(g, L"随时开始 / 停止录制", 676, 512, 230, 42, 11, Col(0xAFC0D3));
        T(g, L"全局热键", 850, 512, 144, 42, 9.4f, Col(0x697C93), false, 2);
    }

    // ---------------- Action bar ----------------
    {
        GraphicsPath path;
        AddRound(path, kActionBar.x, kActionBar.y, kActionBar.w, kActionBar.h, 18.0f);
        LinearGradientBrush lg(PointF(kActionBar.x, kActionBar.y), PointF(kActionBar.x + kActionBar.w, kActionBar.y + kActionBar.h),
                               Col(0x141F2C), Col(0x0F1721));
        g.FillPath(&lg, &path);
        StrokeRound(g, kActionBar, 18.0f,
                    (!locked && hover_.kind == HitKind::ActionStatus && !lastSavedPath_.empty()) ? Col(0x2A415A) : Col(0x24374D), 1.0f);
    }

    if (state_ == RecState::Starting || state_ == RecState::Stopping) {
        const bool starting = state_ == RecState::Starting;
        FillRound(g, App::R{246, 595, 38, 38}, 19.0f, Col(0x2C2A1E));
        IconClock(g, 265.0f, 614.0f, 8.5f, Col(0xFFC857), 1.8f);
        T(g, starting ? L"正在准备录制…" : L"正在保存视频…", 296, 584, 470, 24, 13.5f, Col(0xEEF4FA), true);
        T(g, starting ? L"初始化 GPU 编码器、画面捕获与系统声音" : L"封装 MP4 并写入系统声音，请稍候",
          296, 607, 480, 22, 10.5f, Col(0x8EA1B8));
    } else if (state_ == RecState::Recording) {
        const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(NowMs() % 1200) / 1200.0f * 6.2831853f);
        FillRound(g, App::R{246, 595, 38, 38}, 19.0f, Col(0x3B1D22, 220));
        StrokeRound(g, App::R{246, 595, 38, 38}, 19.0f, Col(0xFF625B, static_cast<BYTE>(90 + pulse * 110)), 1.6f);
        SolidBrush rb(Col(0xFF625B));
        const float d = 8.0f + pulse * 2.0f;
        g.FillEllipse(&rb, 265.0f - d * 0.5f, 614.0f - d * 0.5f, d, d);
        T(g, util::FormatDuration(stats.elapsedSec), 296, 581, 320, 33, 24, Col(0xF5F8FC), true, 0, 0, L"Bahnschrift");
        std::wstring sub = std::to_wstring(stats.outW) + L" × " + std::to_wstring(stats.outH) + L" · " +
                           std::to_wstring(stats.fps) + L" FPS · " + kQualityNames[std::clamp(cfg_.quality, 0, 2)] +
                           L" · " + util::FormatMbps(stats.bitrate);
        if (!cfg_.recordAudio) sub += L" · 无系统声音";
        else if (stats.audioFailed) sub += L" · 系统声音中断";
        else if (!stats.audioNote.empty()) sub += L" · 仅画面";
        T(g, sub, 296, 612, 482, 22, 10.5f, Col(0x90A3BA), false, 0, 1);
    } else {
        // Idle: ready or the last status message.
        int kind = statusKind_;
        std::wstring title, sub;
        if (kind == 0) {
            kind = 0;
            title = L"准备就绪";
            sub = SummaryText(summary);
            if (cfg_.recordAudio) sub += L" · 系统声音";
            else sub += L" · 无系统声音";
        } else {
            title = statusTitle_;
            sub = statusSub_;
        }
        Color bg = Col(0x143128), fg = Col(0x48D9A2);
        if (kind == 1) { bg = Col(0x143128); fg = Col(0x48D9A2); }
        else if (kind == 2) { bg = Col(0x371F24); fg = Col(0xFF877B); }
        else if (kind == 3) { bg = Col(0x1A2D44); fg = Col(0x7FB8FF); }
        FillRound(g, App::R{246, 595, 38, 38}, 19.0f, bg);
        if (kind == 2) {
            Pen p(fg, 2.0f);
            p.SetStartCap(LineCapRound);
            p.SetEndCap(LineCapRound);
            g.DrawLine(&p, 265.0f, 605.3f, 265.0f, 615.0f);
            SolidBrush b(fg);
            g.FillEllipse(&b, 263.7f, 619.0f, 2.6f, 2.6f);
        } else if (kind == 3) {
            Pen p(fg, 1.8f);
            p.SetStartCap(LineCapRound);
            p.SetEndCap(LineCapRound);
            g.DrawEllipse(&p, 258.0f, 607.0f, 14.0f, 14.0f);
            g.DrawLine(&p, 265.0f, 609.5f, 265.0f, 615.0f);
            SolidBrush b(fg);
            g.FillEllipse(&b, 264.0f, 616.2f, 2.0f, 2.0f);
        } else {
            IconCheck(g, App::R{257.0f, 604.5f, 16.0f, 16.0f}, fg, 2.2f);
        }
        T(g, title, 296, 583, 478, 25, 13.5f, Col(0xF0F5FA), true, 0, 1);
        T(g, sub, 296, 607, 482, 22, 10.5f, Col(0x90A3BA), false, 0, 1);
    }

    // Record / stop button.
    {
        const bool hov = hover_.kind == HitKind::RecordBtn;
        if (state_ == RecState::Idle) {
            const bool enabled = summary.valid;
            if (enabled) {
                if (hov) FillRound(g, App::R{kRecordBtn.x - 3, kRecordBtn.y - 3, kRecordBtn.w + 6, kRecordBtn.h + 6}, 30.0f, Col(0xFF625B, 28));
                GraphicsPath path;
                AddRound(path, kRecordBtn.x, kRecordBtn.y, kRecordBtn.w, kRecordBtn.h, 27.0f);
                LinearGradientBrush lg(PointF(kRecordBtn.x, kRecordBtn.y), PointF(kRecordBtn.x + kRecordBtn.w, kRecordBtn.y + kRecordBtn.h),
                                       hov ? Col(0xFF6B62) : Col(0xFF5F5B), hov ? Col(0xFF9653) : Col(0xFF8A49));
                g.FillPath(&lg, &path);
                const std::wstring label = L"开始录制";
                const float tw = Measure(g, label, 14.5f, true);
                const float group = 11.0f + 10.0f + tw;
                const float x0 = kRecordBtn.x + (kRecordBtn.w - group) * 0.5f;
                SolidBrush wb(Col(0xFFFFFF));
                g.FillEllipse(&wb, x0, kRecordBtn.y + kRecordBtn.h * 0.5f - 5.5f, 11.0f, 11.0f);
                T(g, label, x0 + 21.0f, kRecordBtn.y, tw + 12.0f, kRecordBtn.h, 14.5f, Col(0xFFFFFF), true);
            } else {
                FillRound(g, kRecordBtn, 27.0f, Col(0x1C2734));
                StrokeRound(g, kRecordBtn, 27.0f, Col(0x2A3B4E), 1.0f);
                const std::wstring label = L"开始录制";
                const float tw = Measure(g, label, 14.5f, true);
                const float group = 11.0f + 10.0f + tw;
                const float x0 = kRecordBtn.x + (kRecordBtn.w - group) * 0.5f;
                SolidBrush db(Col(0x66788D));
                g.FillEllipse(&db, x0, kRecordBtn.y + kRecordBtn.h * 0.5f - 5.5f, 11.0f, 11.0f);
                T(g, label, x0 + 21.0f, kRecordBtn.y, tw + 12.0f, kRecordBtn.h, 14.5f, Col(0x71839A), true);
            }
        } else if (state_ == RecState::Recording) {
            FillRound(g, kRecordBtn, 27.0f, hov ? Col(0x351D23) : Col(0x26181D));
            StrokeRound(g, kRecordBtn, 27.0f, Col(0xFF625B, hov ? 245 : 205), 1.4f);
            const std::wstring label = L"停止录制";
            const float tw = Measure(g, label, 14.5f, true);
            const float group = 11.0f + 10.0f + tw;
            const float x0 = kRecordBtn.x + (kRecordBtn.w - group) * 0.5f;
            FillRound(g, App::R{x0, kRecordBtn.y + kRecordBtn.h * 0.5f - 5.5f, 11, 11}, 2.5f, Col(0xFF6C62));
            T(g, label, x0 + 21.0f, kRecordBtn.y, tw + 12.0f, kRecordBtn.h, 14.5f, Col(0xFFE3DF), true);
        } else {
            FillRound(g, kRecordBtn, 27.0f, Col(0x1B2633));
            StrokeRound(g, kRecordBtn, 27.0f, Col(0x2A3C50), 1.0f);
            const std::wstring label = state_ == RecState::Starting ? L"正在启动…" : L"正在保存…";
            T(g, label, kRecordBtn.x, kRecordBtn.y, kRecordBtn.w, kRecordBtn.h, 13.5f, Col(0x93A6BD), true, 1);
        }
    }
}

void App::PaintSettingsPage(Graphics& g) {
    T(g, L"设置", 222, 24, 400, 40, 26, Col(0xF2F6FB), true);
    T(g, L"保存位置、全局热键与录制引擎", 222, 64, 520, 18, 10.5f, Col(0x92A4BA));

    {
        const bool hov = hover_.kind == HitKind::SettingsBack;
        FillRound(g, kSettingsBack, 19.0f, hov ? Col(0x1B2A3B) : Col(0x111A25));
        StrokeRound(g, kSettingsBack, 19.0f, hov ? Col(0x36506E) : Col(0x223247), 1.0f);
        IconChevronLeft(g, App::R{897, 45, 14, 16}, Col(0xAFBED1), 1.8f);
        T(g, L"返回录制", 916, 39, 92, 28, 11.5f, Col(0xDDE6F0), true);
    }

    Card(g, kSettingsCard, 18.0f);

    auto section = [&](float y, const wchar_t* text) {
        FillRound(g, App::R{246, y + 4, 3, 12}, 1.5f, Col(0xFF625B));
        T(g, text, 258, y, 320, 20, 11.5f, Col(0xCFDAE8), true);
    };
    auto divider = [&](float y) {
        Pen pen(Col(0x1B2A3B), 1.0f);
        g.DrawLine(&pen, 246.0f, y, 992.0f, y);
    };

    // Save location.
    section(126, L"保存位置");
    FillRound(g, kPathBox, 10.0f, Col(0x0C141D));
    StrokeRound(g, kPathBox, 10.0f, Col(0x1F2F43), 1.0f);
    IconFolder(g, App::R{260, 166, 18, 18}, Col(0xFF8071));
    T(g, cfg_.outputDir, 286, 160, 492, 30, 10.5f, Col(0xB6C5D7), false, 0, 2, L"Microsoft YaHei UI");
    {
        const bool hov = hover_.kind == HitKind::ChooseFolder;
        FillRound(g, kChooseFolder, 10.0f, hov ? Col(0x22374F) : Col(0x1A2B3F));
        StrokeRound(g, kChooseFolder, 10.0f, hov ? Col(0x3D5E82) : Col(0x2B4560), 1.0f);
        T(g, L"更改文件夹", kChooseFolder.x, kChooseFolder.y, kChooseFolder.w, kChooseFolder.h, 10.8f, Col(0xE0E9F3), true, 1);
    }
    {
        const bool hov = hover_.kind == HitKind::OpenFolder;
        FillRound(g, kOpenFolder, 10.0f, hov ? Col(0x172535) : Col(0x0F1822));
        StrokeRound(g, kOpenFolder, 10.0f, hov ? Col(0x34506F) : Col(0x24374E), 1.0f);
        T(g, L"打开", kOpenFolder.x, kOpenFolder.y, kOpenFolder.w, kOpenFolder.h, 10.8f, Col(0xC4D2E2), true, 1);
    }
    divider(214);

    // Minimize on start.
    {
        const bool hov = hover_.kind == HitKind::MinimizeToggle;
        if (hov) FillRound(g, kMinimizeRow, 12.0f, Col(0x111C29, 190));
        T(g, L"开始录制时最小化窗口", 258, 222, 600, 24, 12, Col(0xE8EFF7), true);
        T(g, L"开始后自动最小化，游戏中按全局热键即可停止并保存", 258, 245, 660, 18, 10, Col(0x7F92A8));
        DrawToggle(g, kMinToggle, cfg_.minimizeOnStart, hov, true);
    }
    divider(284);

    // Global hotkey.
    section(296, L"全局热键");
    T(g, L"窗口最小化或全屏游戏时同样生效", 690, 296, 302, 20, 9.8f, Col(0x697C93), false, 2);
    for (int i = 0; i < 4; ++i) {
        const App::R chip{246.0f + i * 78.0f, 322.0f, 70.0f, 38.0f};
        const bool sel = cfg_.hotkeyVk == 0x77 + i;
        const bool hov = hover_.kind == HitKind::HotkeyChip && hover_.index == i;
        if (sel) {
            FillRound(g, chip, 10.0f, Col(0xFF625B, 34));
            StrokeRound(g, chip, 10.0f, Col(0xFF625B, 200), 1.2f);
        } else {
            FillRound(g, chip, 10.0f, hov ? Col(0x142131) : Col(0x0C141D));
            StrokeRound(g, chip, 10.0f, hov ? Col(0x3B5472) : Col(0x1F2D3F), 1.0f);
        }
        T(g, kHotkeyLabels[i], chip.x, chip.y + 1, chip.w, chip.h - 2, 12.5f,
          sel ? Col(0xFFDAD5) : Col(0xA9B8CB), sel, 1, 0, L"Segoe UI");
    }
    if (hotkeyRegistered_) {
        T(g, HotkeyName(cfg_.hotkeyVk) + L" 已启用 · 随时开始或停止录制", 246, 366, 650, 18, 10, Col(0x4FD3A2), true);
    } else {
        T(g, hotkeyError_.empty() ? L"热键不可用，请选择其他按键" : hotkeyError_, 246, 366, 746, 18, 10,
          Col(0xFF877B), true, 0, 1);
    }
    divider(392);

    // Engine info.
    section(404, L"录制引擎");
    {
        const std::wstring enc = encoderName_.empty()
                                     ? L"未检测到硬件编码器 · Media Foundation 自动选择"
                                     : encoderName_ + L" · 硬件加速优先";
        const std::pair<const wchar_t*, std::wstring> rows[5] = {
            {L"硬件编码器", enc},
            {L"画面捕获", L"WGC 优先 · 自动回退 DXGI 桌面复制 / GDI（兼容远程会话）"},
            {L"系统声音", L"WASAPI Loopback · 48 kHz 立体声 · AAC 256 kbps"},
            {L"输出格式", L"MP4 · H.264 High Profile · 4–160 Mbps"},
            {L"色彩与帧率", L"SDR · Rec.709 · 支持 30 / 60 / 90 / 120 / 144 / 165 / 240 FPS"},
        };
        float y = 428.0f;
        for (const auto& row : rows) {
            T(g, row.first, 246, y, 110, 22, 10.4f, Col(0x71859C));
            T(g, row.second, 360, y, 632, 22, 10.4f, Col(0xB8C7D8), false, 0, 1);
            y += 27.0f;
        }
    }
    T(g, L"所有画面与声音均在本机处理，不会上传到任何服务器。", 246, 586, 740, 18, 9.4f, Col(0x63768C));
}
