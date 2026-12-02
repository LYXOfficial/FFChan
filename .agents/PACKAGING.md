# 发布打包改造记录（2026-12-03）

## 目标

1. 自身文件改名为 `ffchan_config.yaml` / `ffchan_history.json`，并保证便携场景能读到「当前路径」的配置。
2. Windows 产物瘦身，并随包携带 app-local MSVC 运行时（修复干净 Windows / Wine 缺 `MSVCP140.dll`）。
3. Linux x64 / arm64 增加自包含 AppImage（完整 Qt 运行时 + FFmpeg）。

## 实现

### 配置路径（`src/core/AppPaths.{h,cpp}`）
- 解析顺序：`FFCHAN_CONFIG_DIR` → `.AppImage` 所在目录 → 可执行文件目录 → 当前工作目录 → `QStandardPaths::AppConfigLocation`；
  优先选择已存在配置文件的目录，其次第一个可写目录。
- 旧 `config.yaml` / `history.json` 在选中目录内自动改名为 `ffchan_*`。
- `bundledFfmpegPath()` / `Sysfetch::getFFmpegPath()` 额外支持 `.AppImage` 同目录的 `ffmpeg/` 覆盖。

### Windows（`packaging/windows/package.ps1`）
- `windeployqt --compiler-runtime --no-system-dxc-compiler ...`，并从 `VCToolsRedistDir` 显式复制
  `vcruntime140*.dll` / `msvcp140*.dll` / `concrt140.dll`。
- 剔除未使用样式（Fusion/Imagine/Material/Universal/FluentWinUI3/NativeStyle…）、`dxcompiler.dll`/`dxil.dll`、
  `*.qmltypes`、Dialogs/LocalStorage/Particles/Pdf/tooling/VectorImage 等 QML 模块。
- 产出两个 ZIP：`<base>.zip`（无 FFmpeg）与 `<base>_with_ffmpeg.zip`（推荐）。

### Linux（`packaging/linux/build-appimage.sh`）
- linuxdeploy + linuxdeploy-plugin-qt 部署 Qt/QML；把 distro `ffmpeg`/`ffprobe` 及其共享库一起打入 AppDir。
- 生成 AppRun + `qt.conf`，`--comp zstd -Xcompression-level 22` 打包；AppImage 运行时只支持 zstd。
- 裁剪其它 Controls 样式、VirtualKeyboard、Dialogs、tooling 等；附带 `--self-test` 无头自检。

## 验证证据（本机 x86_64，Qt 6.8.3 aqt + Arch FFmpeg 9.1）

| 项目 | 结果 |
|---|---|
| `ctest`（build-tests） | 13/13 通过（unit + gui + e2e） |
| lint | qml / i18n / qrc / shell / cpp warnings 通过；clang-tidy 仅因并发改动 `FFmpegService.cpp:438` branch-clone 失败 |
| 便携 exe 目录 | 从 `/tmp/apitest` 启动 `/tmp/portable/FFChan`，配置写入 `/tmp/portable/ffchan_config.yaml` |
| AppImage（FUSE 真实挂载） | 退出码 124（正常常驻），配置写入 AppImage 同目录，`usr/bin/ffmpeg -version` 可用，`ldd` 无缺失 |
| AppImage 自检 | `--self-test` 通过 |
| Windows 包（用真实 nightly 产物模拟 prune/归档） | 精简 ZIP 30.3 MB；`_with_ffmpeg` 103.2 MB（尚未含 CRT） |
| Wine 复现 | 干净 win64 前缀可运行；注入 32 位 `msvcp140.dll` 到 system32 复现 `c000007b`；app-local x64 运行时修复后同一前缀可运行 |

## 备注

- AppImage 本机 130 MB：包含 aqt Qt 自带 FFmpeg 7.1（供 MediaPlayer 预览）与 Arch FFmpeg 9.1（CLI）两套库、两版 ICU；
  CI（Ubuntu 24.04 + FFmpeg 6.1）依赖更少，预计明显小于本机值。
- arm64 AppImage 与 Windows 打包未在本机实际执行；工具 URL、脚本语法与逻辑已校验。

## 追加：Nightly 首次发布检测修复（2026-12-03）

**现象**：GitHub Actions run #4 的 `Check for new commits` 输出
`last nightly: {"message":"Not Found",...,"status":"404"}; commits since: 0`，随后判定
`No code changes since the last nightly; skipping build.`，导致仓库还没有任何 release 时 nightly 永远不会构建。

**原因**：`gh api .../releases/latest` 在 404 时会把错误 JSON 打到 stdout，`--jq '.updated_at'` 没有过滤掉它；
`last` 变成整段错误 JSON，`git rev-list --count --since="$last"` 得到 0，于是被当成"没有新提交"。

**修复**（`.github/workflows/nightly.yml`）：
- 不再信任 `gh api` 原始输出，统一用 `jq` 解析 `.published_at // .created_at // .updated_at` 和 `.target_commitish`。
- 优先用 `target_commitish`（完整 40 位 SHA 且在本地 git 对象中）做 `git rev-list --count <sha>..HEAD` 比较；
  否则回退到 ISO 时间戳比较。
- 两者都拿不到（404 / 空输出 / 非法 JSON）时直接 `should_build=true`，保证首次 release 能发出来。
- `force` 输入逻辑保持不变。

已用 7 组桩数据验证：404 → 构建；release 指向 HEAD → 跳过；release 落后 1 个 commit → 构建；
时间回退（旧/未来时间戳）、空输出、非法 JSON 均符合预期。
