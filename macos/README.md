# 瞬录 macOS 版

原生 **Swift / SwiftUI** 实现，界面与 Windows 版保持一致，使用 Apple 官方低开销采集与编码框架：

- **ScreenCaptureKit**：捕获整个显示器或单个应用窗口，同时捕获系统音频（macOS 13 Ventura 及以上）。
- **AVAssetWriter + VideoToolbox**：硬件 H.264 High Profile 编码（最高 4096×2304，4–120 Mbps）+ AAC 256 kbps，输出标准 MP4。
- **30 / 60 / 90 / 120 / 144 / 165 / 240 FPS 目标帧率**，输出分辨率支持 原始 / 4K / 2K / 1080p / 720p（保持宽高比与偶数尺寸）。
- 深色中文界面：显示器 / 应用窗口列表、参数卡片、全局热键 F8–F11、保存文件夹选择、系统声音开关、捕获鼠标指针开关、开始后最小化。
- **通用二进制**：同时支持 Apple Silicon（arm64）与 Intel（x86_64），最低 macOS 13.0。

## 下载与首次启动

1. 从 GitHub Releases 下载 `ShunluRecorder-vX.Y.Z-macOS-universal.zip`，解压后把 `ShunluRecorder.app` 拖入“应用程序”。
2. 本项目的 CI 使用 **ad-hoc 签名**，没有 Apple Developer ID 证书，也没有经过 Apple 公证。首次打开时请在访达中 **右键 → 打开**，或在“系统设置 → 隐私与安全性”中点击“仍要打开”。
3. 首次启动后，点击“重新检测”/开始录制时，macOS 会请求 **屏幕录制** 权限。请在“系统设置 → 隐私与安全性 → 屏幕录制”中打开“瞬录”的开关；授权后如果列表仍为空，请退出并重新打开应用。
4. ScreenCaptureKit 的系统音频捕获包含在屏幕录制权限中，不需要额外申请麦克风权限。

> 如果系统设置里没有出现“瞬录”，请先在应用内触发一次刷新来源/开始录制，让系统登记权限请求，再回到设置中开启。

## 使用

1. 选择“显示器”或“应用窗口”。切到“应用窗口”时会自动刷新当前屏幕上的可见窗口。
2. 选择帧率、画质与输出分辨率；“录制电脑声音”默认开启。
3. 点击 **开始录制**，或按 **F8–F11** 中当前设置的全局热键（默认 F9）。再次点击 **停止录制** 或按热键即可停止，MP4 自动保存。
4. 默认保存位置为“影片/Shunlu”（`~/Movies/Shunlu`）。右上角“录制文件夹”可在访达中打开；保存完成后点击底部状态栏可在访达中定位文件。

### 全局热键说明

- 默认 F9，可在设置中换成 F8 / F10 / F11。
- 部分 Mac 键盘（尤其是笔记本内置键盘）默认把 F1–F12 作为媒体键，需要按 **fn + F9**，或在“系统设置 → 键盘”中开启“将 F1、F2 等键用作标准功能键”。
- 热键使用 Carbon `RegisterEventHotKey`，不需要辅助功能或输入监控权限。

## 从源码构建

要求：macOS 13+、已安装 Xcode Command Line Tools（`xcode-select --install`）。无需 CocoaPods、SwiftPM 依赖或第三方库。

```bash
bash macos/build.sh
```

脚本会：

1. 用 `swiftc` 分别编译 `arm64-apple-macos13.0` 与 `x86_64-apple-macos13.0`，再用 `lipo` 合并为通用二进制；
2. 组装 `ShunluRecorder.app`（`Info.plist`、用 `sips` + `iconutil` 生成的 `AppIcon.icns`、内嵌说明与许可证）；
3. 使用 `codesign --sign -` 做 ad-hoc 签名并校验；
4. 用 `ditto` 生成 `macos/dist/ShunluRecorder-macOS-universal.zip`。

本地运行：

```bash
open macos/dist/ShunluRecorder.app
```

## 目录

```text
macos/
├─ Sources/
│  ├─ ShunluRecorderApp.swift   @main SwiftUI App、单窗口 Scene
│  ├─ ContentView.swift         Sidebar / 录制页 / 设置页 / 组件
│  ├─ RecorderModel.swift       状态机、来源枚举、权限、热键、文件与状态
│  ├─ ScreenRecorder.swift      ScreenCaptureKit + AVAssetWriter 录制引擎
│  ├─ GlobalHotKey.swift        Carbon 全局热键
│  └─ Models.swift              设置/来源/主题/工具函数
├─ Info.plist                   App Bundle 信息（macOS 13+，com.shunlu.recorder）
└─ build.sh                     通用二进制构建、打包、ad-hoc 签名
```

## 与 Windows 版的差异

- macOS 版基于 ScreenCaptureKit，不需要也不使用 WGC / DXGI / GDI 回退链。
- ScreenCaptureKit 只在实际有新画面帧时交付样本；停止时会把最后一帧延续到停止时刻，因此静态画面下文件更小、时间线仍然完整。**实际帧率受显示器刷新率、画面变化和编码器能力限制**；选择高于刷新率的目标帧率不会产生超过显示刷新率的独立帧（不会像 Windows 版那样由节奏线程合成 240 FPS 重复帧）。
- H.264 输出上限为 4096×2304，因此 5K/6K 显示器选择“原始”时会自动等比缩到该范围内；码率上限为 120 Mbps。
- 仅支持 SDR / 8-bit 4:2:0 H.264；不录制 HDR 元数据。
- 目前不包含摄像头、麦克风、暂停/继续、定时录制与直播推流。
- 发布包为 ad-hoc 签名，未公证。若面向普通用户公开分发，建议在具备 Apple Developer Program 账号后改为 Developer ID Application 签名并提交 `notarytool` 公证，同时在 `build.sh` 中补充 hardened runtime 与相应权限配置。

## 已知限制与排查

- **列表为空 / 提示需要权限**：到“系统设置 → 隐私与安全性 → 屏幕录制”中允许“瞬录”，退出应用后重新打开。
- **“所选窗口已关闭”**：窗口在开始录制前被关闭或最小化，点击刷新后重选。
- **无法写入保存目录**：在设置中点击“更改文件夹”，选择有写权限的目录（默认是 `~/Movies/Shunlu`）。
- **无系统声音**：确认“录制电脑声音”为开启状态且 macOS 版本为 13+；部分受 DRM 保护的播放内容不会被系统音频捕获。
- **热键无反应**：尝试 `fn + F9`，或在设置中改选 F8 / F10 / F11。
