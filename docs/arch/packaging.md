# 打包与安装程序

> **职责**：把构建产物打成可分发的形态：Windows 便携 ZIP 与 NSIS 安装程序、Linux AppImage 与 deb/rpm/pacman 包，并维护签名与品牌素材。macOS 只提供 bundle 素材（`packaging/macos/`），不参与打包流水线。
> **什么时候读**：改打包脚本、安装器页面、安装/卸载行为、Linux 包依赖或发布产物时。
> **代码入口**：`packaging/windows/`（`package.ps1` / `installer.nsi` / `build-installer.*`）、`packaging/linux/`（`build-appimage.sh` / `build-packages.sh` / `nfpm.yaml` / `sign-artifacts.sh`）、`packaging/macos/`（`Info.plist.in` / `FFChan.icns`）；CI 编排在 `.github/workflows/{nightly,packages}.yml`。
> **权威说明**：从源码构建见 [BUILDING.md](../../BUILDING.md)；构建、测试、CI 与发版门禁见 [BUILD_AND_CI.md](../BUILD_AND_CI.md)。

## 1. 它在整体里的位置

- 上游输入：Windows 是 `windeployqt` 部署后的 payload 目录（`package.ps1` 产出）；Linux 是 `cmake --install` 的安装树（`build-packages.sh` 读取）。
- 下游输出：GitHub Release 资产（ZIP / setup.exe / AppImage / deb / rpm / pacman）。
- 相邻模块：`FFChanShell.dll`（Win11 右键菜单 COM 处理器）由 `src/shell/` 构建，并由 `package.ps1` 打包生成带自签名的 Sparse MSIX 包 `FFChanShell.msix` 与公钥证书 `FFChanShell.cer` 拷进便携包与安装器；Linux 右键菜单不打包，由程序运行时写用户级配置。
- 发布流程：`nightly.yml` 产出夜间包，`packages.yml` 在 Debian/Fedora/Arch 容器里打发行版包并做真实安装冒烟（deb/rpm 覆盖 x86_64 与 arm64，pacman 仅 x86_64）。
- macOS：**不产出任何发布资产**——没有 CI、没有 dmg、没有签名与公证；`packaging/macos/` 只放 bundle 素材（`Info.plist.in`、`FFChan.icns`），供用户按 [BUILDING.md](../../BUILDING.md) 自建。

最小数据流（Windows）：

1. `cmake --build` + `cmake --install`/部署 → `package.ps1 -Binary ... -DistDir ...` 跑 `windeployqt`、补 VC 运行时、裁剪未用 Qt 插件。
2. 同一份 payload 交给 `build-installer.ps1`（Windows）或 `build-installer.sh`（Linux/Wine）调 NSIS 生成 `setup.exe`。
3. `ffmpeg/` 目录存在与否决定安装器的 FFmpeg 组件是否可用。

最小数据流（Linux）：

1. `build-appimage.sh --binary build/src/FFChan` → 下载 `appimagetool`、部署 Qt 运行时与 FFmpeg、排除 libva → `.AppImage`。
2. `build-packages.sh` → 读 `cmake --install` 的安装树 → `nfpm` 生成 deb/rpm/pacman。
3. `sign-artifacts.sh` → 对包签名（无密钥时跳过）。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| Windows 便携包（部署 + 裁剪 + 双 ZIP） | `packaging/windows/package.ps1` |
| Windows 安装程序脚本 | `packaging/windows/installer.nsi` |
| 安装器构建入口 | `packaging/windows/build-installer.ps1`、`build-installer.sh` |
| 安装器品牌素材生成 | `packaging/windows/make-branding.py`、`packaging/windows/assets/` |
| 安装器截图 | `packaging/windows/preview/` |
| Linux AppImage | `packaging/linux/build-appimage.sh` |
| Linux deb/rpm/pacman | `packaging/linux/build-packages.sh`、`packaging/linux/nfpm.yaml` |
| 签名 | `packaging/linux/sign-artifacts.sh` |
| 发行版包依赖策略与已知限制 | [packaging/linux/README.md](../../packaging/linux/README.md) |
| Windows 包细节与静默参数 | [packaging/windows/README.md](../../packaging/windows/README.md) |
| macOS bundle 素材（Info.plist / icns） | `packaging/macos/`、[packaging/macos/README.md](../../packaging/macos/README.md) |

