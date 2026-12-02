# 构建指南

中文 | [English](./BUILDING.en.md)

本文档说明如何在 Linux（x64 / ARM64）和 Windows（x64 / ARM64）上从源码构建 FFChan。

---

## 依赖要求

- **编译器**：支持 C++23（GCC 13+ / Clang 17+ / MSVC 2022 17.8+）
- **构建工具**：CMake 3.21+，推荐安装 Ninja
- **Qt 6**（推荐 6.8+）：
  - 必需模块：`Qt6Quick`、`Qt6QuickControls2`、`Qt6Qml`、`Qt6Widgets`、`Qt6Multimedia`、`Qt6ShaderTools`（提供 `qsb` 着色器编译器）
  - 可选模块：`Qt6Pdf`（启用内置 PDF 渲染/转图；缺失时自动降级跳过）
- **FFmpeg 运行时**：Windows nightly 默认在 `ffmpeg/` 子目录打包固定版本（n8.1.3 GPL shared），程序优先使用它；也可在设置中改用系统 FFmpeg。见 `packaging/FFMPEG_BUNDLE.md`。
- **C++ 依赖**：`zlib`（优先系统库）、`yaml-cpp`（默认由 CMake `FetchContent` 静态构建，保证便携包不绑定发行版 soname；`-DFFCHAN_BUNDLE_YAMLCPP=OFF` 可改用系统包）、`QtAwesome`（自动拉取）
- **运行时外部工具**：系统 PATH 中有 `ffmpeg` 与 `ffprobe`（也可在程序设置页手动指定路径）；办公文档高级转换可选安装 `libreoffice` 或 `pandoc`；PDF 文本抽取可选 `poppler-utils`（`pdftotext`），JPEG 4:4:4 渐进式可选 `libjpeg-turbo-progs`（`jpegtran`）。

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
# 默认 MinSizeRel + LTO（单文件体积约 1.5 MB）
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
cmake --build build --parallel
./build/src/FFChan
```

### 4. 测试与 lint

测试与 lint 需要系统中有 `ffmpeg`/`ffprobe`、`python3`、`qmllint`、`clang-tidy`（Linux 包：`ffmpeg clang-tidy qt6-declarative-dev`）。

```bash
make test          # 配置/编译 build-tests/ 并运行 unit + gui + e2e
make fixtures      # 只生成测试素材（lavfi，本地）
make lint          # 严格 lint（QML / i18n / qrc / shell / C++ 编译告警 + clang-tidy）
make lint-report   # 仅报告，不因已知基线问题返回失败
make check         # lint + test
```

- 测试目标由 `tests/CMakeLists.txt` 自动发现；`build-tests/` 与主 `build/` 互相独立，可用 `TEST_BUILD_DIR` 覆盖。
- `tests/e2e/*.sh` 仅 Linux 启用；Windows 可用 `nmake -f Makefile.win test` 运行 unit（`-LE e2e`）。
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

:: 打包便携目录（自动调用 windeployqt 并剔除未使用的 QML 主题）
nmake -f Makefile.win package QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

### 3. 使用 MSYS2 / Git Bash + GNU Make 或直接 CMake

```powershell
# PowerShell（在 VS 开发者环境中）
cmake -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=MinSizeRel `
  -DFFCHAN_ENABLE_LTO=ON `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.8.3\msvc2022_64"

cmake --build build --parallel
.\build\src\FFChan.exe
```

---

## 常见问题

- **离线环境配置报错**：首次配置会通过 `FetchContent` 下载 `QtAwesome`（以及 Windows 下的 `zlib`/`yaml-cpp`）。后续断网重新配置请加上 `-DFETCHCONTENT_UPDATES_DISCONNECTED=ON`（或 `make OFFLINE=1`）。
- **Linux 视频预览无画面/无声**：确认已安装 Qt6 Multimedia 的 FFmpeg 后端（如 Arch 的 `qt6-multimedia-ffmpeg`）以及 `ffmpeg` 命令行工具。
- **Linux 硬件加速不生效**：AMD / Intel 核显使用 VA-API，确认 `/dev/dri/renderD128` 存在且当前用户在 `video` / `render` 组内，并安装了对应的 Mesa VA-API 驱动。
- **CI 每日构建**：仓库内置 [nightly.yml](.github/workflows/nightly.yml)，每天自动构建 `windows-x64`、`windows-arm64`、`linux-x64`、`linux-arm64` 四个目标并发布到 `nightly` 预发布标签。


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
make CC=gcc CXX=g++ QT_DIR="C:/Qt/6.8.3/mingw_64" package DEPLOY_RUNTIME=1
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
