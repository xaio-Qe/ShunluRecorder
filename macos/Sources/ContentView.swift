import SwiftUI

enum AppPage {
    case record
    case settings
}

// MARK: - Root

struct ContentView: View {
    @EnvironmentObject var model: RecorderModel
    @State private var page: AppPage = .record

    var body: some View {
        HStack(spacing: 0) {
            SidebarView(page: $page)
            ZStack {
                MainBackground()
                if page == .record {
                    RecordView()
                } else {
                    SettingsView(onBack: { page = .record })
                }
            }
            .frame(width: 828, height: 680)
        }
        .frame(width: 1020, height: 680)
        .background(Theme.bg)
        .preferredColorScheme(.dark)
        .onAppear {
            model.onAppear()
        }
    }
}

struct MainBackground: View {
    var body: some View {
        ZStack(alignment: .topTrailing) {
            LinearGradient(colors: [Theme.bg, Theme.bg2], startPoint: .topLeading, endPoint: .bottomTrailing)
            Circle()
                .fill(
                    RadialGradient(
                        colors: [Theme.accent.opacity(0.13), Theme.accent.opacity(0.0)],
                        center: .center,
                        startRadius: 0,
                        endRadius: 230
                    )
                )
                .frame(width: 460, height: 460)
                .offset(x: 150, y: -250)
                .allowsHitTesting(false)
        }
        .clipped()
    }
}

// MARK: - Sidebar

struct SidebarView: View {
    @EnvironmentObject var model: RecorderModel
    @Binding var page: AppPage

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(spacing: 12) {
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .fill(Theme.accentGradient)
                    .frame(width: 36, height: 36)
                    .overlay(Image(systemName: "bolt.fill").font(.system(size: 19, weight: .bold)).foregroundColor(.white))
                VStack(alignment: .leading, spacing: 1) {
                    Text("瞬录").font(.system(size: 20, weight: .bold)).foregroundColor(Theme.text)
                    Text("SHUNLU RECORDER").font(.system(size: 7.5, weight: .semibold)).tracking(0.9).foregroundColor(Theme.muted)
                }
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 22)
            .padding(.top, 24)

            Spacer().frame(height: 34)

            VStack(spacing: 4) {
                NavButton(icon: "record.circle.fill", title: "录制", selected: page == .record, enabled: true) {
                    page = .record
                }
                NavButton(icon: "folder.fill", title: "录制文件", selected: false, enabled: true) {
                    model.openOutputFolder()
                }
                NavButton(icon: "gearshape.fill", title: "设置", selected: page == .settings, enabled: !model.locked) {
                    page = .settings
                }
            }
            .padding(.horizontal, 14)

            Spacer(minLength: 12)

            SidebarStatusCard()
                .padding(.horizontal, 16)

            Text("v\(kAppVersion)  ·  macOS")
                .font(.system(size: 10))
                .foregroundColor(Theme.muted)
                .padding(.horizontal, 22)
                .padding(.top, 12)
                .padding(.bottom, 16)
        }
        .frame(width: 192, height: 680, alignment: .topLeading)
        .background(
            LinearGradient(colors: [Theme.sidebar, Theme.sidebar2], startPoint: .top, endPoint: .bottom)
        )
        .overlay(alignment: .trailing) {
            Rectangle().fill(Color(hex: 0x1A2636)).frame(width: 1)
        }
    }
}

struct NavButton: View {
    let icon: String
    let title: String
    let selected: Bool
    let enabled: Bool
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 12) {
                Image(systemName: icon)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundColor(iconColor)
                    .frame(width: 20)
                Text(title)
                    .font(.system(size: 13, weight: selected ? .semibold : .medium))
                    .foregroundColor(textColor)
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 12)
            .frame(height: 40)
            .background(
                RoundedRectangle(cornerRadius: 11, style: .continuous)
                    .fill(selected ? Color(hex: 0x192536) : (hovering && enabled ? Color(hex: 0x121C28) : Color.clear))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 11, style: .continuous)
                    .strokeBorder(selected ? Color(hex: 0x2A4058) : Color.clear, lineWidth: 1)
            )
            .overlay(alignment: .leading) {
                if selected {
                    RoundedRectangle(cornerRadius: 1.5).fill(Theme.accent).frame(width: 3, height: 18).offset(x: 2)
                }
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .opacity(enabled ? 1 : 0.45)
        .onHover { hovering = $0 }
    }

    private var iconColor: Color {
        if selected { return Theme.accent }
        return hovering && enabled ? Color(hex: 0xD9B7BA) : Theme.muted
    }

    private var textColor: Color {
        if selected { return Theme.text }
        return enabled ? Theme.text2 : Theme.muted
    }
}

