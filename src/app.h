#pragma once

#include "common.h"
#include "recorder.h"
#include "settings.h"
#include "sources.h"

#include <string>
#include <vector>

namespace Gdiplus {
class Graphics;
class Bitmap;
}  // namespace Gdiplus

class App {
public:
    struct R {
        float x = 0, y = 0, w = 0, h = 0;
        bool contains(float px, float py) const {
            return px >= x && px < x + w && py >= y && py < y + h;
        }
    };

    App();
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    bool Create(HINSTANCE instance, int showCmd);
    int Run();
    // Renders the UI off-screen to a PNG (used by --screenshot and for documentation).
    bool RenderUiToPng(const std::wstring& path, int page, float scale);
    // Drives the real window through a start-click -> record -> stop-click cycle (for --uitest).
    void RunUiSelfTest(const std::wstring& outputDir, double seconds);

private:
    enum class HitKind {
        None, NavRecord, NavFiles, NavSettings, TopFolder, ModeDisplay, ModeWindow, Refresh,
        ListItem, CursorToggle, Fps, Quality, Res, AudioToggle, RecordBtn, ActionStatus,
        SettingsBack, ChooseFolder, OpenFolder, MinimizeToggle, HotkeyChip, HotkeyHint
    };

    struct Hit {
        HitKind kind = HitKind::None;
        int index = -1;
        bool operator==(const Hit& o) const { return kind == o.kind && index == o.index; }
        bool operator!=(const Hit& o) const { return !(*this == o); }
    };

    enum class RecState { Idle, Starting, Recording, Stopping };
    enum class Page { Record, Settings };

    struct Summary {
        bool valid = false;
        int outW = 0;
        int outH = 0;
        uint32_t bitrate = 0;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

    void OnPaint();
    void OnMouseMove(int px, int py);
    void OnLButtonDown(int px, int py);
    void OnMouseWheel(int delta, int screenX, int screenY);
    void OnTimer();
    void OnHotkey();
    void OnRecorderStopped();
    void OnDestroy();

    void RefreshSources();
    void SetMode(int mode);
    void StartRecording();
    void StopRecordingAsync();
    void ChangeHotkey(int index);
    void ChooseFolderDialog();
    void Persist() const;
    void SetStatus(int kind, const std::wstring& title, const std::wstring& sub, uint64_t durationMs);

    const SourceItem* SelectedItem() const;
    Summary GetSummary() const;
    std::wstring SummaryText(const Summary& s) const;
    Hit HitTest(float x, float y) const;
    float ToDipX(int px) const { return px * 96.0f / static_cast<float>(dpi_); }
    float ToDipY(int py) const { return py * 96.0f / static_cast<float>(dpi_); }
    int ScaleInt(int dip) const { return MulDiv(dip, static_cast<int>(dpi_), 96); }

    void PaintBackground(Gdiplus::Graphics& g);
    void PaintSidebar(Gdiplus::Graphics& g);
    void PaintRecordPage(Gdiplus::Graphics& g);
    void PaintSettingsPage(Gdiplus::Graphics& g);
    void RenderScene(Gdiplus::Graphics& g);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    Gdiplus::Bitmap* backbuffer_ = nullptr;
    int bufferW_ = 0;
    int bufferH_ = 0;

    AppSettings cfg_;
    Page page_ = Page::Record;
    RecState state_ = RecState::Idle;
    int mode_ = 0;
    std::vector<SourceItem> displays_;
    std::vector<SourceItem> windows_;
    HMONITOR selectedHmon_ = nullptr;
    HWND selectedHwnd_ = nullptr;
    float listScroll_ = 0.0f;
    Hit hover_{};
    bool mouseTracking_ = false;

    Recorder recorder_;
    std::wstring encoderName_;
    std::wstring hotkeyError_;
    bool hotkeyRegistered_ = false;
    bool captureSupported_ = false;
    bool exitAfterStop_ = false;
    bool trackingLeave_ = false;

    // Status shown in the bottom action bar while idle.
    int statusKind_ = 0;  // 0 ready, 1 success, 2 error, 3 info
    std::wstring statusTitle_;
    std::wstring statusSub_;
    uint64_t statusUntilMs_ = 0;
    std::wstring lastSavedPath_;
    std::wstring pendingAutoReason_;

    uint64_t lastRecPaintMs_ = 0;
    int lastTitleSec_ = -1;
    uint64_t runningSinceMs_ = 0;

    bool uiTestMode_ = false;
    bool uiTestActive_ = false;
    bool uiTestStopRequested_ = false;
    double uiTestSeconds_ = 3.0;
    std::wstring uiTestResultPath_;
};
