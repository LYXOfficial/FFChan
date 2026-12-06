# Windows 便携包与安装程序

Windows 发布同时提供两种形态：

| 形态 | 产物 | 适用场景 |
|---|---|---|
| 便携 ZIP | `FFChan-<version>-windows-<arch>.zip` / `..._with_ffmpeg.zip` | 解压即用、放 U 盘、无管理员权限 |
| 安装程序 | `FFChan-<version>-windows-<arch>-setup.exe` | 常规安装：开始菜单、桌面快捷方式、卸载项、Windows 11 右键菜单 DLL |

两者内容同源：都由 `package.ps1` 用 `windeployqt` 部署同一份 Qt 运行时 + `FFChanShell.dll` / `FFChanShell.msix` / `FFChanShell.cer` + 可选 `ffmpeg/`，
安装程序只是在这份 payload 外面加一层 NSIS 向导。安装器**内置 FFmpeg 为可选组件（默认勾选）**，
不想要内置 FFmpeg 的用户可以在组件页取消勾选，或直接使用精简 ZIP。

## 文件

| 文件 | 作用 |
|---|---|
| `package.ps1` | 部署 + 裁剪 + 生成两个便携 ZIP；加 `-Installer` 时继续生成安装程序 |
| `installer.nsi` | NSIS 向导本体：页面、组件、注册表、快捷方式、卸载器 |
| `build-installer.ps1` | Windows 入口：校验 payload、找/自动下载 NSIS、调用 makensis |
| `build-installer.sh` | Linux/macOS 入口：原生 makensis 或官方 NSIS 便携包 + Wine |
| `make-branding.py` | 从 `icon.png` 与主题色重新生成 `assets/*.bmp`（可选，需 Pillow） |
| `assets/` | 欢迎/许可页左侧 164×314 与页眉 150×57 的品牌位图（已提交，构建不需要 Python） |

## 构建

### Windows

```powershell
# 已存在打包好的便携目录（dist/FFChan-Windows-x64）
pwsh -File packaging/windows/build-installer.ps1 `
  -DistDir dist/FFChan-Windows-x64 `
  -Version v26.12.05.1 `
  -Arch x64 `
  -OutputDir dist

# 或者一条命令：打包 ZIP + 安装程序
pwsh -File packaging/windows/package.ps1 `
  -Binary build/src/FFChan.exe `
  -DistDir dist/FFChan-Windows-x64 `
  -FfmpegDir <BtbN ffmpeg 解压目录>/bin/.. `
  -ArchiveBase FFChan-nightly-windows-x64 `
  -Version v26.12.05.1 `
  -Installer
```

`build-installer.ps1` 依次查找：`-Makensis` 参数 → `PATH` 里的 `makensis.exe` → `%ProgramFiles(x86)%\NSIS`
→ `%ProgramFiles%\NSIS` → `%LOCALAPPDATA%\Programs\NSIS`。都没有时自动下载官方 NSIS 3.11 便携包到
`%LOCALAPPDATA%\FFChan\build-tools`（一次性，约 2 MB）。

### Linux（交叉打包 / 无 Windows 机器）

```bash
packaging/windows/build-installer.sh \
  --dist dist/FFChan-Windows-x64 \
  --version v26.12.05.1 \
  --arch x64 \
  --out dist
```

脚本优先用原生 `makensis`；没有时用 Wine 运行官方 NSIS 便携包（缓存在 `~/.cache/ffchan-nsis`，
首次自动下载）。需要 `wine`/`winepath`。`--makensis <path>` 可显式指定。

Payload 必须包含 `FFChan.exe`、`Qt6Core.dll`、`platforms/qwindows.dll`、`qml/QtQuick/qmldir`；
脚本会拒绝打包 `ffchan_config.yaml` / `ffchan_history.json`（防止把打包机的便携配置带进 release）。

## 安装器的行为

- **范围**：每机器安装，需要管理员/UAC；默认 `C:\Program Files\FFChan`，目录页可改。安装到可写目录时
  应用会退化为便携布局（配置写在 exe 旁）；装在 Program Files 时配置写入当前用户的
  `%LOCALAPPDATA%\FFChan\ffchan_config.yaml`（由 `AppPaths` 自动选择）。
- **组件**：主程序（必需）、内置 FFmpeg（可选，默认勾选）、系统「打开方式」注册（可选，默认勾选，不抢占默认程序）、桌面快捷方式（可选，默认不勾）。
- **开始菜单**：`ProgramData\Microsoft\Windows\Start Menu\Programs\FFChan\FFChan.lnk` 与卸载快捷方式。
- **注册表**（只写安装元数据，不复制应用设置）：
  - `HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\FFChan`（版本、Publisher、图标、卸载命令、
    `EstimatedSize`、`InstallLanguage`）
  - `HKLM\Software\Microsoft\Windows\CurrentVersion\App Paths\FFChan.exe`（支持 `Win+R` 输入 `FFChan`）