struct SidebarStatusCard: View {
    @EnvironmentObject var model: RecorderModel

    private var info: (color: Color, title: String, sub: String, recording: Bool) {
        switch model.phase {
        case .recording:
            return (Theme.accent, "正在录制", "\(formatDuration(model.elapsed)) · \(model.fps) FPS", true)
        case .starting:
            return (Theme.yellow, "正在启动…", "初始化屏幕捕获", false)
        case .stopping:
            return (Theme.yellow, "正在保存…", "封装 MP4 文件", false)
        case .idle:
            if model.permissionDenied {
                return (Theme.yellow, "需要屏幕权限", "请在系统设置中允许", false)
            }
            return (Theme.green, "引擎就绪", "VideoToolbox H.264")
        }
    }

    var body: some View {
        HStack(spacing: 10) {
            ZStack {
                if info.recording {
                    Circle().stroke(Theme.accent.opacity(0.35), lineWidth: 3).frame(width: 15, height: 15)
                }
                Circle().fill(info.color).frame(width: 7, height: 7)
            }
            .frame(width: 18, height: 18)
            VStack(alignment: .leading, spacing: 2) {
                Text(info.title).font(.system(size: 11.5, weight: .semibold)).foregroundColor(Theme.text)
                Text(info.sub).font(.system(size: 9.5)).foregroundColor(Theme.muted).lineLimit(1)
            }
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 12)
        .frame(height: 56)
        .background(RoundedRectangle(cornerRadius: 13, style: .continuous).fill(Color(hex: 0x0F1722)))
        .overlay(RoundedRectangle(cornerRadius: 13, style: .continuous).strokeBorder(Color(hex: 0x1E2C3D), lineWidth: 1))
    }
}

// MARK: - Shared small controls

struct ChipButton: View {
    let title: String
    let selected: Bool
    let enabled: Bool
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            Text(title)
                .font(.system(size: 12.5, weight: selected ? .bold : .medium))
                .foregroundColor(selected ? Color(hex: 0xFFDAD5) : (hovering ? Theme.text : Theme.text2))
                .lineLimit(1)
                .frame(maxWidth: .infinity, minHeight: 34, maxHeight: 34)
                .background(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .fill(selected ? Theme.chipSelectedFill : (hovering ? Color(hex: 0x122030) : Theme.input))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .strokeBorder(
                            selected ? Theme.accent.opacity(0.85) : (hovering ? Theme.borderHi : Theme.border),
                            lineWidth: selected ? 1.2 : 1
                        )
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .opacity(enabled ? 1 : 0.62)
        .onHover { hovering = $0 }
    }
}

struct SoftButton: View {
    let title: String
    var primary: Bool = false
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            Text(title)
                .font(.system(size: 11.5, weight: .semibold))
                .foregroundColor(primary ? Theme.text : Theme.text2)
                .padding(.horizontal, 14)
                .frame(height: 38)
                .background(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .fill(primary ? (hovering ? Color(hex: 0x22374F) : Color(hex: 0x1A2B3F)) : (hovering ? Color(hex: 0x172535) : Color(hex: 0x0F1822)))
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .strokeBorder(primary ? Color(hex: 0x36567A) : Color(hex: 0x263A51), lineWidth: 1)
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
    }
}

struct BackButton: View {
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 7) {
                Image(systemName: "chevron.left").font(.system(size: 11, weight: .bold))
                Text("返回录制").font(.system(size: 12, weight: .semibold))
            }
            .foregroundColor(Theme.text)
            .frame(width: 118, height: 36)
            .background(RoundedRectangle(cornerRadius: 18, style: .continuous).fill(hovering ? Color(hex: 0x1B2A3B) : Color(hex: 0x111A25)))
            .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).strokeBorder(hovering ? Theme.borderHi : Color(hex: 0x223247), lineWidth: 1))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
    }
}

struct PageHeader<Trailing: View>: View {
    let title: String
    let subtitle: String
    let trailing: Trailing

    init(title: String, subtitle: String, @ViewBuilder trailing: () -> Trailing) {
        self.title = title
        self.subtitle = subtitle
        self.trailing = trailing()
    }

