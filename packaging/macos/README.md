# macOS 打包（尽力而为）

> 用户侧构建与运行说明见 [BUILDING.md](../../BUILDING.md) 的 macOS 一节；本文只写这里有什么、怎么打包、为什么这么做。

这里的文件只在 `APPLE` 平台上被 `src/CMakeLists.txt` 引用，Linux / Windows 构建完全不会读到它们。

| 文件 | 作用 |
|---|---|
| `Info.plist.in` | `.app` 的 Info.plist 模板；CMake 用 `MACOSX_BUNDLE_*` 目标属性填充。**不含 `CFBundleDocumentTypes`**：不向 LaunchServices 声明任何文档类型，系统因此不会自动把 FFChan 加进「打开方式」。 |
| `FFChan.icns` | 由根目录 `icon.png`（128×128）生成的图标，只写入 16/32/64/128 四个原生分辨率的槽位，不放大的 Retina 槽位（不伪造像素）。 |
| `build-bundle.sh` | 把构建出的 `.app` 变成自包含 bundle：`macdeployqt` 部署 Qt、可选装入 FFmpeg、按 inside-out 顺序签名。 |
| `build-dmg.sh` | 调用 `build-bundle.sh`，再生成带「Applications 拖拽快捷方式 + README.txt」的 `.dmg`；有公证变量时提交公证。 |
| `smoke-launch.sh` | 离屏启动冒烟：进程活过 N 秒才算通过。CI 与本地共用。 |

## 产物

**.dmg 按架构分开出，不做 universal 合成**——矩阵里每个架构一个 job，各自构建、瘦身、打包：

```
dist/FFChan-macOS-arm64-YY.MM.DD.N.dmg     Apple Silicon（macOS 11+）
dist/FFChan-macOS-x86_64-YY.MM.DD.N.dmg    Intel，或 Apple Silicon 上走 Rosetta 2
```

| 包 | 能在哪跑 | 说明 |
|---|---|---|
| `arm64` | 仅 Apple Silicon | Intel 机器**完全无法运行**（没有反向 Rosetta） |
| `x86_64` | Intel 原生；Apple Silicon 经 Rosetta 2 | Rosetta 需要已安装（首次启动会提示装）；VideoToolbox 硬编在 Rosetta 下可能退化 |

所以用户得自己认架构（「关于本机 → 芯片」）。要一份不挑机器的安装包，就把两个架构合成 universal（`-DCMAKE_OSX_ARCHITECTURES="x86_64;arm64"` 单次构建、不传 `--thin`），代价是体积翻倍。

触发方式：打 `v*` tag（自动挂到对应 release）、手动 `workflow_dispatch`、每周一次防腐烂重建；`nightly.yml` 也通过 `workflow_call` 复用本 workflow，并把两个 DMG 附到 nightly Release。**不在 PR 门禁里**：macOS 没有 Linux / Windows 的对等覆盖，红了不该挡住普通改动。

## 关键实现

- **必须传 `-qmldir=qml`**：QML 打进 `qml.qrc`，`macdeployqt` 扫二进制时看不到 `import QtQuick.Controls` 之类的依赖。不传就一个 QtQuick 模块都不部署，启动立刻报 `module "QtQuick" is not installed`。
- **必须瘦身，否则「单架构包」还是两片**：官方 Qt kit 的 framework 是 universal2，`macdeployqt` 拷进去自然带两片。`build-bundle.sh --thin <arch>` 在签名前把所有 Mach-O 逐个 `lipo -thin`，一个架构的包才真正只剩一半大小；瘦身会让 macdeployqt 打的签名失效，所以顺序必须是 部署 → 瘦身 → 签名。
- **每个架构单独构建**：`-DCMAKE_OSX_ARCHITECTURES=arm64` / `x86_64` 各一个构建目录，CI 里是两个并行 job。fat 单次构建会让每个编译进程同时持有两份切片（runner 只有 7 GB）。
- **剪完必须清断链**：QML 模块目录里用相对软链指向 `PlugIns/quick/*.dylib`，删掉插件后会留下悬空链接，`codesign --verify` 于是以一句 `No such file or directory` 拒绝整个 bundle（看起来像 app 不见了）。`build-bundle.sh` 在签名前统一扫掉 `Contents` 下的死链。
- **剪掉没被 import 的 Qt 组件**：`macdeployqt` 按「链接了哪个模块」拷贝，一个 Controls2 应用会连带装进全部七套样式和整条 SQL 栈。保留链只有 `QtQuick.Controls → .macOS → .Fusion → .Basic → Templates/impl`，其余样式（Material / Universal / Imagine / FluentWinUI3 / iOS）和 QtSql + QML LocalStorage + sqlite 驱动在 `build-bundle.sh` 里删掉，约省 27 MB；`NativeStyle` 体积小且与 macOS 样式相邻，保留。
- **FFmpeg 默认不打进 DMG**：Homebrew 的 `ffmpeg` 动态链接 `/opt/homebrew` 下的库，只拷二进制会「在构建机上能跑，换台机器就废」。`build-bundle.sh` 用 `otool -L` 检查依赖，非自包含就报错退出；确实要打就用静态构建并显式传 `--ffmpeg-dir`。
- **FFmpeg 的落点是 `Contents/MacOS/ffmpeg/`**，不是 `Resources/`：`src/services/ffmpeg/FfmpegPathResolver.cpp` 只查 `applicationDirPath()` 及其 `ffmpeg/`、`bin/`、`ffmpeg/bin/` 子目录，塞进 `Resources/` 等于没装。
- **签名 inside-out，不用 `--deep`**：先签 `Frameworks` / `PlugIns` / `MacOS` 里的 Mach-O，最后签 `.app`。`--deep` 已被 Apple 标为不适用于公证。
- **无证书时做 ad-hoc 签名**（`codesign -s -`）：Apple Silicon 上完全未签名的可执行文件根本起不来，ad-hoc 是能跑但 Gatekeeper 仍会提示的那一档。
- **公证只在有密钥时做**：`FFCHAN_NOTARY_APPLE_ID` / `FFCHAN_NOTARY_TEAM_ID` / `FFCHAN_NOTARY_PASSWORD` 三个齐全才 `notarytool submit --wait` + `staple`，fork 与私有环境没有密钥也能出包。

