import Foundation
import CoreGraphics
import SwiftUI

// MARK: - Recording constants (mirrors the Windows version)

let kFpsValues: [Int] = [30, 60, 90, 120, 144, 165, 240]
let kQualityLabels: [String] = ["标准", "高画质", "极致"]
let kQualityBpp: [Double] = [0.08, 0.14, 0.24]
let kResolutionLabels: [String] = ["原始", "4K", "2K", "1080p", "720p"]
let kHotkeyLabels: [String] = ["F8", "F9", "F10", "F11"]
let kHotkeyKeyCodes: [UInt32] = [100, 101, 109, 103] // kVK_F8, kVK_F9, kVK_F10, kVK_F11

let kAppVersion = "1.1.0"

func evenFloor(_ value: Int) -> Int {
    let v = value & ~1
    return max(2, v)
}

/// Fit the source inside a resolution cap, preserving aspect ratio and keeping both sides even.
/// H.264 in AVAssetWriter on macOS is limited to 4096×2304, so "原始" is capped there as well.
func computeOutputSize(sourceWidth: Int, sourceHeight: Int, resolutionOption: Int) -> (width: Int, height: Int) {
    let sw = max(2, sourceWidth)
    let sh = max(2, sourceHeight)
    let (capW, capH): (Int, Int)
    switch resolutionOption {
    case 1: (capW, capH) = (3840, 2160)
    case 2: (capW, capH) = (2560, 1440)
    case 3: (capW, capH) = (1920, 1080)
    case 4: (capW, capH) = (1280, 720)
    default: (capW, capH) = (4096, 2304)
    }
    let scale = min(1.0, min(Double(capW) / Double(sw), Double(capH) / Double(sh)))
    let w = Int((Double(sw) * scale).rounded())
    let h = Int((Double(sh) * scale).rounded())
    return (evenFloor(w), evenFloor(h))
}

func computeBitrate(width: Int, height: Int, fps: Int, quality: Int) -> Int {
    let bpp = kQualityBpp[max(0, min(2, quality))]
    let raw = Double(width) * Double(height) * Double(max(1, fps)) * bpp
    let clamped = min(max(raw, 4_000_000.0), 120_000_000.0)
    return Int((clamped / 1000.0).rounded() * 1000.0)
}

func formatDuration(_ seconds: TimeInterval) -> String {
    let total = max(0, Int(seconds))
    let h = total / 3600
    let m = (total % 3600) / 60
    let s = total % 60
    if h > 0 { return String(format: "%02d:%02d:%02d", h, m, s) }
    return String(format: "%02d:%02d", m, s)
}

func formatFileSize(_ bytes: Int64) -> String {
    let d = Double(bytes)
    if d >= 1024 * 1024 * 1024 { return String(format: "%.2f GB", d / (1024 * 1024 * 1024)) }
    if d >= 1024 * 1024 { return String(format: "%.1f MB", d / (1024 * 1024)) }
    if d >= 1024 { return String(format: "%.1f KB", d / 1024) }
    return "\(bytes) B"
}

func formatMbps(_ bitsPerSecond: Int) -> String {
    String(format: "%.1f Mbps", Double(bitsPerSecond) / 1_000_000.0)
}

// MARK: - Sources and recording configuration

struct DisplayItem: Identifiable, Equatable {
    let id: CGDirectDisplayID
    let title: String
    let subtitle: String
    let pixelWidth: Int
    let pixelHeight: Int
    let isMain: Bool
}

struct WindowItem: Identifiable, Equatable {
    let id: CGWindowID
    let title: String
    let subtitle: String
    let appName: String
    let pixelWidth: Int
    let pixelHeight: Int
}

enum RecorderPhase: Equatable {
    case idle
    case starting
    case recording
    case stopping

    var isBusy: Bool { self != .idle }
    var isLocked: Bool { self != .idle }
}

enum CaptureTarget: Equatable {
    case display(CGDirectDisplayID)
    case window(CGWindowID)
}

struct RecordingConfiguration: Equatable {
    let target: CaptureTarget
    let outputWidth: Int
    let outputHeight: Int
    let fps: Int
    let bitrate: Int
    let recordAudio: Bool
    let showCursor: Bool
    let outputURL: URL
}

enum RecorderError: LocalizedError {
    case permissionDenied
    case targetNotFound
    case noVideoFrames
    case writerFailed(String)
    case streamFailed(String)

    var errorDescription: String? {
        switch self {
        case .permissionDenied:
            return "没有屏幕录制权限，请在“系统设置 → 隐私与安全性 → 屏幕录制”中允许瞬录，然后重新打开应用。"
        case .targetNotFound:
            return "所选显示器或窗口已关闭，请刷新列表后重试。"
        case .noVideoFrames:
            return "没有捕获到任何画面帧。请检查屏幕录制权限后重试。"
        case .writerFailed(let message):
            return "写入视频失败：\(message)"
        case .streamFailed(let message):
            return "画面捕获中断：\(message)"
        }
    }
}

// MARK: - Theme

enum Theme {
    static let bg = Color(hex: 0x0A0F16)
    static let bg2 = Color(hex: 0x090E15)
    static let sidebar = Color(hex: 0x0C121A)
    static let sidebar2 = Color(hex: 0x0A1017)
    static let card = Color(hex: 0x111923)
    static let cardHi = Color(hex: 0x162231)
    static let border = Color(hex: 0x1E2C3C)
    static let borderHi = Color(hex: 0x344C68)
    static let input = Color(hex: 0x0C141D)
    static let text = Color(hex: 0xF2F6FB)
    static let text2 = Color(hex: 0xA5B4C8)
    static let muted = Color(hex: 0x71849B)
    static let accent = Color(hex: 0xFF625B)
    static let accent2 = Color(hex: 0xFF8B4A)
    static let green = Color(hex: 0x48D9A2)
    static let yellow = Color(hex: 0xFFC857)
    static let red = Color(hex: 0xFF877B)
    static let selectedFill = Color(hex: 0x1A283B)
    static let chipSelectedFill = Color(hex: 0x2D2024)
    static let accentGradient = LinearGradient(colors: [accent, accent2], startPoint: .topLeading, endPoint: .bottomTrailing)
    static let cardBackground = Color(hex: 0x131D2A)
    static let cardBackground2 = Color(hex: 0x0F1721)
}

extension Color {
    init(hex: UInt32, alpha: Double = 1.0) {
        self.init(
            .sRGB,
            red: Double((hex >> 16) & 0xFF) / 255.0,
            green: Double((hex >> 8) & 0xFF) / 255.0,
            blue: Double(hex & 0xFF) / 255.0,
            opacity: alpha
        )
    }
}