    var body: some View {
        HStack(alignment: .top) {
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(size: 26, weight: .bold)).foregroundColor(Theme.text)
                Text(subtitle).font(.system(size: 11.5)).foregroundColor(Theme.text2)
            }
            Spacer(minLength: 12)
            trailing
        }
    }
}

struct FolderPillButton: View {
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 9) {
                Image(systemName: "folder.fill").font(.system(size: 13)).foregroundColor(Color(hex: 0xFF8071))
                Text("录制文件夹").font(.system(size: 12, weight: .semibold)).foregroundColor(Color(hex: 0xDFE7F0))
                Spacer(minLength: 0)
                Image(systemName: "arrow.up.right").font(.system(size: 11, weight: .semibold)).foregroundColor(Color(hex: 0x8497AD))
            }
            .padding(.horizontal, 14)
            .frame(width: 206, height: 36)
            .background(RoundedRectangle(cornerRadius: 18, style: .continuous).fill(hovering ? Color(hex: 0x172535) : Color(hex: 0x111923)))
            .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).strokeBorder(hovering ? Theme.borderHi : Color(hex: 0x223247), lineWidth: 1))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
    }
}

// MARK: - Record page

struct RecordView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            PageHeader(title: "开始录制", subtitle: "高画质 · 高帧率 · 低占用，为 Mac 游戏录制而生") {
                FolderPillButton { model.openOutputFolder() }
            }
            Spacer().frame(height: 14)
            HStack(alignment: .top, spacing: 16) {
                SourceCardView()
                    .frame(width: 338, height: 436)
                VStack(spacing: 12) {
                    ParamsCardView()
                        .frame(width: 430, height: 376)
                    HotkeyStripView()
                        .frame(width: 430, height: 48)
                }
            }
            Spacer(minLength: 10)
            ActionBarView()
        }
        .padding(.horizontal, 22)
        .padding(.top, 18)
        .padding(.bottom, 18)
        .frame(width: 828, height: 680, alignment: .topLeading)
    }
}

struct SourceCardView: View {
    @EnvironmentObject var model: RecorderModel
    @State private var refreshHovering = false

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("录制画面").font(.system(size: 14, weight: .semibold)).foregroundColor(Theme.text)
                Spacer()
                Button {
                    model.refreshSources()
                } label: {
                    Image(systemName: "arrow.clockwise")
                        .font(.system(size: 12.5, weight: .semibold))
                        .foregroundColor(model.locked ? Theme.muted.opacity(0.6) : Theme.text2)
                        .frame(width: 28, height: 28)
                        .background(RoundedRectangle(cornerRadius: 8).fill(refreshHovering && !model.locked ? Color(hex: 0x1A2738) : Color.clear))
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .disabled(model.locked)
                .onHover { refreshHovering = $0 }
            }
            .frame(height: 28)

            Spacer().frame(height: 10)
            ModeSegmentedView()
            Spacer().frame(height: 10)
            SourceListView()
                .frame(height: 290)
            Spacer(minLength: 6)
            CursorToggleRow()
        }
        .padding(16)
        .frame(width: 338, height: 436, alignment: .topLeading)
        .background(RoundedRectangle(cornerRadius: 17, style: .continuous).fill(Theme.card))
        .overlay(RoundedRectangle(cornerRadius: 17, style: .continuous).strokeBorder(Theme.border, lineWidth: 1))
    }
}

struct ModeSegmentedView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        HStack(spacing: 2) {
            ModeTabButton(icon: "display", title: "显示器", selected: model.targetKind == 0, enabled: !model.locked) {
                model.targetKind = 0
            }
            ModeTabButton(icon: "macwindow", title: "应用窗口", selected: model.targetKind == 1, enabled: !model.locked) {
                model.targetKind = 1
            }
        }
        .padding(3)
        .frame(height: 34)
        .background(RoundedRectangle(cornerRadius: 9, style: .continuous).fill(Color(hex: 0x0A1119)))
        .overlay(RoundedRectangle(cornerRadius: 9, style: .continuous).strokeBorder(Color(hex: 0x1A2838), lineWidth: 1))
    }
}

struct ModeTabButton: View {
    let icon: String
    let title: String
    let selected: Bool
    let enabled: Bool
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 7) {
                Image(systemName: icon).font(.system(size: 12, weight: .medium))
                Text(title).font(.system(size: 11.5, weight: selected ? .semibold : .medium))
            }
            .foregroundColor(selected ? Theme.text : Theme.text2)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .fill(selected ? Color(hex: 0x223248) : (hovering ? Color(hex: 0x111C29) : Color.clear))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .strokeBorder(selected ? Color(hex: 0x36516F) : Color.clear, lineWidth: 1)
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .opacity(enabled ? 1 : 0.65)
        .onHover { hovering = $0 }
    }
}

