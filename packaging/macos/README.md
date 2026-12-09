# macOS 打包素材（尽力而为）

> 用户侧构建说明见 [BUILDING.md](../../BUILDING.md) 的 macOS 一节；本文只写这里有什么、为什么。

这里的文件只在 `APPLE` 平台上被 `src/CMakeLists.txt` 引用，Linux / Windows 构建完全不会读到它们。

| 文件 | 作用 |
|---|---|
| `Info.plist.in` | `.app` 的 Info.plist 模板；CMake 用 `MACOSX_BUNDLE_*` 目标属性填充。包含 `CFBundleDocumentTypes`，让 Finder 的「打开方式」能选中 FFChan。 |
| `FFChan.icns` | 由根目录 `icon.png`（128×128）生成的图标，只写入 16/32/64/128 四个原生分辨率的槽位，不放大的 Retina 槽位（不伪造像素）。 |

## 有意不做的事

- **不提供 `.dmg` / 签名 / 公证**：需要 Apple Developer Program（$99/年）。产物是未签名 bundle，从网络下载后 macOS 会加 quarantine 标记，需要用户自己右键打开或 `xattr -dr com.apple.quarantine`。
- **不注册 Finder 右键菜单**：那需要 Quick Action 或 Finder Sync 扩展（额外 bundle + 签名），属于 Windows/Linux 那套「右键菜单」能力的 macOS 对等物，本项目只保留 `ShellIntegration::contextMenuSupported() == false` 的降级路径。
- **不抢默认打开方式**：`CFBundleDocumentTypes` 只声明「我能打开」，默认处理程序仍由用户在 Finder 里选；自动改写需要 `LSSetDefaultRoleHandlerForContentType`，已超出纯 Qt 范围。
- **没有 CI**：macOS 构建靠用户自建，仓库不跑 macOS runner。

## 已知降级行为

- 无边框窗口没有系统阴影（Qt 无边框窗口的通用限制）。
- Dock 上没有进度条 API：转码时用 Dock 徽标显示百分比（见 `TaskbarProgress`），暂停状态不可见。
- 开机自启写 `~/Library/LaunchAgents/com.ffchan.FFChan.plist`（`RunAtLoad` + `--tray`），不进「登录项」图形界面。
