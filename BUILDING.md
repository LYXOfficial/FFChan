# 构建指南

本文档说明如何在 Linux（x64 / ARM64）和 Windows（x64 / ARM64）上从源码构建 FFChan，以及如何在 macOS 上自建（尽力而为，见文末）。
只想下载使用请看 [README.md](./README.md)；改代码、跑 CI 与测试体系的说明见 [docs/BUILD_AND_CI.md](./docs/BUILD_AND_CI.md)。

---

## 依赖要求

- **编译器**：支持 C++23（GCC 13+ / Clang 17+ / MSVC 2022 17.8+）
- **构建工具**：CMake 3.21+，推荐安装 Ninja
- **Qt 6**（推荐 6.8+）：
  - 必需模块：`Qt6Quick`、`Qt6QuickControls2`、`Qt6Qml`、`Qt6Widgets`、`Qt6Multimedia`、`Qt6ShaderTools`（提供 `qsb` 着色器编译器）
  - 可选模块：`Qt6Pdf`（启用内置 PDF 渲染/转图；缺失时自动降级跳过）
- **FFmpeg 运行时**：官方 Windows `_with_ffmpeg` 包与 Linux `.AppImage` 已内置固定版本的 FFmpeg（Windows 为 n8.1.3 GPL shared，放在 `ffmpeg/` 子目录），程序优先使用它；也可在设置中改用系统 FFmpeg。见 `packaging/FFMPEG_BUNDLE.md`。
- **C++ 依赖**：`zlib`（优先系统库）、`yaml-cpp`（默认由 CMake `FetchContent` 静态构建，保证便携包不绑定发行版 soname；`-DFFCHAN_BUNDLE_YAMLCPP=OFF` 可改用系统包）、`QtAwesome`（自动拉取）
- **运行时外部工具**：从源码运行时系统 PATH 中需有 `ffmpeg` 与 `ffprobe`（也可在程序设置页手动指定路径；官方 `.AppImage` / `_with_ffmpeg` 包已内置）；办公文档高级转换可选安装 `libreoffice` 或 `pandoc`；PDF 文本抽取可选 `poppler-utils`（`pdftotext`），JPEG 4:4:4 渐进式可选 `libjpeg-turbo-progs`（`jpegtran`）。

---

## Linux（x64 / ARM64）

### 1. 安装依赖

**Ubuntu 24.04 / Debian**

```bash
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake ninja-build pkg-config git \
  qt6-base-dev qt6-declarative-dev qt6-multimedia-dev \
  qt6-shadertools-dev qt6-pdf-dev \
  qml6-module-qtquick-controls qml6-module-qtquick-effects \
  qml6-module-qtquick-layouts qml6-module-qtmultimedia \
  libgl1-mesa-dev libxkbcommon-dev libvulkan-dev \
  libyaml-cpp-dev zlib1g-dev ffmpeg
```

**Arch Linux**

```bash
sudo pacman -S --needed \
  base-devel cmake ninja git \
  qt6-base qt6-declarative qt6-multimedia qt6-multimedia-ffmpeg \
  qt6-shadertools qt6-webengine \
  yaml-cpp zlib ffmpeg
```

### 2. 使用 Makefile 构建

```bash
# 默认 MinSizeRel + LTO（单文件体积约 1.8 MB，以实际打包为准）
make

# 运行
make run

# 打包便携压缩包到 dist/
make package
```

常用参数：

```bash
make release                         # Release 构建
make debug                           # Debug 构建（关闭 LTO）
make QT_DIR=/opt/Qt/6.8.3/gcc_64     # 指定自定义 Qt6 路径
make OFFLINE=1                       # 离线增量构建（不刷新 FetchContent）
make clean                           # 清理编译产物（保留 _deps 依赖缓存）
make distclean                       # 彻底清理 build/ 和 dist/
```

