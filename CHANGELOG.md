# 更新日志

## v1.1.0 — 2026-12-28

### 新增

- **macOS 原生版**：`macos/` 下的 Swift / SwiftUI 应用，支持 macOS 13+，同时支持 Apple Silicon 与 Intel（通用二进制）。
- 使用 ScreenCaptureKit 捕获显示器 / 应用窗口与系统音频，VideoToolbox 硬件 H.264 High + AAC 256 kbps 输出 MP4。
- macOS 版支持 30–240 目标帧率、原始 / 4K / 2K / 1080p / 720p 输出分辨率、F8–F11 全局热键、保存文件夹选择与“开始录制时最小化窗口”。
- 新增 macOS 专用说明 [`macos/README.md`](macos/README.md) 与 1024px 应用图标源文件。

### 构建与发布

- Build 工作流新增 `macos` 任务：在 GitHub Actions macOS runner 上交叉编译通用二进制、校验 Info.plist、ad-hoc 签名与 `lipo` 架构。
- Release 工作流改为 Windows + macOS + 统一发布三个任务；推送 `v*` 标签时同时发布 `ShunluRecorder-vX.Y.Z-win64.zip` 与 `ShunluRecorder-vX.Y.Z-macOS-universal.zip`。
- Windows 可执行文件、清单与界面版本号更新为 1.1.0；功能与 1.0.0 保持一致。

## v1.0.0 — 2026-12-28

首个公开版本。

### 新增

- 自绘深色 Win32 界面，Per-Monitor V2 DPI 适配，独立图标与清单。
- 显示器 / 应用窗口录制；窗口列表自动刷新并过滤系统壳层。
- 三级捕获后端：Windows Graphics Capture → DXGI Desktop Duplication → GDI BitBlt，自动回退。
- GPU 侧缩放与 BGRA → BT.709 NV12 转换，NV12 直接送入 Media Foundation 硬件 H.264 编码器。
- 30 / 60 / 90 / 120 / 144 / 165 / 240 FPS 恒定帧率输出；读回线程与节奏线程解耦。
- H.264 Level 自动选择（含 Level 6.1/6.2），支持 1920×1200@240 等高负载组合。
- 画质预设（标准 / 高画质 / 极致，4–160 Mbps）与输出分辨率预设（原始 / 4K / 2K / 1080p / 720p）。
- WASAPI 回环系统声音捕获；48 kHz 立体声 AAC 256 kbps；静音自动补齐；设备中断提示。
- 单线程 MTA 编码队列（`IMFSinkWriter` 仅由一个线程持有），有界队列与优雅停止。
- F9 全局热键（可改 F8–F11）、开始录制时最小化、捕获鼠标指针开关、注册表配置持久化。
- 命令行工具：`--diagnose`、`--selftest`、`--uitest`、`--screenshot`。
- 自动化冒烟脚本、GitHub Actions 构建与标签发布工作流。

### 修复与优化

- 移除 `IMFSinkWriter` 的跨线程直接调用，消除编码卡顿与停止死锁。
- 启用 `ID3D10Multithread::SetMultithreadProtected(TRUE)`，修复跨线程 D3D11 立即上下文导致的设备错误。
- 移除会触发编码器停滞的输入/输出色彩属性组合，改用 GPU NV12 管线解决色彩转换与性能问题。
- 修正 RGB32 输入的行序问题（最终方案不再使用 RGB32，而由 GPU 直接输出 NV12）。
- NV12 管线 + 解耦读回将 1200p 60 FPS 系统声音录制的 CPU 占用从约 1.78 个逻辑核降至约 0.52 个逻辑核。
