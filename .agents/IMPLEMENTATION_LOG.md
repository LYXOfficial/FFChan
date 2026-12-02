# FFChan 实现记录（2026-12-02 / 03）

本文记录本轮实际落地的构建、发布、版本与编解码能力改动，供后续维护/审计对照。
测试与问题细节见 `.agents/ISSUES*.md`、`.agents/TEST_METHODOLOGY.md`、
`.agents/BUILD_PACKAGING_NOTES.md`。

## 1. 构建 / 打包

| 改动 | 说明 |
|---|---|
| 内置 FFmpeg 优先 | 查找顺序 `<app>/ffmpeg/` → 设置 `ffmpeg-path` → `PATH`；默认 `ffmpeg/use-bundled=true`；设置页开关，手动选路径自动关闭内置优先 |
| Windows 内置 FFmpeg | nightly 固定 BtbN **FFmpeg n8.1.3 GPL shared**（x64 / arm64），`ffmpeg.exe`、`ffprobe.exe`、DLL、许可证放入 `ffmpeg/` |
| Windows 双包 | 无后缀 ZIP 不带 FFmpeg；`_with_ffmpeg` ZIP 在基础包上追加 `ffmpeg/`；release 推荐 `_with_ffmpeg` |
| Linux 便携包 | yaml-cpp 改为 **静态构建**（默认 `FFCHAN_BUNDLE_YAMLCPP=ON`），不再依赖发行版 `libyaml-cpp.so.0.8` soname |
| MinGW / Clang | `CMakePresets.json`：`windows-mingw`（GCC x64）、`windows-clang-mingw`（LLVM-MinGW x64）、`windows-clang-cl`（MSVC ABI x64/ARM64）；GNU Make 支持 `CC`/`CXX` 覆盖；MinGW 打包 `DEPLOY_RUNTIME=1` |
| 编译参数 | clang-cl 使用 `FFCHAN_MSVC_LIKE` 分支，避免把 GNU 参数传给 clang-cl；Windows 启用 RC（`icon.rc`） |

## 2. 版本号

- 本地/开发默认：`v.dev`。
- 部署/打包：`vYY.MM.DD.N`（HEAD 日期 + 当天第 N 次提交）。
- 统一脚本：`tools/version.sh`；nightly 自动计算并传入。
- 手动覆盖：
  - CMake：`-DFFCHAN_VERSION=v26.12.03.5`
  - GNU Make：`make VERSION=...`
  - NMake：`nmake -f Makefile.win VERSION=...`
- 应用显示值来自 `FFCHAN_VERSION_STRING`，不再使用写死的 `v0.2`。

## 3. Nightly / Release

- `check-changes` 比较 HEAD 与最新正式 release 的 `updated_at`；无新提交则跳过全部构建。
- 手动 Run 支持 `force=true`。
- 每个有更新的 nightly 以 `vYY.MM.DD.N` 创建**正式 release**（`prerelease: false`、`make_latest: true`），不再更新滚动 `nightly` prerelease。
- release 正文包含版本、commit hash/链接、commit message、实际附件列表。
- 资产名带版本：
  - `FFChan-<version>-windows-x64.zip` / `_with_ffmpeg.zip`
  - `FFChan-<version>-windows-arm64.zip` / `_with_ffmpeg.zip`
  - `FFChan-<version>-linux-x64.tar.gz` / `linux-arm64.tar.gz`
- release 附件 glob 为 `artifacts/*`，为另一侧正在追加的 AppImage 留出入口；未修改其 `packaging/linux/build-appimage.sh`。

## 4. 编解码能力（本轮新增/修正）

### 4.1 FFmpeg 编码器能力过滤

`FFmpegService::refreshVersion()` 现在缓存：

- `ffmpeg -encoders` → `m_availableEncoders`
- `ffmpeg -decoders` → APV 输入能力

`compatibleVideoCodecs()` / `compatibleAudioCodecs()` 末尾统一经过
`filterAvailableCodecs()`：隐藏本机 FFmpeg 未编译的编码器，保留 `copy` / `none`。
后续即使 UI 列表新增编码器，也不会再出现“列表里有、一选就失败”的同类问题。

### 4.2 AMR：没有编码器就隐藏

- Ubuntu 24.04 FFmpeg 未启用 `libopencore_amr`，没有 `libopencore_amrnb`。
- 3GP 的 AMR-NB 选项会被能力过滤移除；3GP 保留 AAC / copy。
- **AMR 容器在缺少编码器时从 `availableContainers()` 中整体隐藏**，不再用 copy 作为假兜底。
- 有 AMR 编码器的发行版仍正常显示 AMR 容器/3GP AMR 选项。

### 4.3 APV：只有 FFmpeg 真正可用才出现

- `apv` 解码器存在时：
  - `.apv` 扩展名允许导入；
  - APV 在 MP4/MKV/MOV 中通过 `probeMedia()` 识别；`probeMedia()` 会拒绝 `videoCodec=apv` 但本机无解码器的文件；
  - APV 输入强制走兼容代理（转 H.264/yuv420p）供预览/转码。
- 输出：
  - 只有 `ffmpeg -encoders` 含 `apv_vulkan` **且实际空编码探测成功**时，`m_apvOutputAvailable=true`；
  - 出现 raw `apv` 容器（视频-only），以及 MP4/MKV/MOV 的 `apv_vulkan` 选项；
  - 其余情况完全隐藏（本机普通 AMD/无 Vulkan 环境即隐藏）。
- APV 命令要点：
  - `-init_hw_device vulkan`（输入前）
  - 视频滤镜追加 `format=nv12,hwupload`
  - `-c:v apv_vulkan -qp <crf>`
  - 不使用 `-pix_fmt`；raw `apv` 容器 `-an`。

能力探测/命令通过无 Vulkan 本机与 fake `ffmpeg` 探针验证；真实 Vulkan APV 编码仍取决于显卡/驱动。

## 5. 验证

- `ctest`：**13/13 PASS**（fixtures、codec matrix、ffmpeg、hw params、image、document、QML、e2e、round2、app paths 等）。
- `make lint`：**7/7 PASS，0 findings**。
- `tools/version.sh` 当前输出 `v26.12.03.x`（随提交递增）。
- 本地 `v.dev`、手动 `VERSION=v26.12.03.7` 均验证过二进制内容。
- MinGW/Clang：Linux 上 clang 构建通过；Windows 真实 MinGW/clang-cl 需在 Windows 机器上验证。
- Windows 双包/内置 FFmpeg 的 PowerShell 流程需实际 nightly Run 验证。

## 6. 提交索引（本轮）

```text
fd3e152 fix(build): yaml-cpp 0.9.0 for CMake 4 Windows
7cab5f7 ci: poppler-utils + libjpeg-turbo-progs
4fdea05 feat: Windows FFmpeg bundle + round-2 fixes
9425bbf fix(package): static yaml-cpp for Linux tarball
9f9a8c9 feat: MinGW/Clang presets + date-based versions
40ff4ed fix: FFmpeg 6.1 round-2 test compatibility
15dfb1d build: CMake build presets
29bf1c3 ci(nightly): skip unchanged days + commit metadata
4aa8b09 ci(nightly): formal per-version releases
e8e5ebe fix(codecs): 3GP AMR (superseded by 972f784)
972f784 fix(codecs): filter by compiled FFmpeg encoders
e9f2637 release(windows): plain + _with_ffmpeg packages
```

> APV/AMR 能力过滤与本文档为最后一组改动；以实际 HEAD 为准。