struct SourceListView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        ScrollView {
            LazyVStack(spacing: 8) {
                if model.permissionDenied {
                    PermissionPromptView()
                } else if model.targetKind == 0 {
                    if model.displays.isEmpty {
                        EmptySourceView(icon: "display", title: "未找到可用的显示器", subtitle: "请检查显示器连接后点击刷新")
                    } else {
                        ForEach(model.displays) { item in
                            SourceRowView(
                                icon: "display",
                                title: item.title,
                                subtitle: item.subtitle,
                                selected: model.selectedDisplayID == item.id
                            ) {
                                if !model.locked { model.selectedDisplayID = item.id }
                            }
                        }
                    }
                } else {
                    if model.windows.isEmpty {
                        EmptySourceView(icon: "macwindow", title: "没有可录制的窗口", subtitle: "先打开游戏或应用，再点击右上角刷新")
                    } else {
                        ForEach(model.windows) { item in
                            SourceRowView(
                                icon: "macwindow",
                                title: item.title,
                                subtitle: item.subtitle,
                                selected: model.selectedWindowID == item.id
                            ) {
                                if !model.locked { model.selectedWindowID = item.id }
                            }
                        }
                    }
                }
            }
            .padding(.vertical, 1)
        }
        .scrollIndicators(.hidden)
        .allowsHitTesting(!model.locked)
        .opacity(model.locked ? 0.7 : 1)
    }
}

struct SourceRowView: View {
    let icon: String
    let title: String
    let subtitle: String
    let selected: Bool
    let action: () -> Void
    @State private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 11) {
                RoundedRectangle(cornerRadius: 9, style: .continuous)
                    .fill(selected ? Color(hex: 0x2C2230) : Color(hex: 0x1A2635))
                    .frame(width: 34, height: 34)
                    .overlay(
                        Image(systemName: icon)
                            .font(.system(size: 13, weight: .medium))
                            .foregroundColor(selected ? Color(hex: 0xFF8778) : Color(hex: 0x93A8C0))
                    )
                VStack(alignment: .leading, spacing: 2) {
                    Text(title)
                        .font(.system(size: 12.5, weight: selected ? .semibold : .regular))
                        .foregroundColor(selected ? Theme.text : Color(hex: 0xDCE5EF))
                        .lineLimit(1)
                        .truncationMode(.tail)
                    Text(subtitle)
                        .font(.system(size: 10))
                        .foregroundColor(selected ? Color(hex: 0x9FB3CA) : Theme.muted)
                        .lineLimit(1)
                        .truncationMode(.tail)
                }
                Spacer(minLength: 4)
                if selected {
                    ZStack {
                        Circle().fill(Theme.accent).frame(width: 18, height: 18)
                        Image(systemName: "checkmark").font(.system(size: 9, weight: .bold)).foregroundColor(.white)
                    }
                }
            }
            .padding(.horizontal, 10)
            .frame(height: 58)
            .background(
                RoundedRectangle(cornerRadius: 11, style: .continuous)
                    .fill(selected ? Theme.selectedFill : (hovering ? Color(hex: 0x142030) : Color(hex: 0x0D151F)))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 11, style: .continuous)
                    .strokeBorder(selected ? Theme.accent.opacity(0.8) : (hovering ? Color(hex: 0x2C4159) : Color(hex: 0x1C2A3A)), lineWidth: selected ? 1.3 : 1)
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
    }
}

struct EmptySourceView: View {
    let icon: String
    let title: String
    let subtitle: String

    var body: some View {
        VStack(spacing: 10) {
            Image(systemName: icon).font(.system(size: 34, weight: .light)).foregroundColor(Theme.muted)
            Text(title).font(.system(size: 13, weight: .semibold)).foregroundColor(Theme.text2)
            Text(subtitle).font(.system(size: 10.5)).foregroundColor(Theme.muted).multilineTextAlignment(.center)
        }
        .frame(maxWidth: .infinity, minHeight: 250)
    }
}