### 3. 直接使用 CMake 构建

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON
cmake --build build --parallel 4
./build/src/FFChan
```

### 4. 构建 AppImage（完整 Qt 运行时 + FFmpeg）

`packaging/linux/build-appimage.sh` 会用 `linuxdeploy` + `linuxdeploy-plugin-qt` 把 Qt 库、QML 模块、`ffmpeg`/`ffprobe` 及其依赖库打进同一个 AppDir，再生成 `.AppImage`（默认 zstd-22 压缩），并自动做无头自检（确认能把 `ffchan_config.yaml` 写在 `.AppImage` 同目录）。

```bash
# 需要系统安装 ffmpeg；linuxdeploy / appimagetool 由脚本自动下载到 ~/.cache/ffchan-appimage
bash packaging/linux/build-appimage.sh \
  --binary build/src/FFChan \
  --version v.dev \
  --name FFChan-linux-x64 \
  --output dist \
  --self-test
```

- 产物：`dist/FFChan-linux-x64.AppImage`（内含完整运行时与 FFmpeg）。
- `make package` 生成的 `.tar.gz` 仍是极简包，依赖系统 Qt / FFmpeg；AppImage 是给最终用户的自包含版本。
- 便携配置：`ffchan_config.yaml` / `ffchan_history.json` 会写在 `.AppImage` 同目录；从只读目录启动时回退到用户配置目录。

### 5. 构建发行版安装包（deb / rpm / pacman）

`packaging/linux/build-packages.sh` 用 [nFPM](https://nfpm.goreleaser.com) 把 `cmake --install`
装出来的文件打成目标发行版的原生包：`deb`、`rpm` 和 pacman 的 `.pkg.tar.zst`。包内不捆绑
Qt / FFmpeg，而是链接发行版 Qt 6 并依赖发行版 FFmpeg，因此**必须在目标发行版里构建**（否则
会抬高 glibc / Qt 版本下限）。依赖策略、已知限制和 CI 说明见
[`packaging/linux/README.md`](packaging/linux/README.md)。

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON
cmake --build build --parallel 4
bash packaging/linux/build-packages.sh \
  --build-dir build --version "$(bash tools/version.sh)" --format auto --output dist
```

- `--format` 可选 `deb` / `rpm` / `archlinux` / `auto`（按 `/etc/os-release` 自动选本机格式）。
- 产物在 `dist/`：`ffchan_<版本>-1_amd64.deb`、`ffchan-<版本>-1.x86_64.rpm` 或
  `ffchan-<版本>-1-x86_64.pkg.tar.zst`。
- 首次运行会自动下载并校验 nFPM（缓存在 `~/.cache/ffchan-nfpm`）；离线时用
  `NFPM_BIN=/path/to/nfpm` 指定。
- Arch 包不启用 Qt PDF（Arch 的 `libQt6Pdf` 只随体积很大的 `qt6-webengine` 发布），改用
  `poppler` 处理 PDF。

### 6. 测试与 lint

测试与 lint 需要系统中有 `ffmpeg`/`ffprobe`、`python3`、`qmllint`、`clang-tidy`（Linux 包：`ffmpeg clang-tidy qt6-declarative-dev`）。

```bash
make test          # 配置/编译 build-tests/ 并运行当前全部 ctest 用例
make fixtures      # 只生成测试素材（lavfi，本地）
make lint          # 严格 lint（QML / i18n / qrc / shell / C++ 编译告警 + clang-tidy）
make lint-report   # 仅报告，不因已知基线问题返回失败
make check         # lint + test
```

- 当前仓库只有 `tests/unit/` 的 **5 个纯逻辑用例**（`tst_core_utils`、`tst_zipmini`、`tst_app_paths`、`tst_task_queue`、`tst_output_naming`）。`tests/CMakeLists.txt` 仍会自动发现 `tests/gui/` 与 `tests/e2e/`，但这两个目录当前没有用例。
- 测试目标由 `tests/CMakeLists.txt` 自动发现；`build-tests/` 与主 `build/` 互相独立，可用 `TEST_BUILD_DIR` 覆盖。
- Windows 可用 `nmake -f Makefile.win test` 运行单元测试。
- 测试与 lint 的完整体系（CI、nightly、发行版包、lint 检查项）见 [docs/BUILD_AND_CI.md](./docs/BUILD_AND_CI.md)。
- 离线环境会复用 `build/_deps/` 下的 yaml-cpp / QtAwesome 源码缓存；干净离线构建可加 `-DFFCHAN_BUNDLE_YAMLCPP=OFF` 使用系统 yaml-cpp。

---

## Windows（x64 / ARM64）

### 1. 准备环境

