# 构建 / 打包问题记录（2026-12-02）

本文件记录 nightly / 便携包相关故障与修复，供后续维护参考。与 `.agents/ISSUES_ROUND2.md`（产品功能）分开。

## BLD-01（P1，已修复）Windows nightly 在 CMake 4 下无法配置 yaml-cpp

- **现象**：Windows x64/arm64 nightly `Configure CMake` 失败：
  ```text
  CMake Error at build/_deps/yaml-cpp-src/CMakeLists.txt:2 (cmake_minimum_required):
  Compatibility with CMake < 3.5 has been removed from CMake.
  ```
- **根因**：Windows 没有系统 yaml-cpp，走 FetchContent `yaml-cpp 0.8.0`；其 `cmake_minimum_required(VERSION 3.4)` 被 CMake 4.x 拒绝。Linux runner 有系统 `libyaml-cpp-dev`，因此只有 Windows 红。
- **修复**：`fd3e152` — FetchContent tag 改为 **`yaml-cpp-0.9.0`**（声明 `3.5...3.30`，CMake 4.x 可配置）。
- **验证**：CMake 4.5.1 + `-DCMAKE_DISABLE_FIND_PACKAGE_yaml-cpp=ON` 强制 FetchContent，configure/build 100% 通过。
- **修复后动作**：nightly 是 schedule/dispatch 工作流，push 不会自动触发，需要手动 Run workflow。

## BLD-02（P1，已修复）Linux 便携包缺少 libyaml-cpp.so.0.8

- **现象**：下载 `FFChan-Linux-x64.tar.gz` 后运行：
  ```text
  ./FFChan: error while loading shared libraries:
  libyaml-cpp.so.0.8: cannot open shared object file: No such file or directory
  ```
- **根因**：Ubuntu 24.04 的 `libyaml-cpp-dev` 是 0.8，二进制动态链接 `libyaml-cpp.so.0.8`；便携包只复制了 `FFChan` 可执行文件，没有带该库。Arch 等发行版是 0.9，soname 不同，故无法运行。
- **修复**：`9425bbf` — 新增 CMake 选项 `FFCHAN_BUNDLE_YAMLCPP`（默认 **ON**），始终用 FetchContent 构建 **静态 yaml-cpp 0.9.0**；需要系统包时 `-DFFCHAN_BUNDLE_YAMLCPP=OFF`。
- **验证（本地）**：
  ```bash
  cmake -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON
  cmake --build build --parallel
  ldd build/src/FFChan | grep -i yaml   # 空
  make package
  tar -xzf dist/FFChan-linux-x64.tar.gz -C /tmp/...
  ldd /tmp/.../FFChan | grep -i yaml     # 空
  QT_QPA_PLATFORM=offscreen timeout 2 /tmp/.../FFChan   # EXIT=124
  ```
- **注意**：Qt6 / FFmpeg 仍是运行时外部依赖（项目定位如此）；本次只消除了 yaml-cpp 这个非预期 soname 依赖。二进制由 1.6MB 变为约 1.7MB（静态 yaml）。

## BLD-03（已实现）nightly 正式版 / 跳过无提交日

- nightly 先比较 HEAD 与最新正式 release 的 `updated_at`；无新提交则跳过全部构建。
- 每个有更新的 main nightly 以 `vYY.MM.DD.N` 创建正式 release（`prerelease: false`, `make_latest: true`），不再是滚动 `nightly` prerelease。
- release 资产重命名为 `FFChan-<version>-<platform>.<ext>`；正文包含版本、commit hash/link、commit message 和实际附件列表。
- 手动触发可设置 `force=true` 跳过无提交检查。

## BLD-04（已实现）Windows 双包：无后缀 / `_with_ffmpeg`

- nightly 每个架构先打包不含 FFmpeg 的基础版 `FFChan-<version>-windows-<arch>.zip`；
- 再复制基础包并加入固定 FFmpeg，生成 `FFChan-<version>-windows-<arch>_with_ffmpeg.zip`；
- release 正文明确推荐 `_with_ffmpeg`；无后缀版需系统 PATH 或 `ffmpeg/` 目录；
- 内置 FFmpeg 解析逻辑仍优先使用 `ffmpeg/`，因此 `_with_ffmpeg` 开箱即用。

## BLD-05（已实现）按 FFmpeg 实际能力过滤编码器 / APV / AMR

- `refreshVersion()` 缓存 `ffmpeg -encoders` 与 `-decoders`；容器 codec 列表经过 `filterAvailableCodecs()`。
- Ubuntu 24.04 无 `libopencore_amrnb`：3GP AMR 选项隐藏，**AMR 容器整体从输出容器列表隐藏**（不再用 copy 兜底）。
- APV：
  - 有 `apv` 解码器才允许 `.apv` 导入；MP4/MKV/MOV 中的 APV 输入经 `probeMedia` 校验；
  - 只有 `apv_vulkan` 编码器存在且空探测成功，才在 raw `apv` / MP4/MKV/MOV 输出列表中出现；
  - 命令使用 `-init_hw_device vulkan` + `format=nv12,hwupload` + `-c:v apv_vulkan`。
- 验证：本地无 Vulkan 时 APV 输出隐藏；fake ffmpeg 探针验证 APV 参数与容器；无 AMR 的 wrapper 验证 AMR 隐藏。

## 其它 CI 调整

- `7cab5f7`：Linux CI 补装 `poppler-utils`（PDF→TXT）与 `libjpeg-turbo-progs`（4:4:4 渐进 JPEG），保证测试环境与本地一致。
- **nightly 发布质检门**：`nightly.yml` 新增 `quality` job（与 `ci.yml` 的 `test-linux` 同命令：全量 `ctest` + `run_lint.py --all`），`publish-nightly` 额外 `needs: quality` 且要求 `result == 'success'`。质检失败时四平台仍编译并上传 artifact，但不创建 tag/release。
- **CI 字体**：GitHub runner 最初没有任何 CJK 字体，`tst_codeshot` 的 `fallbackFonts_coverCjk` / `mixedCjkUsesFallbackMetrics` / `fallbackFontCanBeDisabledOrOverridden` 因 `fallbackFontFor()` 返回空而失败。已双管齐下：`ci.yml` 与 nightly `quality` 的 apt 列表加入 `fonts-noto-cjk`；用例本身在系统无 CJK 字体时改为 `QSKIP`（与既有 `cjkFont_needsNoFallback` 一致），本地用 fontconfig 隐藏 CJK 字体验证过跳过路径。
- CI 仍会在 push 时运行 `.github/workflows/ci.yml`；nightly 需手动 dispatch。
- 当前未提交内容（Round-2 产品修复、测试、`.agents`）不在 nightly 构建里；如需包含，请先 commit/push。
