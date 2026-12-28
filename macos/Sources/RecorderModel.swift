import Foundation
import AppKit
import Combine
import CoreGraphics
import ScreenCaptureKit

@MainActor
final class RecorderModel: ObservableObject {
    // MARK: - Persistent settings

    @Published var targetKind: Int = 0 {
        didSet {
            UserDefaults.standard.set(targetKind, forKey: "targetKind")
            if oldValue != targetKind { refreshSources() }
        }
    }
    @Published var fps: Int = 60 {
        didSet { UserDefaults.standard.set(fps, forKey: "fps") }
    }
    @Published var quality: Int = 1 {
        didSet { UserDefaults.standard.set(quality, forKey: "quality") }
    }
    @Published var resolution: Int = 0 {
        didSet { UserDefaults.standard.set(resolution, forKey: "resolution") }
    }
    @Published var recordAudio: Bool = true {
        didSet { UserDefaults.standard.set(recordAudio, forKey: "recordAudio") }
    }
    @Published var showCursor: Bool = true {
        didSet { UserDefaults.standard.set(showCursor, forKey: "showCursor") }
    }
    @Published var minimizeOnStart: Bool = false {
        didSet { UserDefaults.standard.set(minimizeOnStart, forKey: "minimizeOnStart") }
    }
    @Published var hotkeyIndex: Int = 1 {
        didSet { UserDefaults.standard.set(hotkeyIndex, forKey: "hotkeyIndex") }
    }
    @Published var outputFolder: String = "" {
        didSet { UserDefaults.standard.set(outputFolder, forKey: "outputFolder") }
    }

    // MARK: - Capture sources

    @Published var displays: [DisplayItem] = []
    @Published var windows: [WindowItem] = []
    @Published var selectedDisplayID: CGDirectDisplayID?
    @Published var selectedWindowID: CGWindowID?
    @Published var permissionDenied = false
    @Published var sourceMessage = ""

    // MARK: - Recording state

    @Published var phase: RecorderPhase = .idle
    @Published var elapsed: TimeInterval = 0
    @Published var statusKind = 0
    @Published var statusTitle = "准备就绪"
    @Published var statusSub = ""
    @Published var statusURL: URL?
    @Published var hotkeyRegistered = false
    @Published var hotkeyMessage = ""

    private var recorder: ScreenRecorder?
    private var sourceTask: Task<Void, Never>?
    private var timer: Timer?
    private var recordingStart: Date?
    private var statusResetWork: DispatchWorkItem?
    private var didRequestPermission = false

    // MARK: - Init

    init() {
        let d = UserDefaults.standard
        let savedKind = d.object(forKey: "targetKind") as? Int ?? 0
        targetKind = savedKind == 1 ? 1 : 0
        let savedFps = d.object(forKey: "fps") as? Int ?? 60
        fps = kFpsValues.contains(savedFps) ? savedFps : 60
        let savedQuality = d.object(forKey: "quality") as? Int ?? 1
        quality = min(max(savedQuality, 0), 2)
        let savedResolution = d.object(forKey: "resolution") as? Int ?? 0
        resolution = min(max(savedResolution, 0), 4)
        recordAudio = d.object(forKey: "recordAudio") as? Bool ?? true
        showCursor = d.object(forKey: "showCursor") as? Bool ?? true
        minimizeOnStart = d.object(forKey: "minimizeOnStart") as? Bool ?? false
        let savedHotkey = d.object(forKey: "hotkeyIndex") as? Int ?? 1
        hotkeyIndex = min(max(savedHotkey, 0), 3)
        if let savedFolder = d.string(forKey: "outputFolder"), !savedFolder.isEmpty {
            outputFolder = savedFolder
        } else {
            outputFolder = RecorderModel.defaultOutputFolder().path
        }
        ensureOutputFolder()
        GlobalHotKeyManager.shared.onHotKey = { [weak self] in
            Task { @MainActor in
                self?.toggleRecordingByHotKey()
            }
        }
    }

    // MARK: - Computed values

    static func defaultOutputFolder() -> URL {
        let movies = FileManager.default.urls(for: .moviesDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSHomeDirectory()).appendingPathComponent("Movies", isDirectory: true)
        return movies.appendingPathComponent("Shunlu", isDirectory: true)
    }

    var outputFolderURL: URL {
        URL(fileURLWithPath: outputFolder, isDirectory: true)
    }

    var selectedDisplay: DisplayItem? {
        displays.first { $0.id == selectedDisplayID }
    }

    var selectedWindow: WindowItem? {
        windows.first { $0.id == selectedWindowID }
    }