struct PermissionPromptView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        VStack(spacing: 10) {
            Image(systemName: "lock.shield").font(.system(size: 30, weight: .regular)).foregroundColor(Theme.yellow)
            Text("需要屏幕录制权限").font(.system(size: 13, weight: .semibold)).foregroundColor(Theme.text)
            Text("请在“系统设置 → 隐私与安全性 → 屏幕录制”中允许瞬录，然后点击重新检测。")
                .font(.system(size: 10.5))
                .foregroundColor(Theme.muted)
                .multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
            HStack(spacing: 8) {
                SoftButton(title: "打开系统设置", primary: true) { model.openScreenRecordingSettings() }
                SoftButton(title: "重新检测", primary: false) { model.refreshSources() }
            }
            .padding(.top, 2)
        }
        .padding(.horizontal, 6)
        .frame(maxWidth: .infinity, minHeight: 250)
    }
}

struct CursorToggleRow: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        Button {
            if !model.locked { model.showCursor.toggle() }
        } label: {
            HStack(spacing: 9) {
                ZStack {
                    RoundedRectangle(cornerRadius: 5, style: .continuous)
                        .fill(model.showCursor ? Theme.accent : Theme.input)
                    RoundedRectangle(cornerRadius: 5, style: .continuous)
                        .strokeBorder(model.showCursor ? Theme.accent : Color(hex: 0x40546B), lineWidth: 1.2)
                    if model.showCursor {
                        Image(systemName: "checkmark").font(.system(size: 10, weight: .bold)).foregroundColor(.white)
                    }
                }
                .frame(width: 17, height: 17)
                Text("捕获鼠标指针").font(.system(size: 11.5)).foregroundColor(Theme.text2)
                Spacer()
            }
            .frame(height: 24)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(model.locked)
        .opacity(model.locked ? 0.65 : 1)
    }
}

struct ParamsCardView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("录制参数").font(.system(size: 14, weight: .semibold)).foregroundColor(Theme.text)
            Spacer().frame(height: 12)

            ParamLabelRow(label: "帧率", hint: "越高越流畅", hintColor: Theme.muted)
            Spacer().frame(height: 6)
            HStack(spacing: 5) {
                ForEach(0..<kFpsValues.count, id: \.self) { index in
                    ChipButton(
                        title: "\(kFpsValues[index])",
                        selected: model.fps == kFpsValues[index],
                        enabled: !model.locked
                    ) {
                        model.fps = kFpsValues[index]
                    }
                }
            }

            Spacer().frame(height: 12)
            ParamLabelRow(label: "画质", hint: model.bitrateHint, hintColor: Color(hex: 0xFF9C8F))
            Spacer().frame(height: 6)
            HStack(spacing: 8) {
                ForEach(0..<kQualityLabels.count, id: \.self) { index in
                    ChipButton(title: kQualityLabels[index], selected: model.quality == index, enabled: !model.locked) {
                        model.quality = index
                    }
                }
            }

            Spacer().frame(height: 12)
            ParamLabelRow(label: "输出分辨率", hint: model.outputDimsHint, hintColor: Theme.text2)
            Spacer().frame(height: 6)
            HStack(spacing: 6) {
                ForEach(0..<kResolutionLabels.count, id: \.self) { index in
                    ChipButton(title: kResolutionLabels[index], selected: model.resolution == index, enabled: !model.locked) {
                        model.resolution = index
                    }
                }
            }

            Spacer(minLength: 10)
            AudioRowView()
        }
        .padding(16)
        .frame(width: 430, height: 376, alignment: .topLeading)
        .background(RoundedRectangle(cornerRadius: 17, style: .continuous).fill(Theme.card))
        .overlay(RoundedRectangle(cornerRadius: 17, style: .continuous).strokeBorder(Theme.border, lineWidth: 1))
    }
}

struct ParamLabelRow: View {
    let label: String
    let hint: String
    let hintColor: Color

    var body: some View {
        HStack {
            Text(label).font(.system(size: 11.5)).foregroundColor(Theme.text2)
            Spacer(minLength: 8)
            Text(hint).font(.system(size: 10.5, weight: hint.contains("Mbps") ? .medium : .regular)).foregroundColor(hintColor).lineLimit(1)
        }
        .frame(height: 16)
    }
}

