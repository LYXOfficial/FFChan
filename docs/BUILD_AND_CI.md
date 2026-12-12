# 构建、测试与 CI

> **职责**：说明本仓库怎么构建、测试、lint 和发版；写代码的人 / agent 在跑命令前读这一篇。
> **什么时候读**：要跑测试、改 CI、发版、查某个检查项为什么失败。
> **相关**：日常命令与「交付前只做两件事」的铁律见 [`AGENTS.md`](../AGENTS.md)；面向使用者的构建步骤见 [`BUILDING.md`](../BUILDING.md)。

---

## 1. 日常命令

```bash
# 构建（无网络时加 OFFLINE=1 或 -DFETCHCONTENT_UPDATES_DISCONNECTED=ON）
cmake --build build -j4

# 冒烟：只在隔离环境里跑，不碰桌面、不抢用户实例的单实例锁
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"
# 期望 EXIT=124（timeout 杀掉常驻进程）；要看真实窗口时去掉 --offscreen，脚本会起私有 Xvfb
```

- **并发上限 4**：构建、ctest、lint 不同时跑；不要用 `-j$(nproc)` 或裸 `--parallel`。
- 日常交付只需要「构建 + 冒烟」。全量测试和 lint 是夜间批 / 发版门禁，不是每次改动的步骤。

### 编译缓存（ccache）

CMake 默认启用 `FFCHAN_ENABLE_CCACHE`：使用 Ninja / Makefiles 和 GCC / Clang（含 AppleClang、Windows MinGW）时，若 `PATH` 中存在 `ccache`，自动作为 C / C++ compiler launcher；未安装则正常编译。配置发生在创建目标之前，应用、测试与源码构建的依赖共用此设置。MSVC / clang-cl 不自动启用，避免调试信息配置不兼容。

```bash
# 已有构建目录重新配置即可启用，保留原构建类型等缓存参数
cmake -S . -B build
cmake --build build -j4
ccache --show-stats

# 关闭项目自动配置的 ccache（不清空已有缓存）
cmake -S . -B build -DFFCHAN_ENABLE_CCACHE=OFF
```

显式指定的 `CMAKE_C_COMPILER_LAUNCHER` / `CMAKE_CXX_COMPILER_LAUNCHER`（包括空值，或由环境变量初始化的值）优先，不会被覆盖；关闭开关也不会移除这些显式 launcher。自动配置不写入 CMake cache，关闭后重新生成即可恢复直接编译。缓存目录和容量遵循 ccache 自身配置及 `CCACHE_DIR` 等环境变量，项目不修改全局设置；首次编译填充缓存，后续相同编译命令才可能命中。ccache 不缓存链接或 QML 工具步骤。

## 2. 测试体系

本仓库刻意保持精简：**当前只有 5 个纯逻辑单测**。

| 用例 | 覆盖 |
|---|---|
| `tst_core_utils` | 通用工具函数 |
| `tst_zipmini` | ZIP / OOXML 容器解析的安全预算 |
| `tst_app_paths` | 配置目录解析与旧格式迁移 |
| `tst_task_queue` | 队列状态、输出命名与并发 |
| `tst_output_naming` | 输出命名规则 |

```bash
# 编译测试树 + 跑全部 ctest（夜间 / 发版）
make test

# 只生成测试素材（本地 lavfi，不联网）
make fixtures

# 单跑一个用例
tools/test/run_test.sh tst_core_utils

# 手动构建测试树（内部 flock，多个 agent / 终端可安全共用）
JOBS=4 tools/test/build_tests.sh
ctest --test-dir build-tests -j4 --output-on-failure
```