1. 安装 **Visual Studio 2022**（勾选「使用 C++ 的桌面开发」；ARM64 设备或交叉编译需额外勾选 ARM64 MSVC 工具集）。
2. 安装 **CMake** 和 **Ninja**（VS 安装器自带或通过 `winget install Kitware.CMake Ninja-build.Ninja` 安装）。
3. 安装 **Qt 6.8+**（通过 Qt Online Installer 或 `aqtinstall`），勾选以下组件：
   - x64：`msvc2022_64` + `Qt Multimedia` + `Qt Shader Tools`（可选 `Qt PDF`）
   - ARM64：`msvc2022_arm64` + `Qt Multimedia` + `Qt Shader Tools`（Qt 官方未提供 Windows ARM64 的 `Qt PDF`，构建时自动跳过原生 PDF 渲染）
4. 安装 **FFmpeg** 并加入系统 `PATH`（例如 `winget install Gyan.FFmpeg`）。

### 2. 使用 NMake 构建（推荐）

打开 **x64 Native Tools Command Prompt for VS 2022**（ARM64 请打开 **ARM64 Native Tools Command Prompt**）：

```bat
:: x64
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_64

:: ARM64
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_arm64

:: 运行
nmake -f Makefile.win run

:: 打包便携目录（自动 windeployqt、随包携带 VC++ 运行时、剔除未使用 QML，并生成精简 / _with_ffmpeg 两个 ZIP）
nmake -f Makefile.win package QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

### 3. 使用 MSYS2 / Git Bash + GNU Make 或直接 CMake

```powershell
# PowerShell（在 VS 开发者环境中）
cmake -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=MinSizeRel `
  -DFFCHAN_ENABLE_LTO=ON `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.8.3\msvc2022_64"

cmake --build build --parallel 4
.\build\src\FFChan.exe
```

### 4. 生成安装程序（可选）

先准备便携 payload（上一节的 `nmake package` 或 `package.ps1`），再用 NSIS 生成安装器：

```powershell
pwsh -File packaging/windows/build-installer.ps1 `
  -DistDir dist/FFChan-Windows-x64 `
  -Version v26.12.05.1 `
  -Arch x64
```

也可以在 `package.ps1` 上追加 `-Version v26.12.05.1 -Installer`，一次完成两个 ZIP + 安装器。
安装器把 FFmpeg 作为可选组件（默认勾选），因此不需要单独的 `_with_ffmpeg` 安装器变体。
本机没有 NSIS 时脚本会自动下载官方便携版；在 Linux 上可用
`packaging/windows/build-installer.sh`（原生 makensis 或 Wine）。详见
[`packaging/windows/README.md`](packaging/windows/README.md)。

---

## macOS（尽力而为）

macOS 支持是**尽力而为**：仓库的 macOS CI（`.github/workflows/macos.yml`）会构建通用包并发布 `.dmg`，但它不在 PR 门禁里，也没有人保证实测覆盖。默认产物是 ad-hoc 签名（未经公证），要过 Gatekeeper 需要用户右键「打开」一次或自己配 Developer ID 密钥。能编译、核心功能（转码 / 预览 / 图片 / 文档 / 队列）可用；系统集成只保留能纯 Qt 实现的部分，清单见 [`packaging/macos/README.md`](packaging/macos/README.md)。

### 1. 准备环境

1. 安装 Xcode Command Line Tools：`xcode-select --install`（提供 AppleClang 与 macOS SDK；C++23 需要 Xcode 15+）。
2. `brew install cmake ninja ffmpeg`。
3. 安装 Qt 6.8（二选一）：
   - `brew install qt`（Homebrew，通常在 `/opt/homebrew/opt/qt` 或 `/usr/local/opt/qt`）；
   - `aqt install-qt mac desktop 6.8.3 clang_64 --outputdir ~/Qt -m qtmultimedia qtshadertools qtimageformats qtpdf`（与官方 Qt 安装器同源，路径形如 `~/Qt/6.8.3/macOS`）。`qtmultimedia` / `qtshadertools` 是 CMake 的必需组件；`qtpdf` / `qtimageformats` 可选，若该版本仓库没有 `qtpdf` 就去掉它。
   需要 Quick / QuickControls2 / Qml / Widgets / Multimedia / ShaderTools，可选 PDF。