struct AudioRowView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        HStack(spacing: 11) {
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .fill(Color(hex: 0x1A2636))
                .frame(width: 40, height: 40)
                .overlay(
                    Image(systemName: "speaker.wave.2.fill")
                        .font(.system(size: 15, weight: .medium))
                        .foregroundColor(model.recordAudio ? Color(hex: 0xFF8778) : Theme.muted)
                )
            VStack(alignment: .leading, spacing: 2) {
                Text("录制电脑声音").font(.system(size: 12.5, weight: .semibold)).foregroundColor(Theme.text)
                Text("系统音频 · 48 kHz 立体声 · AAC").font(.system(size: 10)).foregroundColor(Theme.muted).lineLimit(1)
            }
            Spacer(minLength: 4)
            Toggle("", isOn: Binding(
                get: { model.recordAudio },
                set: { newValue in if !model.locked { model.recordAudio = newValue } }
            ))
            .labelsHidden()
            .toggleStyle(.switch)
            .tint(Theme.accent)
            .controlSize(.small)
            .disabled(model.locked)
        }
        .padding(.horizontal, 11)
        .frame(height: 62)
        .background(RoundedRectangle(cornerRadius: 13, style: .continuous).fill(Color(hex: 0x0D1620)))
        .overlay(RoundedRectangle(cornerRadius: 13, style: .continuous).strokeBorder(Color(hex: 0x203044), lineWidth: 1))
    }
}

struct HotkeyStripView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        HStack(spacing: 11) {
            Text(kHotkeyLabels[model.hotkeyIndex])
                .font(.system(size: 11.5, weight: .bold))
                .foregroundColor(Theme.text)
                .frame(width: 42, height: 26)
                .background(RoundedRectangle(cornerRadius: 7, style: .continuous).fill(Color(hex: 0x1B293B)))
                .overlay(RoundedRectangle(cornerRadius: 7, style: .continuous).strokeBorder(Color(hex: 0x344A64), lineWidth: 1))
            Text("随时开始 / 停止录制").font(.system(size: 11.5)).foregroundColor(Theme.text2)
            Spacer(minLength: 4)
            Text("全局热键").font(.system(size: 10)).foregroundColor(Theme.muted)
        }
        .padding(.horizontal, 14)
        .frame(width: 430, height: 48)
        .background(RoundedRectangle(cornerRadius: 13, style: .continuous).fill(Color(hex: 0x111A25)))
        .overlay(RoundedRectangle(cornerRadius: 13, style: .continuous).strokeBorder(Color(hex: 0x1F2E40), lineWidth: 1))
    }
}

struct ActionBarView: View {
    @EnvironmentObject var model: RecorderModel

    var body: some View {
        HStack(spacing: 13) {
            HStack(spacing: 13) {
                statusIcon
                VStack(alignment: .leading, spacing: 3) {
                    Text(statusTitle)
                        .font(.system(size: model.phase == .recording ? 23 : 14, weight: .bold))
                        .foregroundColor(Theme.text)
                        .lineLimit(1)
                    Text(statusSubtitle)
                        .font(.system(size: 11))
                        .foregroundColor(Theme.text2)
                        .lineLimit(1)
                        .truncationMode(.tail)
                }
            }
            .contentShape(Rectangle())
            .onTapGesture {
                if model.phase == .idle, let url = model.statusURL {
                    model.openOutputFolder(reveal: url)
                }
            }
            Spacer(minLength: 8)
            RecordActionButton()
        }
        .padding(.horizontal, 18)
        .frame(height: 84)
        .background(
            RoundedRectangle(cornerRadius: 17, style: .continuous)
                .fill(
                    LinearGradient(
                        colors: [Color(hex: 0x141F2C), Color(hex: 0x0F1721)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    )
                )
        )
        .overlay(RoundedRectangle(cornerRadius: 17, style: .continuous).strokeBorder(Color(hex: 0x24374D), lineWidth: 1))
    }

    private var statusStyle: (color: Color, symbol: String) {
        switch model.phase {
        case .starting, .stopping:
            return (Theme.yellow, "clock")
        case .recording:
            return (Theme.accent, "stop.fill")
        case .idle:
            switch model.statusKind {
            case 1:
                return (Theme.green, "checkmark")
            case 2:
                return (Theme.red, "exclamationmark")
            case 3:
                return (Color(hex: 0x7FB8FF), "info")
            default:
                return (Theme.green, "checkmark")
            }
        }
    }

    private var statusIcon: some View {
        let style = statusStyle
        return ZStack {
            Circle().fill(style.color.opacity(0.15)).frame(width: 38, height: 38)
            if model.phase == .recording {
                Circle().stroke(style.color.opacity(0.45), lineWidth: 1.5).frame(width: 38, height: 38)
            }
            Image(systemName: style.symbol).font(.system(size: 13, weight: .bold)).foregroundColor(style.color)
        }
    }

    private var statusTitle: String {
        switch model.phase {
        case .starting: return "正在准备录制…"
        case .stopping: return "正在保存视频…"
        case .recording: return formatDuration(model.elapsed)
        case .idle:
            return model.statusKind == 0 ? "准备就绪" : model.statusTitle
        }
    }

    private var statusSubtitle: String {
        switch model.phase {
        case .starting: return "初始化屏幕捕获与视频编码器"
        case .stopping: return "封装 MP4 并写入系统声音，请稍候"
        case .recording:
            let quality = kQualityLabels[min(max(model.quality, 0), 2)]
            var text = "\(model.outputDimsHint) · \(model.fps) FPS · \(quality) · \(model.bitrateHint)"
            text += model.recordAudio ? " · 系统声音" : " · 无系统声音"
            return text
        case .idle:
            return model.statusKind == 0 ? model.readySummary : model.statusSub
        }
    }
}

struct RecordActionButton: View {
    @EnvironmentObject var model: RecorderModel
    @State private var hovering = false