## 签名与公证（可选）

CI 里对应这些 secrets，任意缺失即降级，不失败：

| Secret | 用途 |
|---|---|
| `FFCHAN_MACOS_SIGN_IDENTITY` | `Developer ID Application: ... (TEAMID)` |
| `FFCHAN_MACOS_P12` / `FFCHAN_MACOS_P12_PASSWORD` | base64 的 `.p12` 与其密码；工作流临时建 keychain 导入后删除 |
| `FFCHAN_NOTARY_APPLE_ID` / `FFCHAN_NOTARY_TEAM_ID` / `FFCHAN_NOTARY_PASSWORD` | 公证（app-specific password） |

## 本地打包

```bash
for arch in arm64 x86_64; do
  cmake -S . -B "build-mac-$arch" -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DFFCHAN_ENABLE_LTO=ON -DCMAKE_OSX_ARCHITECTURES="$arch" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macOS"
done
cmake --build build-mac-arm64 -j4 && cmake --build build-mac-x86_64 -j4

# 每个架构各出一个 dmg（--thin 决定包里的切片）
packaging/macos/build-dmg.sh --app build-mac-arm64/src/FFChan.app --version v.dev --thin arm64
packaging/macos/build-dmg.sh --app build-mac-x86_64/src/FFChan.app --version v.dev --thin x86_64
```

`build-bundle.sh` 会就地改传入的 `.app`（部署 Qt 后它依赖 `Contents/Frameworks`），重新 `cmake --build` 之前先删掉它最省事。跨架构的包在本机跑不了冒烟时，`smoke-launch.sh` 会明确打印 `SKIPPED` 而不是假装通过。

## 有意不做的事

- **不注册 Finder 右键菜单**：那需要 Quick Action 或 Finder Sync 扩展（额外 bundle + 签名），属于 Windows/Linux 那套「右键菜单」能力的 macOS 对等物，本项目只保留 `ShellIntegration::contextMenuSupported() == false` 的降级路径。
- **只登记为备选，不抢占默认程序**：`Info.plist.in` 不声明文档类型，因此 FFChan 不会成为任何类型的默认处理程序。设置页的「打开方式」开关（`openWithSupported()` 在 macOS 返回 true，默认开启）通过 `lsregister -f` 把 bundle 登记到 LaunchServices 作为备选，关闭后启动约 2 秒清理；系统已有的处理程序（QuickTime / 预览 / Pages 等）不会被替换。
- **不做 `.pkg` 安装器**：DMG + 拖拽足够，装 `.pkg` 反而需要真正的签名与安装收据。
- **不在 macOS 上跑完整测试**：`macos.yml` 只做「构建 + 部署后离屏启动冒烟」；代码检查由 `ci.yml` 的 `lint-macos` 负责，测试体系仍在 Linux/Windows。

## 已知降级行为

- 菜单栏图标是 AppKit 的 `NSStatusItem`：左键打开主窗口，右键弹原生菜单；没有 Windows / Linux 式托盘窗口。
- 无边框窗口没有系统阴影（Qt 无边框窗口的通用限制）。
- Dock 上没有进度条 API：转码时用 Dock 徽标显示百分比（见 `TaskbarProgress`），暂停状态不可见。
- 开机自启写 `~/Library/LaunchAgents/com.ffchan.FFChan.plist`（`RunAtLoad` + `--tray`），不进「登录项」图形界面。