- 测试目标由 `tests/CMakeLists.txt` 用 glob 自动发现：`tests/unit/tst_*.cpp`、`tests/gui/tst_*.cpp`、`tests/e2e/test_*.sh`。**当前仓库只有 `tests/unit/` 的 5 个用例**，`tests/gui/` 与 `tests/e2e/` 目录不存在。
- `tests/fixtures/generate_fixtures.sh` 生成确定性素材，`tests/support/ffchan_test.h` 是公共辅助，`tests/support/alsa-null.conf` / `quiet-audio.env` 保证测试不出声。
- `build-tests/` 与主 `build/` 互相独立，可用 `TEST_BUILD_DIR` 覆盖；构建脚本用文件锁避免两个 agent 同时跑 ninja。
- 手动慢测（真实 GUI、媒体验证矩阵、系统集成）的方法论见 [`../.agents/TEST_METHODOLOGY.md`](../.agents/TEST_METHODOLOGY.md)。

## 3. lint

```bash
make lint          # 严格模式，任何检查失败即返回非零
make lint-report   # 只报告，不因已知基线问题失败
```

`tools/lint/run_lint.py --all` 当前包含这些检查：

| 检查 | 内容 |
|---|---|
| `qml` | 对每个 QML 文件跑 `qmllint`，并用 `qmlformat` 做语法解析 |
| `i18n` | `en.json` / `zh_CN.json` 键集合一致，且 `i18n.tr()` 用到的键都在目录里 |
| `qrc` | `qml.qrc` 列全所有 QML 文件，引用的资源真实存在 |
| `shell` | 对仓库内每个 shell 脚本跑 `bash -n` |
| `size` | 文件长度预算：`.cpp` / `.h` ≤ 600 行，`.qml` ≤ 400 行（超限需进 `long-file-baseline.txt`） |
| `cpp` | `-Wall -Wextra -Wpedantic` 编译告警 + `.clang-tidy` 的 correctness 配置 |
| `format` | `clang-format` 漂移报告，默认只报告不失败 |

- `qmllint` 会报出已知的 Qt 6.8 动态对象 false positive（`theme` / `i18n` 等），lint 脚本会过滤并计数，不要为了消警告去改动态绑定。
- 超长文件基线在 `tools/lint/long-file-baseline.txt`：拆分文件后把对应行删掉，否则它会一直显示为「baseline; pending refactor」。

## 4. CI 与发布

| 工作流 | 触发 | 做什么 |
|---|---|---|
| `.github/workflows/ci.yml` | push / PR / 手动 | Linux：配置 `build-tests` → 构建 → 全量 `ctest` → lint；Windows：构建 → 跑 `tst_core_utils` → 用合成 payload 冒烟 NSIS 安装脚本 |
| `.github/workflows/nightly.yml` | 定时 / 手动 | 先判断 HEAD 相对上次 release 是否有新提交；`quality` job 跑全量 `ctest`；矩阵构建 Windows（MSVC x64 / arm64）与 Linux（GCC x64 / arm64），打便携包 / AppImage / 安装器；通过 `workflow_call` 复用 `macos.yml` 构建两个 DMG；`publish-nightly` 依赖 quality 与全部构建 job，只有质检通过才发 release（macOS 失败不阻塞 Windows/Linux 资产） |
| `.github/workflows/packages.yml` | 定时 / 手动 / release | 在 Debian trixie、Fedora、Arch 容器里构建 `.deb` / `.rpm`（各含 x86_64 与 arm64）和 pacman 包（x86_64），可选 GPG 签名，真实安装后离屏启动冒烟 |
| `.github/workflows/macos.yml` | 打 `v*` tag / 手动 / 每周 / nightly 调用 | 矩阵 `arch: [arm64, x86_64]` 各一个 job：单架构构建 → `macdeployqt` 部署 Qt → 剪掉未用组件 → `--thin` 瘦到单切片 → 离屏冒烟 → 各自出 `FFChan-macOS-<arch>-*.dmg`；tag 构建由 `publish` job 汇总后 `gh release upload`，nightly 调用时由 `publish-nightly` 汇总。无签名密钥时 ad-hoc 签名。**不做 universal 合成** |

