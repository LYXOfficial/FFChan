# Building FFChan

[中文](./BUILDING.md) | English

This guide covers building FFChan from source on Linux (x64 / ARM64) and Windows (x64 / ARM64).

---

## Requirements

- **Compiler**: C++23 capable (GCC 13+, Clang 17+, or MSVC 2022 17.8+)
- **Build Tools**: CMake 3.21+, Ninja recommended
- **Qt 6** (6.8+ recommended):
  - Required modules: `Qt6Quick`, `Qt6QuickControls2`, `Qt6Qml`, `Qt6Widgets`, `Qt6Multimedia`, `Qt6ShaderTools` (provides `qsb`)
  - Optional module: `Qt6Pdf` (enables built-in PDF rendering/image export; skipped cleanly if absent)
- **FFmpeg runtime**: The official Windows `_with_ffmpeg` bundle and the Linux `.AppImage` include a pinned FFmpeg (n8.1.3 GPL shared on Windows, under `ffmpeg/`) and prefer it; Settings can use a system FFmpeg instead. See `packaging/FFMPEG_BUNDLE.md`.
- **C++ Libraries**: `zlib` (system preferred), `yaml-cpp` (statically built via `FetchContent` by default so portable packages do not depend on the distro soname; `-DFFCHAN_BUNDLE_YAMLCPP=OFF` uses the system package), `QtAwesome` (fetched via `FetchContent`)
- **Runtime Tools**: For source runs, `ffmpeg` and `ffprobe` in `PATH` (or set manually in Settings; the official `.AppImage` / `_with_ffmpeg` bundles already include them); optional `libreoffice` / `pandoc` for extended document conversion; optional `poppler-utils` (`pdftotext`) for PDF text extraction and `libjpeg-turbo-progs` (`jpegtran`) for 4:4:4 progressive JPEG

---

## Linux (x64 / ARM64)

### 1. Install Dependencies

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

### 2. Build with Makefile

```bash
# Default MinSizeRel + LTO (~1.5 MB stripped single binary)
make

# Run
make run

# Create portable tarball in dist/
make package
```

Useful options:

```bash
make release                         # Release build
make debug                           # Debug build (LTO=OFF)
make QT_DIR=/opt/Qt/6.8.3/gcc_64     # Custom Qt6 prefix
make OFFLINE=1                       # Offline rebuild (skip FetchContent updates)
make clean                           # Clean compiled artifacts (keep _deps cache)
make distclean                       # Remove build/ and dist/ completely
```

### 3. Direct CMake Build

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON
cmake --build build --parallel
./build/src/FFChan
```

### 4. Build the AppImage (complete Qt runtime + FFmpeg)

`packaging/linux/build-appimage.sh` deploys the Qt libraries/QML modules plus `ffmpeg`/`ffprobe`
and their shared libraries into one AppDir, then produces a zstd-22 `.AppImage` and runs a
headless self-test that checks `ffchan_config.yaml` is written next to the `.AppImage`.

```bash
# Requires ffmpeg on PATH; linuxdeploy tools are cached under ~/.cache/ffchan-appimage
bash packaging/linux/build-appimage.sh \
  --binary build/src/FFChan \
  --version v.dev \
  --name FFChan-linux-x64 \
  --output dist \
  --self-test
```

- Output: `dist/FFChan-linux-x64.AppImage` (self-contained).
- `make package` still creates a minimal `.tar.gz` that relies on system Qt/FFmpeg.
- Portable config: `ffchan_config.yaml` / `ffchan_history.json` live next to the `.AppImage`
  (falling back to the user config dir when the AppImage directory is read-only).

### 5. Build distribution packages (deb / rpm / pacman)

`packaging/linux/build-packages.sh` uses [nFPM](https://nfpm.goreleaser.com) to turn the
`cmake --install` payload into native packages for Debian, Fedora and Arch Linux. The packages
do **not** bundle Qt or FFmpeg: they link the distribution Qt 6 and depend on the distribution
FFmpeg, so they must be built inside the target distribution (otherwise the glibc/Qt floor is
raised). Dependency policy, limitations and CI details live in
[`packaging/linux/README.md`](packaging/linux/README.md).

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON
cmake --build build --parallel
bash packaging/linux/build-packages.sh \
  --build-dir build --version "$(bash tools/version.sh)" --format auto --output dist
```

- `--format` is `deb`, `rpm`, `archlinux` or `auto` (picks this machine's format from
  `/etc/os-release`).
- Outputs in `dist/`: `ffchan_<version>-1_amd64.deb`, `ffchan-<version>-1.x86_64.rpm` or
  `ffchan-<version>-1-x86_64.pkg.tar.zst`.
- The first run downloads and verifies nFPM (cached in `~/.cache/ffchan-nfpm`); offline builds
  can pass `NFPM_BIN=/path/to/nfpm`.
- The Arch package is built without Qt PDF (Arch ships `libQt6Pdf` only inside the large
  `qt6-webengine` package) and uses `poppler` for PDF handling instead.

### 6. Tests and lint

Requires `ffmpeg`/`ffprobe`, `python3`, `qmllint` and `clang-tidy` on `PATH`
(on Debian/Ubuntu: `ffmpeg clang-tidy qt6-declarative-dev`).