    var body: some View {
        Button {
            if model.phase == .idle {
                model.startRecording()
            } else if model.phase == .recording {
                model.stopRecording()
            }
        } label: {
            HStack(spacing: 9) {
                if let icon = iconName {
                    Image(systemName: icon).font(.system(size: 12.5, weight: .bold))
                }
                Text(title).font(.system(size: 15, weight: .bold))
            }
            .foregroundColor(foreground)
            .frame(width: 196, height: 50)
            .background(background)
            .overlay(Capsule().strokeBorder(borderColor, lineWidth: 1.2))
            .contentShape(Capsule())
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .onHover { hovering = $0 }
    }

    private var enabled: Bool {
        if model.phase == .idle { return model.canStart }
        return model.phase == .recording
    }

    private var title: String {
        switch model.phase {
        case .idle: return "开始录制"
        case .starting: return "正在启动…"
        case .recording: return "停止录制"
        case .stopping: return "正在保存…"
        }
    }

    private var iconName: String? {
        switch model.phase {
        case .idle: return "record.circle.fill"
        case .recording: return "stop.fill"
        default: return nil
        }
    }

    private var foreground: Color {
        switch model.phase {
        case .idle: return model.canStart ? .white : Theme.muted
        case .recording: return Color(hex: 0xFFE3DF)
        default: return Color(hex: 0x93A6BD)
        }
    }

    @ViewBuilder
    private var background: some View {
        if model.phase == .idle {
            if model.canStart {
                Capsule().fill(Theme.accentGradient).brightness(hovering ? 0.06 : 0)
            } else {
                Capsule().fill(Color(hex: 0x1C2734))
            }
        } else if model.phase == .recording {
            Capsule().fill(hovering ? Color(hex: 0x351D23) : Color(hex: 0x26181D))
        } else {
            Capsule().fill(Color(hex: 0x1B2633))
        }
    }

    private var borderColor: Color {
        switch model.phase {
        case .idle: return model.canStart ? Color.clear : Color(hex: 0x2A3B4E)
        case .recording: return Theme.accent.opacity(0.78)
        default: return Color(hex: 0x2A3C50)
        }
    }
}

// MARK: - Settings page

struct SettingsView: View {
    @EnvironmentObject var model: RecorderModel
    let onBack: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            PageHeader(title: "设置", subtitle: "保存位置、全局热键与录制引擎") {
                BackButton(action: onBack)
            }
            Spacer().frame(height: 14)
            ScrollView {
                VStack(alignment: .leading, spacing: 0) {
                    saveSection
                    settingsDivider
                    minimizeSection
                    settingsDivider
                    hotkeySection
                    settingsDivider
                    engineSection
                    Text("所有画面与声音均在本机处理，不会上传到任何服务器。")
                        .font(.system(size: 10.5))
                        .foregroundColor(Theme.muted)
                        .padding(.top, 18)
                }
                .padding(20)
                .frame(maxWidth: .infinity, alignment: .leading)
                .background(RoundedRectangle(cornerRadius: 17, style: .continuous).fill(Theme.card))
                .overlay(RoundedRectangle(cornerRadius: 17, style: .continuous).strokeBorder(Theme.border, lineWidth: 1))
            }
            .scrollIndicators(.hidden)
        }
        .padding(.horizontal, 22)
        .padding(.top, 18)
        .padding(.bottom, 16)
        .frame(width: 828, height: 680, alignment: .topLeading)
    }