- **右键菜单**：安装器携带 `FFChanShell.dll`、`FFChanShell.msix` 与 `FFChanShell.cer`，安装时自动将 `FFChanShell.cer` 导入本机 `TrustedPeople` 证书存储，不预先注册菜单项。用户在设置页打开「右键菜单」后由应用写 HKCU 并注册 Sparse 包；卸载器会清理这些 HKCU 动词 / Sparse 包、`Run` 自启项与证书。
- **升级**：检测到同一 `InstallLocation` 的旧版本时，先静默运行旧卸载器再覆盖安装，避免残留旧 Qt DLL；
  用户自定义安装目录会被记住（`.onInit` 在 64 位注册表视图下解析）。
- **卸载**：删除安装的文件、开始菜单/桌面快捷方式、卸载项与 App Paths；**保留用户数据**：
  - Program Files 安装：`%LOCALAPPDATA%\FFChan\`（`ffchan_config.yaml`、`ffchan_history.json`）
  - 可写目录安装：安装目录里的 `ffchan_config.yaml` / `ffchan_history.json`
  如果删除后目录里只剩用户配置，目录本身也会保留。
- **运行中检测**：安装/卸载前用 `tasklist` 检测 `FFChan.exe`，要求用户关闭后重试；静默模式下直接以
  错误码 2 退出。
- **静默安装/卸载**：`setup.exe /S /D=C:\FFChan`、`uninstall.exe /S`（`/D` 必须是最后一个参数）。

## UI 与主程序一致

安装器沿用主程序的身份与浅色调，但刻意收敛，不让品牌压过安装流程本身：

- 画布 `#F6F7FB`、正文 `#1A1D26`；品牌只保留一条 2px 的青色 `#7CC9CD` → 粉色 `#F5B1C3` 细线，
  不再使用大色块、圆角卡片或装饰点。
- 欢迎/完成页左侧是 `assets/welcome.bmp`（164×314）：64px 图标 + 居中的 `FFChan` 字标 + 细线，
  上下留白对称，像一条安静的侧栏；许可/组件/目录/进度页页眉是 `assets/header.bmp`（150×57）的
  白底小字标。所有文字仍在 MUI 文案里，位图里不放中文，避免语言切换后图文不一致。
- `BrandingText " "` 隐藏 NSIS 默认的 “Nullsoft Install System” 页脚；按钮/列表/进度条保持系统原生
  控件，Windows 11 下会按 Fluent 样式渲染（Wine 截图里的经典按钮只是兼容层效果）。
- 中英双语（`SimpChinese` 在前，与应用的 zh_CN 默认一致），语言选择记忆在
  `HKCU\Software\FFChan\Installer`，卸载器优先读取卸载项里的 `InstallLanguage`。
- 改图标或主题色后运行 `python3 packaging/windows/make-branding.py` 重新生成 BMP（需 Pillow；
  构建本身不依赖 Python）。

Wine 下的页面预览（同一份脚本、合成 payload）：[欢迎](preview/welcome.png)、
[许可](preview/license.png)、[组件](preview/components.png)。真实 Windows 上的字体（Segoe UI/
微软雅黑）和按钮会比这批兼容层截图更利落。

## 版本与签名

- 文件名与「程序和功能」显示 `-Version`（例如 `v26.12.05.1`）；exe 的 `FileVersion/ProductVersion`
  去掉前缀 `v`，`VIProductVersion` 用四段数字。
- **不做 Authenticode 签名**：仓库与 CI 没有证书，SmartScreen 可能提示未知发布者；将来有证书时可在
  `build-installer.ps1` 末尾加 `signtool sign` 可选步骤。

## CI

- `ci.yml` 的 Windows job 用合成 payload 编译一次 NSIS 脚本（不重复部署 Qt），捕获脚本回归。
- `nightly.yml` 的 Windows 矩阵在 `package.ps1` 后传 `-Installer`，上传
  `FFChan-<version>-windows-{x64,arm64}-setup.exe`，由 `publish-nightly` 一并挂到 Release。
- 安装器体积约 80 MB 量级（含 FFmpeg）；不想要 FFmpeg 的用户在组件页取消即可，无需单独的
  `_with_ffmpeg` 安装器变体。

## 已知限制

- 只支持 x64 / ARM64 的 Windows 10+；ARM64 安装器会拒绝在 x64 上运行（x64 安装器也不在 ARM64 上运行，
  请选对应架构）。
- 不抢占默认程序：安装器只注册「打开方式」候选（`Applications\FFChan.exe`、`FFChan.OpenWith`、`SystemFileAssociations` 与 `Capabilities`），不改动任何文件类型的默认打开程序。
- 卸载只清理当前管理员用户的 HKCU 右键菜单项（其它用户的菜单项需各自在应用内关闭，或重新登录后由应用重写）。