    var selectedSourceSize: (width: Int, height: Int)? {
        if targetKind == 0 {
            guard let d = selectedDisplay else { return nil }
            return (d.pixelWidth, d.pixelHeight)
        }
        guard let w = selectedWindow else { return nil }
        return (w.pixelWidth, w.pixelHeight)
    }

    var outputSize: (width: Int, height: Int)? {
        guard let source = selectedSourceSize else { return nil }
        return computeOutputSize(sourceWidth: source.width, sourceHeight: source.height, resolutionOption: resolution)
    }

    var bitrate: Int {
        guard let size = outputSize else { return 0 }
        return computeBitrate(width: size.width, height: size.height, fps: fps, quality: quality)
    }

    var outputDimsHint: String {
        guard let size = outputSize else { return "—" }
        return "\(size.width) × \(size.height)"
    }

    var bitrateHint: String {
        outputSize == nil ? "—" : "约 \(formatMbps(bitrate))"
    }

    var readySummary: String {
        guard let size = outputSize else {
            return targetKind == 0 ? "未找到可用的显示器" : "请选择一个应用窗口"
        }
        var text = "\(size.width) × \(size.height) · \(fps) FPS · \(kQualityLabels[min(max(quality, 0), 2)]) · 约 \(formatMbps(bitrate))"
        text += recordAudio ? " · 系统声音" : " · 无系统声音"
        return text
    }

    var locked: Bool { phase.isLocked }

    var canStart: Bool {
        phase == .idle && selectedSourceSize != nil && !permissionDenied
    }

    // MARK: - Lifecycle

    func onAppear() {
        registerHotKey()
        if !CGPreflightScreenCaptureAccess() && !didRequestPermission {
            didRequestPermission = true
            _ = CGRequestScreenCaptureAccess()
        }
        refreshSources()
    }

    // MARK: - Sources

    func refreshSources() {
        sourceTask?.cancel()
        sourceTask = Task { [weak self] in
            do {
                let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
                guard !Task.isCancelled, let self else { return }
                self.apply(content: content)
            } catch {
                guard !Task.isCancelled, let self else { return }
                self.handleSourceError(error)
            }
        }
    }

    private func apply(content: SCShareableContent) {
        permissionDenied = false
        let ownPID = ProcessInfo.processInfo.processIdentifier
        let ownBundle = Bundle.main.bundleIdentifier ?? "com.shunlu.recorder"

        // Displays: main display first.
        let sortedDisplays = content.displays.sorted { a, b in
            let am = CGDisplayIsMain(a.displayID) != 0
            let bm = CGDisplayIsMain(b.displayID) != 0
            if am != bm { return am }
            return a.displayID < b.displayID
        }
        var displayItems: [DisplayItem] = []
        for (index, display) in sortedDisplays.enumerated() {
            let mode = CGDisplayCopyDisplayMode(display.displayID)
            let pixelW = mode?.pixelWidth ?? Int(display.width)
            let pixelH = mode?.pixelHeight ?? Int(display.height)
            let isMain = CGDisplayIsMain(display.displayID) != 0
            let screen = NSScreen.screens.first { screen in
                let number = screen.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber
                return number?.uint32Value == display.displayID
            }
            let name = screen?.localizedName ?? "显示器"
            var subtitle = "\(name) · \(pixelW) × \(pixelH)"
            if isMain { subtitle += " · 主显示器" }
            displayItems.append(
                DisplayItem(
                    id: display.displayID,
                    title: "显示器 \(index + 1)",
                    subtitle: subtitle,
                    pixelWidth: pixelW,
                    pixelHeight: pixelH,
                    isMain: isMain
                )
            )
        }
        displays = displayItems
        if selectedDisplayID == nil || !displayItems.contains(where: { $0.id == selectedDisplayID }) {
            selectedDisplayID = displayItems.first(where: { $0.isMain })?.id ?? displayItems.first?.id
        }

        // Windows: normal on-screen windows with a title, excluding system chrome and ourselves.
        let excludedBundles: Set<String> = [
            "com.apple.dock",
            "com.apple.controlcenter",
            "com.apple.systemuiserver",
            "com.apple.WindowManager",
            "com.apple.notificationcenterui",
            "com.apple.wallpaper.agent",
            ownBundle,
        ]
        var windowItems: [WindowItem] = []
        for window in content.windows {
            guard window.isOnScreen, window.windowLayer == 0 else { continue }
            let title = (window.title ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            guard !title.isEmpty, window.frame.width >= 200, window.frame.height >= 120 else { continue }
            guard let app = window.owningApplication else { continue }
            guard app.processID != ownPID, !excludedBundles.contains(app.bundleIdentifier) else { continue }

            let center = CGPoint(x: window.frame.midX, y: window.frame.midY)
            let hostDisplay = content.displays.first(where: { CGDisplayBounds($0.displayID).contains(center) })
                ?? content.displays.first(where: { CGDisplayIsMain($0.displayID) != 0 })
                ?? content.displays.first
            let scale: Double
            if let hostDisplay, let mode = CGDisplayCopyDisplayMode(hostDisplay.displayID), mode.width > 0 {
                scale = Double(mode.pixelWidth) / Double(mode.width)
            } else {
                scale = Double(NSScreen.main?.backingScaleFactor ?? 1.0)
            }
            let pixelW = max(2, Int((Double(window.frame.width) * scale).rounded()))
            let pixelH = max(2, Int((Double(window.frame.height) * scale).rounded()))
            let appName = app.applicationName.isEmpty ? "应用窗口" : app.applicationName
            windowItems.append(
                WindowItem(
                    id: window.windowID,
                    title: title,
                    subtitle: "\(appName) · \(pixelW) × \(pixelH)",
                    appName: appName,
                    pixelWidth: pixelW,
                    pixelHeight: pixelH
                )
            )
            if windowItems.count >= 80 { break }
        }
        windowItems.sort {
            if $0.appName.localizedCaseInsensitiveCompare($1.appName) == .orderedSame {
                return $0.title.localizedCaseInsensitiveCompare($1.title) == .orderedAscending
            }
            return $0.appName.localizedCaseInsensitiveCompare($1.appName) == .orderedAscending
        }
        windows = windowItems
        if selectedWindowID == nil || !windowItems.contains(where: { $0.id == selectedWindowID }) {
            selectedWindowID = windowItems.first?.id
        }

        if targetKind == 0 && displayItems.isEmpty {
            sourceMessage = "未找到可用的显示器"
        } else if targetKind == 1 && windowItems.isEmpty {
            sourceMessage = "没有可录制的窗口"
        } else {
            sourceMessage = ""
        }
    }

    private func handleSourceError(_ error: Error) {
        permissionDenied = true
        displays = []
        windows = []
        sourceMessage = "无法读取屏幕内容：\(error.localizedDescription)"
    }

    func openScreenRecordingSettings() {
        if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture") {
            NSWorkspace.shared.open(url)
        }
    }