```bash
make test          # configure/build build-tests/ and run unit + gui + e2e
make fixtures      # regenerate deterministic fixtures (lavfi, local only)
make lint          # strict lint (QML / i18n / qrc / shell / C++ warnings + clang-tidy)
make lint-report   # report known baseline findings without failing
make check         # lint + test
```

- Test targets are auto-discovered by `tests/CMakeLists.txt`; `build-tests/` is
  independent from the main `build/` tree (`TEST_BUILD_DIR` overrides it).
- `tests/e2e/*.sh` runs on Linux only; on Windows use `nmake -f Makefile.win test`
  for unit tests (`-LE e2e`).
- Offline builds reuse the `build/_deps/` yaml-cpp / QtAwesome source caches; for clean offline builds use `-DFFCHAN_BUNDLE_YAMLCPP=OFF` with a system yaml-cpp.

---

## Windows (x64 / ARM64)

### 1. Prerequisites

1. **Visual Studio 2022** with the *Desktop development with C++* workload (include the ARM64 MSVC build tools for ARM64 builds).
2. **CMake** and **Ninja** (via Visual Studio Installer or `winget install Kitware.CMake Ninja-build.Ninja`).
3. **Qt 6.8+** (via Qt Online Installer or `aqtinstall`):
   - x64: `msvc2022_64` + `Qt Multimedia` + `Qt Shader Tools` (optional `Qt PDF`)
   - ARM64: `msvc2022_arm64` + `Qt Multimedia` + `Qt Shader Tools` (Qt publishes no `Qt PDF` for Windows on ARM; native PDF rendering is skipped automatically)
4. **FFmpeg** on `PATH` (e.g. `winget install Gyan.FFmpeg`).

### 2. Build with NMake (Recommended)

Open **x64 Native Tools Command Prompt for VS 2022** (or **ARM64 Native Tools Command Prompt** for ARM64):

```bat
:: x64
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_64

:: ARM64
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_arm64

:: Run
nmake -f Makefile.win run

:: Package portable bundles (windeployqt + app-local VC runtime + trimmed QML;
:: writes <name>.zip and <name>_with_ffmpeg.zip)
nmake -f Makefile.win package QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

### 3. MSYS2 / Git Bash or Direct CMake

```powershell
# PowerShell (inside VS developer environment)
cmake -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=MinSizeRel `
  -DFFCHAN_ENABLE_LTO=ON `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.8.3\msvc2022_64"

cmake --build build --parallel
.\build\src\FFChan.exe
```

### 4. Build the installer (optional)

Prepare a deployed payload first (`nmake package` above or `package.ps1`), then build the NSIS wizard:

```powershell
pwsh -File packaging/windows/build-installer.ps1 `
  -DistDir dist/FFChan-Windows-x64 `
  -Version v26.12.05.1 `
  -Arch x64
```

Or pass `-Version v26.12.05.1 -Installer` to `package.ps1` to produce both ZIPs and the installer
in one run. FFmpeg is an optional, default-checked component, so there is no separate
`_with_ffmpeg` installer variant. If NSIS is missing the script downloads the official portable
build once; on Linux use `packaging/windows/build-installer.sh` (native makensis or Wine). See
[`packaging/windows/README.md`](packaging/windows/README.md).

---

## Troubleshooting

- **Offline configure fails**: The first configure downloads `QtAwesome` (and `zlib`/`yaml-cpp` on Windows) via `FetchContent`. Pass `-DFETCHCONTENT_UPDATES_DISCONNECTED=ON` (or `make OFFLINE=1`) for offline reconfigures.
- **No video/audio playback on Linux**: Ensure the Qt6 Multimedia FFmpeg plugin (e.g. `qt6-multimedia-ffmpeg` on Arch) and the `ffmpeg` CLI are installed.
- **Linux VA-API not detected**: Verify `/dev/dri/renderD128` exists, your user belongs to the `video`/`render` groups, and Mesa VA-API drivers are installed.
- **Automated releases**: [nightly.yml](.github/workflows/nightly.yml) builds `windows-x64`, `windows-arm64`, `linux-x64`, and `linux-arm64` whenever new commits land and publishes a formal versioned release: two Windows ZIPs (slim / `_with_ffmpeg`), a Windows installer (`setup.exe`), plus Linux `.AppImage` and a minimal `.tar.gz`. A release is gated on the CI quality job (full `ctest` + `lint`); when it fails the matrix still builds and uploads artifacts, but no release is created.


---

## Windows without MSVC: MinGW / Clang

Qt 6.8.3 ships `win64_mingw` (GCC 13.1) and `win64_llvm_mingw` (Clang) kits. ARM64 should stay on MSVC Qt.

```bash
# GCC/MinGW (x64)
export QT_DIR="C:/Qt/6.8.3/mingw_64"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
# or: make CC=gcc CXX=g++ QT_DIR=... debug
# package: make ... package

# Clang + MinGW ABI (x64)
export QT_DIR="C:/Qt/6.8.3/llvm_mingw_64"
cmake --preset windows-clang-mingw
cmake --build --preset windows-clang-mingw

# clang-cl + MSVC Qt (x64/ARM64; needs MSVC/SDK environment)
$env:QT_DIR = "C:/Qt/6.8.3/msvc2022_64"
cmake --preset windows-clang-cl
cmake --build --preset windows-clang-cl
```

GCC/LLVM-MinGW cannot link an MSVC Qt kit. MSVC remains the release baseline; MinGW/Clang are local debug paths.
