# 瞬录 Shunlu Recorder

**高性能、低占用的 Windows / macOS 游戏录制工具。** Windows 版优先使用 Windows Graphics Capture（WGC），在 GPU 上完成缩放与 BGRA → NV12 转换，再由硬件 H.264 编码器编码；系统声音通过 WASAPI 回环捕获。macOS 版使用原生 Swift / SwiftUI，基于 ScreenCaptureKit 与 VideoToolbox。两个平台都输出标准 MP4（H.264 + AAC），系统声音开箱即录。

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Platform: Windows 10/11 x64](https://img.shields.io/badge/Platform-Windows%2010%2F11%20x64-0078D6.svg)](#)
[![Platform: macOS 13+](https://img.shields.io/badge/Platform-macOS%2013%2B%20Universal-111111.svg)](#)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)](#)
[![Build](https://github.com/xaio-Qe/ShunluRecorder/actions/workflows/build.yml/badge.svg)](https://github.com/xaio-Qe/ShunluRecorder/actions/workflows/build.yml)

![瞬录录制界面](assets/ui_record.png)

## 功能一览（Windows 版）

| 模块 | 说明 |
| --- | --- |
| 录制目标 | 显示器 / 应用窗口；窗口列表自动过滤系统壳层，切换页签时自动刷新 |
| 画面捕获 | **WGC 优先**，自动回退 **DXGI Desktop Duplication**，再回退 **GDI BitBlt**；远程桌面、虚拟机、WGC 被系统拒绝时仍可录制 |
| 帧率 | 30 / 60 / 90 / 120 / 144 / 165 / 240 FPS 恒定帧率输出；采集帧与节奏线程解耦，240 FPS 也能按实时时间线输出 |
| 画质 | H.264 High Profile；标准 / 高画质 / 极致（0.08 / 0.14 / 0.24 bit/pixel，4–160 Mbps） |
| 输出分辨率 | 原始 / 4K / 2K / 1080p / 720p；保持宽高比并取偶数尺寸（例如 1920×1200 选 1080p 输出 1728×1080） |
| 色彩与编码 | GPU 内 BT.709 限定范围 NV12 转换，NV12 直接送入硬件编码器，避免 CPU 颜色转换 |
| 系统声音 | WASAPI Loopback 捕获默认输出设备；48 kHz 立体声 AAC 256 kbps；无声时自动补静音保持 A/V 同步 |
| 操控 | 全局热键 F9（可改 F8–F11）；可选鼠标指针捕获；可选“开始录制时最小化窗口” |
| 界面 | 中文深色界面，Per-Monitor V2 DPI 适配，GDI+ 抗锯齿自绘，独立图标与清单 |
| 文件管理 | 默认保存到“视频\Shunlu”；自动命名 `Shunlu_YYYYMMDD_HHMMSS.mp4`；一键打开文件夹并定位文件 |

> 截图中的硬件编码器为测试机检测结果；实际以本机 Media Foundation 可用编码器为准。

## macOS 版

仓库包含独立的原生 macOS 版，位于 [`macos/`](macos/README.md)，与 Windows 版保持相同的界面结构和操作习惯：

- **采集**：ScreenCaptureKit 捕获显示器或单个应用窗口（GPU 纹理流），同时捕获系统音频；不需要安装虚拟声卡。
- **编码**：AVAssetWriter + VideoToolbox 硬件 H.264 High Profile（4–120 Mbps），AAC 256 kbps，输出 MP4；最高 4096×2304。
- **规格**：30 / 60 / 90 / 120 / 144 / 165 / 240 FPS 目标帧率；原始 / 4K / 2K / 1080p / 720p 输出分辨率（保持宽高比与偶数尺寸）。
- **操控**：深色中文 SwiftUI 界面；F8–F11 全局热键（Carbon `RegisterEventHotKey`，默认 F9）；开始录制时最小化；捕获鼠标指针开关；保存文件夹选择。
- **分发**：Apple Silicon + Intel 通用二进制（GitHub Actions macOS runner 交叉编译 + `lipo`），最低 macOS 13 Ventura；CI 中 ad-hoc 签名。

从 Releases 下载 `ShunluRecorder-vX.Y.Z-macOS-universal.zip`，解压后将 `ShunluRecorder.app` 拖入“应用程序”。由于没有 Developer ID 公证，首次打开请在访达中 **右键 → 打开**；随后按提示在“系统设置 → 隐私与安全性 → 屏幕录制”中授权（详见 [macos/README.md](macos/README.md)）。

macOS 版构建（需要 Xcode Command Line Tools）：

```bash
bash macos/build.sh
```

## 下载

- **Windows 绿色版**：前往仓库的 **Releases** 页面下载最新 `ShunluRecorder-vX.Y.Z-win64.zip`。
- **macOS 通用版**：下载 `ShunluRecorder-vX.Y.Z-macOS-universal.zip`（Apple Silicon / Intel，macOS 13+）。
- **自己构建**：Windows 见[从源码构建](#从源码构建)，macOS 运行 `bash macos/build.sh`。
- GitHub Actions 的每次构建也会上传 `ShunluRecorder-win64` 与 `ShunluRecorder-macOS-universal` artifact，可在对应工作流运行页面下载。

## 快速开始（Windows 版）

1. 运行 `ShunluRecorder.exe`（Releases 中的绿色版，或本地构建的 `dist\ShunluRecorder\ShunluRecorder.exe`）。
2. 在“录制画面”中选择 **显示器** 或 **应用窗口**。
3. 选择帧率、画质、输出分辨率；确认“录制电脑声音”开关处于开启状态。
4. 点击 **开始录制** 或按 **F9**。再次点击 **停止录制** 或按 **F9**，程序会自动封装并保存 MP4。
5. 点击右上角 **录制文件夹** 打开保存位置；“设置”中可更改保存目录、热键和最小化行为。

录制过程中可以最小化窗口或切回游戏；全局热键在窗口最小化、游戏全屏时仍然有效。保存完成后，底部状态栏会显示文件大小，点击状态区域即可在资源管理器中定位文件。

## 推荐参数

| 场景 | 分辨率 | 帧率 | 画质 | 目标码率（约） |
| --- | --- | --- | --- | --- |
| 游戏集锦 / 上传视频平台 | 1080p | 60 | 高画质 | 17.4 Mbps |
| 2K 高刷显示器日常录制 | 2560×1440 | 120 | 高画质 | 61.9 Mbps |
| 2K 高刷显示器极致画质 | 2560×1440 | 120 | 极致 | 106.2 Mbps |
| 4K 60 帧 | 3840×2160 | 60 | 高画质 | 69.7 Mbps |
| 4K 高动态游戏 | 3840×2160 | 60 | 极致 | 119.4 Mbps |
| 240 Hz 电竞 | 1920×1080 | 240 | 高画质 | 69.7 Mbps |
| 小体积 / 长时间录制 | 1080p | 60 | 标准 | 10.0 Mbps |

目标码率按 `宽 × 高 × FPS × bit/pixel` 计算，并限制在 4–160 Mbps。H.264 采用 VBR，静态画面实际码率通常低于目标值。码率越高，回放设备与上传平台的兼容性要求越高；上传视频平台前建议使用“高画质”。

## 性能设计

```text
WGC / DXGI / GDI 采集
        │  BGRA 纹理
        ▼
D3D11 Video Processor（GPU：缩放 + BGRA → BT.709 NV12）
        │  NV12 回读（1.5 byte/pixel，读回线程独立）
        ▼
帧节奏线程（高精度可等待计时器，恒定 FPS 时间戳）
        │  入队（有界队列，最多 96 帧）
        ▼
编码线程（唯一持有 IMFSinkWriter，MTA）
        │  NV12 → 硬件 H.264 High（自动选择所需 Level，含 6.1/6.2）
        ▼
MP4（H.264 + AAC 256k）
```

关键点：

- **WGC** 直接产出 D3D11 纹理，事件驱动；关闭黄框（Windows 11 支持时）并可选择是否包含鼠标指针。
- **GPU 颜色转换**：D3D11 Video Processor 在显卡上完成缩放与 BGRA→NV12；编码器直接吃 NV12，不再走 RGB32 软件转换。
- **读回与节奏解耦**：独立读回线程处理 GPU 同步（`CopyResource` + 暂存纹理 `Map`），节奏线程只负责按时间戳送帧；采集帧率低于目标帧率时复制上一帧，保证输出时基与音频一致。
- **单线程编码器所有权**：`IMFSinkWriter` 只在一个 MTA 编码线程中创建、写入、封装；音视频生产线程仅向有界队列投递采样，避免跨线程/跨套间调用带来的卡顿和死锁。
- **可靠的多线程 D3D11**：创建 D3D11 设备后启用 `ID3D10Multithread::SetMultithreadProtected(TRUE)`，确保采集线程与读回线程共享立即上下文时的正确性。
- **H.264 Level 自动选择**：按宏块数和宏块率选择最低可用 Level；例如 1920×1200@240 自动使用 Level 6.1，不再被编码器默认等级拒绝。
- **WASAPI 回环**：优先请求引擎自动转换为 48 kHz/16-bit/立体声；若设备不支持则回退到手动混音/重采样（覆盖 16/24/32-bit 整数、32/64-bit 浮点及多声道下混）。静音期间按 QPC 时钟补零，停止时补齐尾部静音。

## 捕获后端与兼容性

| 后端 | 触发条件 | 特点 |
| --- | --- | --- |
| Windows Graphics Capture | 默认，Windows 10 1903+ 且系统允许 | GPU 纹理捕获，开销低，支持鼠标指针、窗口尺寸变化自适应，可关闭捕获边框 |
| DXGI Desktop Duplication | WGC 被拒绝或不可用 | GPU 桌面复制，仍保持低开销；窗口模式从桌面帧裁剪窗口区域；不包含鼠标指针 |
| GDI BitBlt | 前两者都不可用 | 兼容性兜底，性能较低，目标帧率受 CPU 与桌面合成限制；不包含鼠标指针 |

> 本项目的测试环境是一台远程/虚拟桌面，WGC 的 `CreateForMonitor` / `CreateForWindow` 返回 `E_ACCESSDENIED`（0x80070005），因此自动化测试实际走的是 **DXGI Desktop Duplication** 后端。自动化测试验证了该回退链路的录制、画面方向、缩放、高帧率、系统声音与界面点击流程；WGC 主路径按标准 C++/WinRT 流程实现，在普通本地桌面会话中应作为首选自动启用。

其他说明：

- WGC 后端支持窗口缩放时的缩放/信箱化；DXGI/GDI 窗口回退按开始录制时的窗口尺寸裁剪，窗口移动会跟随，但改变窗口宽高或跨显示器时不保证完整重采样。
- 仅支持 SDR（8-bit NV12，4:2:0）；HDR 内容会按 SDR 管线录制，不保留 HDR 元数据。
- 不包含摄像头、麦克风混音、暂停/继续、定时录制与直播推流。
- 硬件编码器由 Media Foundation 自动选择（如 NVIDIA H.264 Encoder MFT、Intel Quick Sync、AMD VCE）；硬件不可用时回退到软件 H.264 编码器。
- 在 Windows 10 1903 以下或 WGC 被禁用的系统上，程序自动使用 DXGI/GDI 后端。

## 设置与数据

- 配置写入注册表 `HKCU\Software\ShunluRecorder`（捕获模式、帧率、画质、分辨率、系统声音、鼠标指针、热键、最小化、输出目录）。
- 默认输出目录为系统“视频”库下的 `Shunlu` 文件夹；若该位置不可写，会回退到 `%LOCALAPPDATA%\Shunlu\Recordings`，再回退到程序目录下的 `Recordings`。
- 录制文件为标准非分片 MP4；异常断电可能导致文件未完成封装，正常停止或关闭窗口会自动封装。

## 命令行（诊断与自动化测试）

`ShunluRecorder.exe` 同时提供以下开发者选项，便于在无人值守环境验证录制引擎：

```powershell
# 检测 WGC 支持、硬件编码器、显示器与系统声音（写入 JSON）
.\ShunluRecorder.exe --diagnose .\diag.json

# 无界面录制：输出文件 时长(秒) 帧率 画质(0/1/2) 分辨率(0原始/1 4K/2 2K/3 1080p/4 720p) 音频(0/1) 目标(display/window) [窗口标题关键字]
.\ShunluRecorder.exe --selftest .\test_120.mp4 5 120 1 0 1 display
.\ShunluRecorder.exe --selftest .\window.mp4 3 60 1 0 0 window "Shunlu Test Pattern"

# 真实窗口 + 真实按钮命中路径的界面自测（结果写入 OUT_DIR\uitest_result.json）
.\ShunluRecorder.exe --uitest .\uitest 3

# 离屏渲染界面截图
.\ShunluRecorder.exe --screenshot .\ui_record.png record 1.25
.\ShunluRecorder.exe --screenshot .\ui_settings.png settings 1.25
```

`--selftest` 会在输出文件旁生成 `*.result.json`，包含 `ok`、`frames`、`outWidth/outHeight`、`bitrate`、`backend`、`audioStream`、`error` 等字段。

环境变量 `SHUNLU_LOG=<路径>` 可开启引擎日志（诊断启动、后端选择、编码器初始化、停止与封装流程）；默认不写任何日志文件。

## 从源码构建

以下为 Windows 版构建步骤；macOS 版请使用上文 `bash macos/build.sh`（详见 [macos/README.md](macos/README.md)）。

环境要求：

- Windows 10 1903+ / Windows 11 x64
- Visual Studio 2022（“使用 C++ 的桌面开发”工作负载，MSVC x64 工具链）
- Windows 10/11 SDK（含 `cppwinrt.exe` 与 `Windows.winmd`）

```powershell
cd GameRecorder
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Clean
```

构建脚本会：

1. 从 Windows SDK 生成 C++/WinRT 投影（若缺失）；
2. 调用 `vcvars64.bat`、`cl.exe`、`rc.exe`、`link.exe` 直接编译、嵌入图标/清单并链接；
3. 输出 `dist\ShunluRecorder\ShunluRecorder.exe` 并复制说明文档与截图。

`CMakeLists.txt` 也随源码提供，适合在标准 CMake/Ninja 环境（如开发者命令行）中使用；`build.ps1` 是不依赖 CMake 的规范构建入口。

### 持续集成与发布

- `.github/workflows/build.yml`：在 `main` 分支推送、Pull Request 和手动触发时，并行执行两个任务：
  - `build`（`windows-latest`）：MSVC 干净构建，验证 `--diagnose` 与离屏界面渲染，上传 Windows 绿色版 artifact；
  - `macos`（GitHub Actions macOS runner）：`bash macos/build.sh` 交叉编译 arm64 + x86_64 通用二进制，校验 Info.plist、ad-hoc 签名与 `lipo` 架构，上传 macOS 通用版 artifact。
- `.github/workflows/release.yml`：推送形如 `v1.1.0` 的标签时并行构建 Windows 与 macOS 压缩包，由统一的 `publish` 任务创建 GitHub Release 并附上 `ShunluRecorder-v1.1.0-win64.zip` 与 `ShunluRecorder-v1.1.0-macOS-universal.zip`。

发布新版本只需：

```powershell
git tag v1.1.0
git push origin v1.1.0
```

## 目录结构

```text
GameRecorder/
├─ src/                  C++20 源码、资源、清单
│  ├─ app.cpp / app.h    自绘 Win32 界面、交互与状态机
│  ├─ recorder.cpp/.h    捕获后端、GPU NV12 管线、节奏、单线程 SinkWriter、诊断
│  ├─ audio_capture.cpp/.h  WASAPI 回环、自动转换/手动重采样、静音填充
│  ├─ sources.cpp/.h     显示器与可见窗口枚举
│  ├─ settings.cpp/.h    注册表配置
│  ├─ util.cpp/.h        格式化、路径、Shell、调试日志
│  └─ app.rc / app.manifest / app.ico / resource.h
├─ assets/               图标、界面截图
├─ macos/                原生 macOS 版（Swift / SwiftUI、Info.plist、build.sh、说明）
├─ tools/                图标生成脚本、动画测试窗口源码
├─ tests/                冒烟验证脚本
├─ .github/              构建/发布工作流、Issue 与 PR 模板
├─ build.ps1             规范构建入口（MSVC 直接构建）
├─ CMakeLists.txt        可选的 CMake 构建定义
├─ QUICKSTART.txt        随绿色版分发的快速上手说明
├─ LICENSE               MIT 许可证
├─ CONTRIBUTING.md       贡献指南
├─ SECURITY.md           安全问题私密报告流程
├─ CHANGELOG.md          版本更新记录
└─ dist/ShunluRecorder/  本地构建产物（已在 .gitignore 中忽略）
```

## Windows 实测记录（本机）

测试环境：Windows 11 Build 26300、NVIDIA GeForce RTX 4060 Laptop GPU、1920×1200 @ 165 Hz 虚拟/远程桌面。由于 WGC 被会话策略拒绝，以下均使用 DXGI 回退后端，硬件编码器为 `NVIDIA H.264 Encoder MFT`。

| 用例 | 结果 |
| --- | --- |
| 1920×1200 @ 60 FPS，高画质，系统声音 | 4.0 秒写入 241 帧，视频 13.3 Mbps、AAC 256 kbps；音频检测到有效信号（非静音） |
| 1728×1080 @ 60 FPS（1080p 档），系统声音 | 3.0 秒写入 182 帧；输出 1728×1080、8:5；音视频同步封装 |
| 1920×1200 @ 120 FPS，极致，系统声音 | 4.0 秒写入 482 帧；视频 120 fps，音视频时长均为约 4.02 秒 |
| 1920×1200 @ 240 FPS，极致 | 2.0 秒写入 485 帧；视频 240 fps、2.02 秒，节奏线程按实时时间线输出（不再因读回同步掉到约 167 fps） |
| 窗口捕获（动画测试窗口） | 962×638 @ 60 FPS；画面方向、四角标记、颜色与动画帧号正确 |
| CPU 占用（60 FPS，1200p，高画质，系统声音） | 平均约 0.52 个逻辑核（单核 52%），峰值工作集约 130 MB |
| CPU 占用（120 FPS，1200p，极致，系统声音） | 平均约 0.63 个逻辑核（单核 63%），峰值工作集约 134 MB |
| 界面端到端自测 | 真实窗口创建、按钮点击命中、开始/停止、自动保存、状态恢复全部通过；结果见 `build/uitest/uitest_result.json`（运行 `--uitest` 后生成） |

CPU 数据为 `Get-Process` 的 `TotalProcessorTime` 相对墙钟的均值，仅用于相对比较；不同 CPU、GPU 驱动和捕获后端会有差异。优化前同一 60 FPS 用例约占用 1.78 个逻辑核，GPU NV12 转换 + 解耦读回后降至约 0.52 个逻辑核。

## 设计取舍与已知限制

- 录制编码在 8-bit 4:2:0 的 H.264 上完成，这是为了最大化显卡编码器兼容性和硬件加速效率；对需要后期调色或 HDR 的用户，建议同时保留原始素材。
- 帧率高于桌面刷新率时（例如 165 Hz 桌面选 240 FPS），多出的帧为上一帧的复制，时间戳仍按目标 FPS 严格递增，因此播放时长和音频不会缩短。
- WGC 路径关闭黄框依赖 Windows 11 的 `IsBorderRequired`；旧系统会忽略该设置并保留系统级捕获边框。
- DXGI/GDI 回退不绘制鼠标指针；如需指针，请在普通桌面会话中使用 WGC 后端。
- 关闭“录制电脑声音”后输出为纯视频 MP4；系统声音设备在录制中断开时，视频继续录制并提示“系统声音中断”，已有音频保留至中断时刻。
- 240 FPS 及以上对编码器等级和硬件能力要求更高；程序会自动选择 H.264 Level，极端分辨率（如 8K 高帧率）可能被编码器拒绝并在界面给出错误。

## 参与贡献

欢迎提交 Bug 报告、功能建议与 Pull Request：

- 提交前请阅读 [CONTRIBUTING.md](CONTRIBUTING.md)；
- Bug 报告请使用仓库的 Issue 模板，并删除日志/截图中的个人隐私；
- 安全问题请按 [SECURITY.md](SECURITY.md) 私密披露，不要公开粘贴利用细节。

## 开源协议与第三方

本项目以 [MIT License](LICENSE) 开源。你可以自由使用、修改、再分发，包括商业用途，但需保留版权与许可声明。

本项目为原创实现，不包含第三方运行库；仅使用 Windows SDK / 操作系统自带 API（Direct3D 11、DXGI、Media Foundation、WASAPI、Windows Graphics Capture、GDI+）。图标与界面图形均为项目内脚本/代码生成。