- nightly 只有「有代码更新」才发版；Windows 产物提供无 FFmpeg / with-ffmpeg 两种 ZIP 和 NSIS 安装器；macOS 由 `macos.yml` 复用构建，DMG 附到同一个 nightly Release。
- **macOS 不进门禁**：`macos.yml` 不跑 PR、不跑测试，只做「构建 + 部署后冒烟」。它和 Windows 的 with-ffmpeg 包一样不捆 FFmpeg（Homebrew 的二进制动态链接宿主库，拷进 bundle 只在构建机可用），DMG 里放的是 `README.txt` 指引 `brew install ffmpeg`。打包细节与签名 secrets 见 [`packaging/macos/README.md`](../packaging/macos/README.md)。
- 发行版包**不捆绑** Qt / FFmpeg，必须在目标发行版容器里构建（否则会抬高 glibc / Qt 版本下限）。构建、签名与已知限制见 [`packaging/linux/README.md`](../packaging/linux/README.md)。
- 发布相关的模块细节（NSIS、AppImage、产物列表）见 [`arch/packaging.md`](arch/packaging.md)。

## 5. 版本号

- 格式：`vYY.MM.DD.N`（HEAD 提交日期 + 当天第 N 个提交），由 `tools/version.sh` 生成。
- 配置时显式指定：`-DFFCHAN_VERSION=vYY.MM.DD.N`，或 `make VERSION=...`。
- 本地开发构建保持 `v.dev` 即可。

## 6. 测试环境与隔离

**启动应用或测试一律用 `tools/test/run-isolated.sh [--offscreen] <命令>`**。它做这些事：

- 把 `FFCHAN_CONFIG_DIR`、`XDG_CONFIG_HOME`、`XDG_DATA_HOME`、`XDG_CACHE_HOME`、`TMPDIR` 全部指向临时隔离目录，退出时删除；
- 清掉 `DBUS_SESSION_BUS_ADDRESS`、`WAYLAND_DISPLAY`、`XDG_CURRENT_DESKTOP`、`XDG_SESSION_TYPE`、`DESKTOP_SESSION`，避免连到开发者的会话总线 / 合成器 / portal；
- 默认设置 `FFCHAN_ALLOW_MULTI_INSTANCE=1`（避免抢单实例锁），需要测单实例时加 `--single-instance`；
- 默认起私有 Xvfb（`:120`–`:180` 里找空闲 display）；`--offscreen` 时用 `QT_QPA_PLATFORM=offscreen`，完全不需要 X；
- 自动 source `tests/support/quiet-audio.env`，不把测试声音送到真实扬声器。

其他坑：

- `QT_QUICK_BACKEND=software` 下 `VideoOutput` 会黑屏，只能做无视频冒烟；需要看视频要真机或私有 Xvfb + 软件渲染以外的路径。
- GUI / 截图测试必须自建 Xvfb 并清空 `DBUS_SESSION_BUS_ADDRESS`、`WAYLAND_DISPLAY`、`XDG_CURRENT_DESKTOP`，否则会弹到用户桌面。

## 7. CMake 开关

| 开关 | 作用 |
|---|---|
| `FFCHAN_BUILD_TESTS` | 构建 `tests/` 测试目标 |
| `FFCHAN_STRICT_WARNINGS` | 把编译告警当错误（lint / CI 用） |
| `FFCHAN_BUNDLE_YAMLCPP` | 默认 `ON`：`FetchContent` 静态构建 yaml-cpp；`OFF` 改用系统包 |
| `FFCHAN_ENABLE_LTO` | 发布构建的 LTO（MinSizeRel 默认开，debug / 测试关） |
| `FFCHAN_ENABLE_CCACHE` | 默认 `ON`：自动检测 ccache，适用范围与覆盖规则见上文「编译缓存」 |

- 应用拆成 `ffchan_core` 静态库 + `FFChan` 可执行文件，测试链接同一份代码。
- Windows 预设见 `CMakePresets.json`：`windows-msvc` / `windows-mingw` / `windows-clang-mingw` / `windows-clang-cl`，`QT_DIR` 指向对应 Qt kit。