### 2. 构建

```bash
# 一个架构一个构建目录（release 也这样打：两个包分开出，不做 fat 合成）
for arch in arm64 x86_64; do
  cmake -S . -B "build-mac-$arch" -G Ninja \
    -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DFFCHAN_ENABLE_LTO=ON \
    -DCMAKE_OSX_ARCHITECTURES="$arch" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 \
    -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macOS"   # Homebrew 改用 /opt/homebrew/opt/qt
done
cmake --build build-mac-arm64 -j4 && cmake --build build-mac-x86_64 -j4

open build-mac-arm64/src/FFChan.app   # 本机架构那个
```

产物是 `build-mac-<arch>/src/FFChan.app`：图标取自 `packaging/macos/FFChan.icns`，`Info.plist` 由 `packaging/macos/Info.plist.in` 生成。拷进 `/Applications` 之后，拖文件到 Dock 图标，或在 Finder 的「打开方式 → 其他…」里选中 FFChan，都能经 `QFileOpenEvent` 进入主窗口（macOS 不通过 argv 传文件）。包内**不声明任何文档类型**，因此不会成为任何类型的默认处理程序；设置页的「打开方式」开关（默认开启）会另外把 bundle 登记到 LaunchServices 作为备选，关闭后启动约 2 秒清理登记。

### 3. 注意

- **Gatekeeper**：未签名、未公证的 bundle 从网络拷来时会被拦，右键「打开」一次或用 `xattr -dr com.apple.quarantine FFChan.app` 去掉 quarantine 标记即可；自己构建的产物没有这个标记。
- **FFmpeg**：优先 `.app/Contents/MacOS/ffmpeg/ffmpeg`（打包脚本打进去的位置，不是 `Resources/`），其次 Homebrew（`/opt/homebrew/bin`、`/usr/local/bin`）与 PATH。向导 / 设置里的「下载 FFmpeg」在 macOS 上打开「macOS 环境准备」卡片（Homebrew、静态 FFmpeg / Pandoc、LibreOffice），也可以 `brew install ffmpeg` 或手动指定路径。
- **硬件加速**：VideoToolbox（`h264_videotoolbox` / `hevc_videotoolbox`）；设置页的硬解 / 硬编列表会自动列出 Apple 系列。黑苹果上常见 `h264_videotoolbox` 探测失败（`cannot create compression session: -12903`）而 HEVC 正常：H.264 硬编要求 Intel 核显的 `platform-id` 与 GVA 正常初始化，独显机器一般只能走 `-c:v libx264`；这属于机器限制，FFChan 会把它列进「已编译但未通过探测」而不是隐藏。
- **macOS 26 SDK 链接 AGL**：Qt 6.8 的 `FindWrapOpenGL.cmake` 仍无条件加 `-framework AGL`，而 macOS 26 的 SDK 已删除该框架。配置时补一条旧 SDK 的框架搜索路径即可（不改代码）：`-DCMAKE_EXE_LINKER_FLAGS="-F/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk/System/Library/Frameworks"`。
- **不提供**：Finder 右键菜单（需 Quick Action / Finder Sync 扩展）、把自己设为默认打开程序、`.pkg` 安装器；设置页只把 FFChan 登记为「打开方式」的备选。签名与公证只在配置了 Apple Developer 密钥的发布构建里做，默认是 ad-hoc 签名。

### 4. 打包 dmg

```bash
# 冒烟：进程必须活过 8 秒（缺 Qt 插件 / QML 模块的应用会在 1 秒内退出）
packaging/macos/smoke-launch.sh build-mac-arm64/src/FFChan.app/Contents/MacOS/FFChan

# 每个架构各出一个 dmg：部署 Qt + 剪掉未用组件 + 瘦身到单切片 + 签名
packaging/macos/build-dmg.sh --app build-mac-arm64/src/FFChan.app  --version v.dev --thin arm64
packaging/macos/build-dmg.sh --app build-mac-x86_64/src/FFChan.app --version v.dev --thin x86_64
```

