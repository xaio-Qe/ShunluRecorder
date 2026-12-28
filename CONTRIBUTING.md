# 参与贡献

感谢你愿意改进 **瞬录 Shunlu Recorder**！无论是 Bug 报告、功能建议、文档修正还是代码提交都非常欢迎。

## 提交 Issue

- 使用仓库的 Issue 模板（Bug 报告 / 功能建议）。
- Bug 报告请尽量提供：
  - Windows 版本（`winver`）与显卡 / 驱动版本；
  - 捕获目标（显示器 / 窗口）、帧率、画质、分辨率、是否开启系统声音；
  - 是否在远程桌面或虚拟机中运行；
  - 程序显示的错误信息或 `--diagnose` 生成的 JSON（注意删除其中你不希望公开的设备信息）；
  - 如可能，附上 `SHUNLU_LOG` 诊断日志的相关片段。
- 请不要在 Issue 中粘贴任何个人隐私、聊天内容或包含他人画面的录屏文件。

## 提交 Pull Request

1. Fork 本仓库并从 `main` 创建分支，例如 `fix/audio-device-change` 或 `feat/feature-name`。
2. 保持改动聚焦，一个 PR 解决一个问题；不要混入格式化全仓库、重命名无关文件等噪声。
3. 代码要求：
   - C++20，保持现有 Win32 / D3D11 / Media Foundation 风格，不引入不必要的第三方依赖；
   - 新增 UI 文案请使用简体中文，并在高 DPI 下检查布局；
   - 涉及录制引擎、GPU 管线、编码或音频线程的改动，请在 PR 中说明线程归属与停止时序；
   - 不要在 PR 中提交 `build/`、`dist/`、`release/`、测试录屏、`.exe` 或其他二进制产物。
4. 本地验证（Windows 10/11 + Visual Studio 2022 C++ 工作负载 + Windows SDK）：

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Clean
   powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\smoke.ps1 -Seconds 3
   ```

   - 若你的环境没有可用的音频输出设备，`smoke.ps1` 仍应通过；请在 PR 中注明未验证系统声音。
   - 如改动涉及特定分辨率 / 帧率（如 240 FPS、4K、窗口尺寸变化），请附带 `--selftest` 生成的 `*.result.json` 摘要。
5. 在 PR 描述中说明：改了什么、为什么、如何验证、可能的风险或未覆盖的场景。

## 提交信息

建议使用 Conventional Commits 风格，例如：

- `fix: keep audio/video in sync when the playback device changes`
- `feat: add 165 fps preset`
- `docs: clarify DXGI fallback limitations`

## 许可证

提交贡献即表示你同意以 [MIT License](LICENSE) 授权你的贡献。

## 行为准则

请保持友善、就事论事；不接受人身攻击、骚扰、歧视或泄露他人隐私的内容。