## 3. 关键设计

### 3.1 产物一览

| 产物 | 入口 | 说明 |
|---|---|---|
| Windows 便携 ZIP（含/不含 FFmpeg） | `packaging/windows/package.ps1` | `windeployqt` + VC 运行时 + `FFChanShell.dll` |
| Windows NSIS 安装程序 | `packaging/windows/installer.nsi` / `build-installer.*` | 与便携包同源；FFmpeg 为可选组件 |
| Linux AppImage | `packaging/linux/build-appimage.sh` | 自包含 Qt 运行时 + FFmpeg；**不能**打包 libva（用宿主驱动） |
| Linux deb / rpm / pacman | `packaging/linux/build-packages.sh` + `nfpm.yaml` | 从 `cmake --install` 取内容；依赖策略见 `packaging/linux/README.md` |
| 签名 | `packaging/linux/sign-artifacts.sh` | 无 `FFCHAN_GPG_PRIVATE_KEY` 时自动跳过 |

发行版包的构建矩阵、安装冒烟与发版 gate 条件见 [BUILD_AND_CI.md](../BUILD_AND_CI.md) 的 CI 一节。

### 3.2 Windows 便携包与安装程序同源

- 安装程序与便携 ZIP 同源：`package.ps1 -Installer` 或单独跑 `build-installer.*`。
- FFmpeg 是**可选组件**（默认勾选），**没有** `_with_ffmpeg` 安装器变体——只有便携 ZIP 分「含/不含 FFmpeg」两个包。
- 两条入口：
  - Windows：`build-installer.ps1 -DistDir <payload> -Version vYY.MM.DD.N -Arch x64`
  - Linux/Wine：`build-installer.sh --dist <payload> --version ...`（原生 `makensis` 或官方 NSIS 便携包 + Wine，缺失时自动下载）

### 3.3 安装与升级路径

- 每机器安装（admin，默认 `$PROGRAMFILES64\FFChan`）。
- 升级时在 `.onInit` 里先 `SetRegView 64`，再手动读 `InstallLocation`。
- **不要用 `InstallDirRegKey`**：它在 32 位视图下读早了，会把 x64 安装升到错误的目录。
- 只有 `$INSTDIR` 仍为默认值时才用注册表里的旧路径覆盖；用户显式传的 `/D` 在 `.onInit` 之前生效，始终优先。
- 卸载清 HKLM 卸载项 / App Paths / 开始菜单 / 桌面与当前用户 HKCU 菜单项，**保留用户配置与历史**（`%LOCALAPPDATA%\FFChan` 或安装目录）。

### 3.4 运行检测与静默安装

- 运行检测用 `tasklist` + `findstr`（`findstr` 只在进程存在时返回 0，`tasklist` 会打印提示行所以要过滤）。
- 静默模式下检测到冲突返回 2，不弹重试框。
- 静默用法：`setup.exe /S /D=C:\FFChan`（`/D` 必须是最后一个参数）、`uninstall.exe /S`。

### 3.5 UI 与品牌

- 与主程序一致但不喧宾夺主：`#F6F7FB` 画布 / `#1A1D26` 文字。
- 欢迎页左侧 164×314 只放 64 px 图标 + 字标 + 2 px 青→粉短线（居中、无卡片）；页眉 150×57 白底字标；`BrandingText " "` 隐藏 Nullsoft 页脚。
- 位图由 `make-branding.py` 从 `icon.png` 生成，生成物已提交，**构建不需要 Pillow**。
- 预览（Wine 渲染；Windows 11 原生按钮与字体更现代）：
  - [welcome](../../packaging/windows/preview/welcome.png)
  - [components](../../packaging/windows/preview/components.png)
  - [license](../../packaging/windows/preview/license.png)

### 3.6 语言与签名

- 中英双语（zh 在前），语言记忆在 `HKCU\Software\FFChan\Installer`；卸载器优先读卸载项的 `InstallLanguage`。
- **不做 Authenticode 签名**（无证书，SmartScreen 可能提示）。