    // MARK: - Output folder

    func ensureOutputFolder() {
        try? FileManager.default.createDirectory(at: outputFolderURL, withIntermediateDirectories: true)
    }

    func openOutputFolder(reveal url: URL? = nil) {
        ensureOutputFolder()
        if let url, FileManager.default.fileExists(atPath: url.path) {
            NSWorkspace.shared.activateFileViewerSelecting([url])
        } else {
            NSWorkspace.shared.open(outputFolderURL)
        }
    }

    func chooseOutputFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.allowsMultipleSelection = false
        panel.canCreateDirectories = true
        panel.directoryURL = outputFolderURL
        panel.prompt = "选择"
        panel.message = "选择录制文件的保存位置"
        if panel.runModal() == .OK, let url = panel.url {
            outputFolder = url.path
            ensureOutputFolder()
        }
    }

    // MARK: - Hotkey

    func registerHotKey() {
        let ok = GlobalHotKeyManager.shared.register(keyCode: kHotkeyKeyCodes[hotkeyIndex])
        hotkeyRegistered = ok
        hotkeyMessage = ok ? "" : "热键 \(kHotkeyLabels[hotkeyIndex]) 已被其他程序占用，请更换热键"
    }

    func changeHotkey(index: Int) {
        guard index >= 0, index < kHotkeyKeyCodes.count, index != hotkeyIndex else { return }
        if GlobalHotKeyManager.shared.register(keyCode: kHotkeyKeyCodes[index]) {
            hotkeyIndex = index
            hotkeyRegistered = true
            hotkeyMessage = ""
        } else {
            // Restore the previous working hotkey.
            let restored = GlobalHotKeyManager.shared.register(keyCode: kHotkeyKeyCodes[hotkeyIndex])
            hotkeyRegistered = restored
            hotkeyMessage = "热键 \(kHotkeyLabels[index]) 已被其他程序占用，请选择其他热键"
        }
    }

    func toggleRecordingByHotKey() {
        if phase == .idle {
            startRecording()
        } else if phase == .recording {
            stopRecording()
        }
    }

    // MARK: - Recording

    func startRecording() {
        guard phase == .idle else { return }
        let target: CaptureTarget
        if targetKind == 0 {
            guard let display = selectedDisplay else {
                setStatus(kind: 2, title: "无法开始录制", sub: "请先选择一个显示器", duration: 6)
                return
            }
            target = .display(display.id)
        } else {
            guard let window = selectedWindow else {
                setStatus(kind: 2, title: "无法开始录制", sub: "请先选择一个应用窗口", duration: 6)
                return
            }
            target = .window(window.id)
        }
        guard let size = outputSize else {
            setStatus(kind: 2, title: "无法开始录制", sub: "录制目标的尺寸无效", duration: 6)
            return
        }

        ensureOutputFolder()
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyyMMdd_HHmmss"
        let base = "Shunlu_\(formatter.string(from: Date()))"
        var url = outputFolderURL.appendingPathComponent("\(base).mp4")
        var suffix = 2
        while FileManager.default.fileExists(atPath: url.path) {
            url = outputFolderURL.appendingPathComponent("\(base)_\(suffix).mp4")
            suffix += 1
        }
        let config = RecordingConfiguration(
            target: target,
            outputWidth: size.width,
            outputHeight: size.height,
            fps: fps,
            bitrate: bitrate,
            recordAudio: recordAudio,
            showCursor: showCursor,
            outputURL: url
        )

        statusResetWork?.cancel()
        phase = .starting
        elapsed = 0
        statusKind = 0
        statusURL = nil
        statusTitle = ""
        statusSub = ""

        let rec = ScreenRecorder()
        recorder = rec
        rec.onStopped = { [weak self] result in
            Task { @MainActor in
                self?.handleRecordingStopped(result)
            }
        }
        rec.start(configuration: config) { [weak self] result in
            Task { @MainActor in
                self?.handleStartResult(result)
            }
        }
    }

    private func handleStartResult(_ result: Result<Void, Error>) {
        switch result {
        case .success:
            phase = .recording
            recordingStart = Date()
            startTimer()
            if minimizeOnStart {
                Task { @MainActor in
                    try? await Task.sleep(nanoseconds: 250_000_000)
                    NSApp.windows.first(where: { $0.isVisible })?.miniaturize(nil)
                }
            }
        case .failure(let error):
            phase = .idle
            recorder = nil
            setStatus(kind: 2, title: "无法开始录制", sub: friendlyMessage(error), duration: 10)
        }
    }

    func stopRecording() {
        guard phase == .recording, let rec = recorder else { return }
        phase = .stopping
        rec.stop()
    }

    private func handleRecordingStopped(_ result: Result<URL, Error>) {
        stopTimer()
        recorder = nil
        phase = .idle
        elapsed = 0
        switch result {
        case .success(let url):
            let attrs = try? FileManager.default.attributesOfItem(atPath: url.path)
            let bytes = (attrs?[.size] as? NSNumber)?.int64Value ?? 0
            setStatus(
                kind: 1,
                title: "录制完成 · \(formatFileSize(bytes))",
                sub: "\(url.lastPathComponent) · 点击在访达中显示",
                url: url,
                duration: 20
            )
            NSApp.requestUserAttention(.informationalRequest)
        case .failure(let error):
            setStatus(kind: 2, title: "录制中断", sub: friendlyMessage(error), duration: 12)
        }
        sourceMessage = targetKind == 1 && windows.isEmpty ? "没有可录制的窗口" : ""
    }

    private func friendlyMessage(_ error: Error) -> String {
        if let e = error as? RecorderError {
            return e.errorDescription ?? e.localizedDescription
        }
        return error.localizedDescription
    }

    // MARK: - Status and timer

    func setStatus(kind: Int, title: String, sub: String, url: URL? = nil, duration: TimeInterval) {
        statusResetWork?.cancel()
        statusKind = kind
        statusTitle = title
        statusSub = sub
        statusURL = url
        if duration > 0 {
            let work = DispatchWorkItem { [weak self] in
                guard let self else { return }
                if self.phase == .idle {
                    self.statusKind = 0
                    self.statusTitle = "准备就绪"
                    self.statusSub = ""
                    self.statusURL = nil
                }
            }
            statusResetWork = work
            DispatchQueue.main.asyncAfter(deadline: .now() + duration, execute: work)
        }
    }

    private func startTimer() {
        stopTimer()
        let t = Timer(timeInterval: 0.2, repeats: true) { [weak self] _ in
            guard let self, let start = self.recordingStart else { return }
            self.elapsed = Date().timeIntervalSince(start)
        }
        RunLoop.main.add(t, forMode: .common)
        timer = t
    }

    private func stopTimer() {
        timer?.invalidate()
        timer = nil
    }
}