产物 `dist/FFChan-macOS-arm64-<ver>.dmg` / `dist/FFChan-macOS-x86_64-<ver>.dmg`：`arm64` 只能在 Apple Silicon 上跑，`x86_64` 在 Intel 上原生、在 Apple Silicon 上走 Rosetta 2（未安装时首次启动会提示装）。`--thin` 不能省：官方 Qt framework 是 universal2，不瘦身每个包照样带两片。DMG 里不含 FFmpeg：`brew install ffmpeg` 或设置页指定路径；确实要打进去，用静态构建并给 `build-bundle.sh` 传 `--ffmpeg-dir`。打包时还会删掉应用从未 import 的 Qt 组件（七套 Controls2 样式里的五套、QtSql / QML LocalStorage / sqlite 驱动），约省 27 MB。

---

## 常见问题

- **离线环境配置报错**：首次配置会通过 `FetchContent` 下载 `QtAwesome`（以及 Windows 下的 `zlib`/`yaml-cpp`）。后续断网重新配置请加上 `-DFETCHCONTENT_UPDATES_DISCONNECTED=ON`（或 `make OFFLINE=1`）。
- **Linux 视频预览无画面/无声**：确认已安装 Qt6 Multimedia 的 FFmpeg 后端（如 Arch 的 `qt6-multimedia-ffmpeg`）以及 `ffmpeg` 命令行工具。
- **Linux 硬件加速不生效**：AMD / Intel 核显使用 VA-API，确认 `/dev/dri/renderD128` 存在且当前用户在 `video` / `render` 组内，并安装了对应的 Mesa VA-API 驱动。
- **自动发布**：仓库内置 [nightly.yml](.github/workflows/nightly.yml)，有新提交时自动构建 `windows-x64`、`windows-arm64`、`linux-x64`、`linux-arm64`，并发布带版本号的正式 Release：Windows 双 ZIP（精简 / `_with_ffmpeg`）+ Windows 安装程序（`setup.exe`）+ Linux `.AppImage` 与精简 `.tar.gz`。发布前必须先通过同仓 CI 质检（`quality` job：全量 `ctest` + `lint`）；质检不通过时只编译并上传构建 artifact，不创建 Release。


---

## Windows 无 MSVC：MinGW / Clang

Qt 6.8.3 官方 Windows 包提供 `win64_mingw`（GCC 13.1）和 `win64_llvm_mingw`（Clang），可在没有 Visual Studio 的机器上编译调试；ARM64 仍建议使用 MSVC Qt。

### 方案 A：MinGW（GCC，x64）

1. 安装 Qt `6.8.3` 的 `win64_mingw` 套件和 MinGW 13.1 工具链（Qt Online Installer 或 `aqt`）。
2. 把 MinGW 的 `bin` 和 Qt 的 `bin` 加入 `PATH`。
3. 在 CMake Presets 或命令行中指定 Qt 前缀：

```bash
# Git Bash / MSYS2
export QT_DIR="C:/Qt/6.8.3/mingw_64"
cmake --preset windows-mingw
cmake --build --preset windows-mingw

# 或者直接用 Makefile
make CC=gcc CXX=g++ QT_DIR="C:/Qt/6.8.3/mingw_64" debug
```

打包时 MinGW 需要编译器运行时 DLL：

```bash
make CC=gcc CXX=g++ QT_DIR="C:/Qt/6.8.3/mingw_64" package
```

### 方案 B：Clang + MinGW ABI（x64）

使用 Qt 的 `win64_llvm_mingw` 套件（Clang 17/22 + MinGW ABI）：

```bash
export QT_DIR="C:/Qt/6.8.3/llvm_mingw_64"
cmake --preset windows-clang-mingw
cmake --build --preset windows-clang-mingw
# 或：make CC=clang CXX=clang++ QT_DIR=... debug
```

### 方案 C：clang-cl + MSVC Qt（x64 / ARM64）

无需 MinGW Qt，直接复用 MSVC Qt，但机器上仍需安装 Windows SDK / MSVC 链接环境：

```powershell
$env:QT_DIR = "C:/Qt/6.8.3/msvc2022_64"
cmake --preset windows-clang-cl
cmake --build --preset windows-clang-cl
```

注意：**GCC/LLVM-MinGW 不能链接 MSVC 版 Qt**；Qt 包和工具链必须同一 ABI。当前 CI/nightly 仍以 MSVC 为发布基线，MinGW/Clang 是本地调试旁路。