### 3.7 AppImage：不能打包 libva

- AppImage 自包含 Qt 运行时 + FFmpeg，但 VA-API 驱动是宿主特定的，`libva` 会按宿主驱动路径查找。
- 打包 libva 会让 AppImage 内每次 VA-API 初始化都报 `unknown libva error`。
- 所以 `build-appimage.sh` 把 `libva.so.2` / `libva-drm.so.2` / `libva-x11.so.2` 加进 `LINUXDEPLOY_EXCLUDED_LIBRARIES`，用宿主的库，只打包 FFmpeg 本身。

## 4. 硬性规则（违反会坏）

- **升级路径用 `.onInit` + `SetRegView 64` 手读 `InstallLocation`，不用 `InstallDirRegKey`**：后者在 32 位视图下读，早于视图切换。违反症状：x64 升级装到 `Program Files (x86)` 或者旧目录找不到，出现双份安装。
- **卸载保留用户数据**：用户配置与历史是用户的，不是安装器产物。违反症状：升级/重装后配置和历史全丢。
- **Windows ZIP 必须带 app-local VC 运行时**：干净系统或 Wine 前缀没有 VC++ 可再发行组件。违反症状：用户双击无反应，缺 `VCRUNTIME140.dll`。
- **AppImage 不打包 libva**：宿主驱动与打包库版本不匹配。违反症状：硬编初始化失败，报 `unknown libva error`。
- **安装器与便携包保持同源**：各写一套部署逻辑必然漂移。违反症状：便携包能启动，安装版缺 DLL 或 QML 插件。
- **静默冲突返回码固定为 2**：CI 和部署脚本靠它判断。违反症状：静默安装「成功」但实际没装。
- **`_with_ffmpeg` 只属于便携 ZIP**：安装器用组件页控制 FFmpeg。违反症状：发布资产里出现没人维护的安装器变体。
- **品牌位图只改 `make-branding.py`，不要手改 BMP**：手改的图无法复现，下次重新生成会被覆盖。
- **无 `FFCHAN_GPG_PRIVATE_KEY` 时签名必须跳过而不是失败**：fork 与 PR 构建没有密钥。违反症状：所有社区构建红叉。

## 5. 常见改动怎么做

1. 改安装器页面/文案：`installer.nsi` + 两份语言字符串，跑 `build-installer.sh --dist <payload> --version v.dev` 本地看效果。
2. 改品牌图：改 `make-branding.py` → 重新生成 `packaging/windows/assets/` 与 `preview/` → 提交生成物（构建不依赖 Pillow）。
3. 改包依赖：`packaging/linux/nfpm.yaml` 的 `depends` / `recommends` / `suggests`，同步更新 `packaging/linux/README.md` 的依赖策略。
4. 改 AppImage 内容：`build-appimage.sh` 的部署与排除列表，重点确认 libva 仍被排除、FFmpeg 被带上。
5. 改签名：`sign-artifacts.sh`；无密钥时自动跳过。
6. 加新打包目标：新增脚本 + 接入 `.github/workflows/packages.yml` 的矩阵与安装冒烟。

## 6. 验证

```bash
# 本地打 Windows 安装器（Linux 上经 Wine）
bash packaging/windows/build-installer.sh --dist dist/FFChan-Windows-x64 --version v.dev

# 本地打 AppImage / 发行版包
packaging/linux/build-appimage.sh --binary build/src/FFChan
packaging/linux/build-packages.sh
```

手工验收（没有打包自动化）：

1. Windows：干净虚拟机跑 `setup.exe`，确认能安装、能启动；降级/升级同版本一次，确认目录正确。
2. 静默：`setup.exe /S /D=C:\FFChan` 与 `uninstall.exe /S`；程序运行时再跑一次静默安装，确认退出码为 2。
3. 卸载：确认 HKLM 卸载项、开始菜单、桌面快捷方式清干净，用户配置仍在。
4. AppImage：在干净发行版上启动，确认视频预览与 VA-API 硬编初始化不报 libva 错误。
5. 发行版包：按 [BUILD_AND_CI.md](../BUILD_AND_CI.md) 的安装冒烟流程，在对应容器/发行版里安装并离屏启动。