    private var settingsDivider: some View {
        Rectangle().fill(Color(hex: 0x1B2A3B)).frame(height: 1).padding(.vertical, 16)
    }

    private func sectionTitle(_ text: String) -> some View {
        HStack(spacing: 8) {
            RoundedRectangle(cornerRadius: 1.5).fill(Theme.accent).frame(width: 3, height: 13)
            Text(text).font(.system(size: 12.5, weight: .semibold)).foregroundColor(Color(hex: 0xCFDAE8))
        }
    }

    private var saveSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            sectionTitle("保存位置")
            HStack(spacing: 8) {
                HStack(spacing: 9) {
                    Image(systemName: "folder.fill").font(.system(size: 13)).foregroundColor(Color(hex: 0xFF8071))
                    Text(model.outputFolder)
                        .font(.system(size: 11.5))
                        .foregroundColor(Theme.text2)
                        .lineLimit(1)
                        .truncationMode(.middle)
                    Spacer(minLength: 0)
                }
                .padding(.horizontal, 12)
                .frame(maxWidth: .infinity, minHeight: 38, maxHeight: 38)
                .background(RoundedRectangle(cornerRadius: 9, style: .continuous).fill(Theme.input))
                .overlay(RoundedRectangle(cornerRadius: 9, style: .continuous).strokeBorder(Color(hex: 0x1F2F43), lineWidth: 1))
                SoftButton(title: "更改文件夹", primary: true) { model.chooseOutputFolder() }
                SoftButton(title: "打开", primary: false) { model.openOutputFolder() }
            }
        }
    }

    private var minimizeSection: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 3) {
                Text("开始录制时最小化窗口").font(.system(size: 13, weight: .semibold)).foregroundColor(Theme.text)
                Text("开始后自动最小化，游戏中按全局热键即可停止并保存").font(.system(size: 10.5)).foregroundColor(Theme.muted)
            }
            Spacer(minLength: 8)
            Toggle("", isOn: $model.minimizeOnStart)
                .labelsHidden()
                .toggleStyle(.switch)
                .tint(Theme.accent)
                .controlSize(.small)
        }
    }

    private var hotkeySection: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline) {
                sectionTitle("全局热键")
                Spacer(minLength: 8)
                Text("窗口最小化时同样生效；部分 Mac 键盘需按 fn + F9").font(.system(size: 10)).foregroundColor(Theme.muted)
            }
            HStack(spacing: 8) {
                ForEach(0..<kHotkeyLabels.count, id: \.self) { index in
                    ChipButton(title: kHotkeyLabels[index], selected: model.hotkeyIndex == index, enabled: !model.locked) {
                        model.changeHotkey(index: index)
                    }
                    .frame(width: 70)
                }
                Spacer(minLength: 0)
            }
            if model.hotkeyRegistered {
                Text("\(kHotkeyLabels[model.hotkeyIndex]) 已启用 · 随时开始或停止录制")
                    .font(.system(size: 10.5, weight: .medium))
                    .foregroundColor(Theme.green)
            } else {
                Text(model.hotkeyMessage.isEmpty ? "热键不可用，请选择其他按键" : model.hotkeyMessage)
                    .font(.system(size: 10.5, weight: .medium))
                    .foregroundColor(Theme.red)
            }
        }
    }

    private var engineSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            sectionTitle("录制引擎")
            engineRow(label: "视频编码", value: "VideoToolbox H.264 High · 硬件加速")
            engineRow(label: "画面捕获", value: "ScreenCaptureKit · GPU 纹理流 · 显示器 / 单窗口")
            engineRow(label: "系统声音", value: "ScreenCaptureKit 系统音频 · 48 kHz 立体声 · AAC 256 kbps")
            engineRow(label: "输出格式", value: "MP4 · H.264 High Profile · 4–120 Mbps")
            engineRow(label: "运行环境", value: "macOS 13+ · Apple Silicon / Intel 通用二进制")
        }
    }

    private func engineRow(label: String, value: String) -> some View {
        HStack(alignment: .top, spacing: 0) {
            Text(label).font(.system(size: 11)).foregroundColor(Theme.muted).frame(width: 92, alignment: .leading)
            Text(value).font(.system(size: 11.5)).foregroundColor(Theme.text2).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 0)
        }
    }
}
