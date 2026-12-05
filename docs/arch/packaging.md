# 打包与安装程序

范围：`packaging/` 全目录、`.github/workflows/{nightly,packages}.yml` 的产物部分。
构建/测试/CI 命令本身见 [`docs/BUILD_AND_CI.md`](../BUILD_AND_CI.md)。

## 产物一览

| 产物 | 入口 | 说明 |
|---|---|---|
| Windows 便携 ZIP（含/不含 FFmpeg） | `packaging/windows/package.ps1` | windeployqt + VC 运行时 + `FFChanShell.dll` |
| Windows NSIS 安装程序 | `packaging/windows/installer.nsi` / `build-installer.*` | 与便携包同源；FFmpeg 为可选组件 |
| Linux AppImage | `packaging/linux/build-appimage.sh` | 自包含 Qt 运行时 + FFmpeg；**不能**打包 libva（用宿主驱动） |
| Linux deb / rpm / pacman | `packaging/linux/build-packages.sh` + `nfpm.yaml` | 从 `cmake --install` 取内容；依赖策略见 [`packaging/linux/README.md`](../../packaging/linux/README.md) |
| 签名 | `packaging/linux/sign-artifacts.sh` | 无 `FFCHAN_GPG_PRIVATE_KEY` 时自动跳过 |

发行版包的构建矩阵、安装冒烟与 gate 条件写在 [`docs/BUILD_AND_CI.md`](../BUILD_AND_CI.md) 的「Linux 发行版包」条款。

## Windows 安装程序（NSIS）

- 与便携 ZIP 同源；`package.ps1 -Installer` 或 `build-installer.*`；FFmpeg 为可选组件（默认勾选），**没有** `_with_ffmpeg` 安装器变体。两条入口：
  - Windows：`build-installer.ps1 -DistDir <payload> -Version vYY.MM.DD.N -Arch x64`
  - Linux/Wine：`build-installer.sh --dist <payload> --version ...`（原生 `makensis` 或官方 NSIS 便携包 + Wine，缺失时自动下载）
- 每机器安装（admin，默认 `$PROGRAMFILES64\FFChan`）；升级时在 `.onInit` 里 `SetRegView 64` 后手动读 `InstallLocation`（**不要用 `InstallDirRegKey`**，它在 32 位视图下读早了），仅在 `$INSTDIR` 仍为默认值时覆盖。卸载清 HKLM 卸载项/App Paths/开始菜单/桌面与当前用户 HKCU 菜单项，**保留用户配置与历史**（`%LOCALAPPDATA%\FFChan` 或安装目录）。
- 运行检测用 `tasklist` + `findstr`，静默冲突返回 2；静默用法 `setup.exe /S /D=C:\FFChan`、`uninstall.exe /S`。
- UI 与主程序一致但不喧宾夺主：`#F6F7FB` 画布 / `#1A1D26` 文字；欢迎页左侧 164×314 只放 64px 图标 + 字标 + 2px 青→粉短线（居中、无卡片），页眉 150×57 白底字标，`BrandingText " "` 隐藏 Nullsoft 页脚。位图由 `make-branding.py` 从 `icon.png` 生成，构建不需要 Pillow。预览（Wine 渲染；Windows 11 原生按钮与字体更现代）：[welcome](../../packaging/windows/preview/welcome.png)、[components](../../packaging/windows/preview/components.png)、[license](../../packaging/windows/preview/license.png)。
- 中英双语（zh 在前），语言记忆在 `HKCU\Software\FFChan\Installer`，卸载器优先读卸载项的 `InstallLanguage`。**不做 Authenticode 签名**（无证书，SmartScreen 可能提示）；完整性由 Release 的 `SHA256SUMS.txt` 覆盖。
- 构建细节、组件页、静默参数与已知限制见 [`packaging/windows/README.md`](../../packaging/windows/README.md)；CI 冒烟与发布见 [`docs/BUILD_AND_CI.md`](../BUILD_AND_CI.md)。
