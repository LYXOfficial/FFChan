# 构建、测试与 CI（完整说明）

本文是 [`AGENTS.md`](../AGENTS.md) §3 的展开：测试/lint 体系、构建产物、Windows 预设、版本号、nightly/packages 发布门、CMake 开关与测试环境注意事项。
日常只记三条：**并发 ≤4、串行**；**交付前构建 + 冒烟**；**数字以实跑为准**。

## 自动化测试与 lint 体系

仓库已内置可重复、离线可用的测试与静态检查，入口都在 `Makefile`：

```bash
make test          # 配置 + 编译 build-tests/，运行完整 ctest（unit + gui + e2e）
make fixtures      # 只生成 tests/fixtures 里的确定性音视频/图片/文档素材
make lint          # 严格 lint：QML / i18n / qrc / shell / 文件行数预算 / C++ 告警 + clang-tidy / format 报告
make lint-report   # 同上但发现缺陷也返回 0，适合本地巡检或基线记录
make check         # lint + test
```

- **测试目录**（CMake 自动发现，新增文件无需改 CMake；**不要在文档里写死用例数量**，Linux 全量 CTest 条目 = fixtures 1 + unit 21 + gui 2 + e2e 1，以 `ctest -N` 为准）：
  - `tests/unit/tst_*.cpp`：Qt Test，链接 `ffchan_core` 静态库（应用真实代码，不含 main）。
  - `tests/gui/tst_*.cpp`：Qt Test + 真实 QML 引擎（链接 `src/qml.qrc` 与 shaders），离屏渲染并截图到 `.agents/screenshots/`。
  - `tests/e2e/test_*.sh`：真实 ffmpeg 端到端脚本（仅 Linux/CTest 启用）。
  - `tests/fixtures/generate_fixtures.sh`：用 lavfi 本地生成 sample_h264/hevc/mpeg2/wmv/vp9、10-bit、yuv444、旋转元数据、音频、GIF/WebP、文档等素材。
  - `tests/support/ffchan_test.h`：`fixturePath` / `runProcess` / `probeJson` / `generateTestClip` 等公共辅助。
  - `tests/win/`：Windows 右键菜单 COM 处理器的独立宿主（`ShellHandlerHost.cpp` + `StubFFChan.cpp` + `shell_handler_test.sh`），需要 MinGW-w64 + Wine，**不进 CTest**。
- **构建产物**：`build-tests/`（Debug、ccache、离线复用 `build/_deps/qtawesome-src`）。并发构建请用 `tools/test/build_tests.sh`（内部 `flock`），单测运行可用 `tools/test/run_test.sh <正则>`。
- **翻译编辑**：多 agent/并行开发时，新增或删除翻译键一律用 `python3 tools/i18n_add.py`（stdin JSON：`{"add":{"key":{"en":"...","zh_CN":"..."}},"remove":[...]}`）；它带文件锁并校验两份目录键集合一致，不要手改 JSON。**服务层文案例外**：C++ 里返回的中文源串走 `translations/services_en.json`（`src/core/Localization.cpp`，`FFCHAN_TRANSLATION_DIR` 可覆盖目录，ctest 已注入源码树路径），`i18n_add.py` 只管界面两份。
- **Windows 构建预设（无 MSVC 环境也可用）**：`CMakePresets.json` 提供 `windows-msvc`（MSVC ABI x64/ARM64）、`windows-mingw`（GCC x64）、`windows-clang-mingw`（LLVM-MinGW x64）、`windows-clang-cl`；`QT_DIR` 指向对应 Qt kit。GNU Make 也支持 `make CC=gcc CXX=g++ ...`，MinGW 打包加 `DEPLOY_RUNTIME=1`。GCC/LLVM-MinGW 不能链接 MSVC Qt。
- **Windows 安装程序**：`packaging/windows/build-installer.ps1 -DistDir <payload> -Version vYY.MM.DD.N -Arch x64`（或 `package.ps1 ... -Installer`）；Linux 交叉打包用 `packaging/windows/build-installer.sh --dist ... --version ...`（原生 makensis 或 Wine，NSIS 缺失时自动下载）。安装器把 FFmpeg 作为可选组件，不产出 `_with_ffmpeg` 变体；`ci.yml` 的 Windows job 用合成 payload 编译一次 NSIS 做脚本冒烟。
- **版本号**：本地默认 `v.dev`；部署/打包用 `-DFFCHAN_VERSION=vYY.MM.DD.N` 或 `make VERSION=...`；`tools/version.sh` 按 HEAD 日期和当天第 n 次提交生成，nightly 自动传入。
- **Nightly 发布**：每次有代码更新时，以 `vYY.MM.DD.N` 为 tag 创建**正式 release**（非 prerelease、latest），release 资产文件名带版本号；Windows 提供无后缀（不带 FFmpeg）与 `_with_ffmpeg` 两种 ZIP（推荐后者）以及 NSIS 安装程序 `FFChan-<ver>-windows-<arch>-setup.exe`（内置 FFmpeg 可选）；正文包含 commit hash 与 commit message；没有新提交则跳过；手动 Run 可勾选 `force`。
- **Nightly 质检门（必须）**：`nightly.yml` 的 `quality` job 跑与 `ci.yml` 的 `test-linux` 相同的全量 `ctest` + `run_lint.py --all`（apt 依赖含 `fonts-noto-cjk`，CJK 字体回退用例才不会退化成跳过）；`publish-nightly` 额外依赖它，**只有质检通过才创建 release**。质检失败/取消时构建矩阵照常编译并上传 artifact（可手动下载），但不发版。改 `nightly.yml` 或 `ci.yml` 时两处检查项必须保持一致。
- **Linux 发行版包**：`.github/workflows/packages.yml` 在 `debian:trixie` / `fedora:latest` / `archlinux:latest` 容器里分别构建 `.deb` / `.rpm` / pacman 包，然后用生成的包**真实安装并离屏启动**做冒烟（依赖名写错或缺 QML 模块会失败）；nightly 的 quality 门控通过后由 `nightly.yml` 的 `build-packages` 调用并随 release 发布（打包失败不发版），推 `v*` tag 时也会附加到该 tag 的 Release。本地入口是 `packaging/linux/build-packages.sh`（从 `cmake --install` 取内容，用 nFPM 打包），GPG 签名用 `packaging/linux/sign-artifacts.sh`（无 `FFCHAN_GPG_PRIVATE_KEY` 时自动跳过），依赖策略、目标发行版与已知限制见 `packaging/linux/README.md`。
- **CMake 开关**：`-DFFCHAN_BUILD_TESTS=ON`（测试树）、`-DFFCHAN_STRICT_WARNINGS=ON`（`-Wall -Wextra -Wpedantic`）、`-DFFCHAN_BUNDLE_YAMLCPP=ON/OFF`（默认 ON：静态构建 yaml-cpp，保证 Linux 便携包不依赖发行版 libyaml-cpp soname；OFF 用系统包）。应用代码已拆成 `ffchan_core` 静态库（除 `main.cpp` 外的全部组件），可执行文件与所有测试链接同一份代码；测试目标由 `tests/CMakeLists.txt` 的 glob 自动发现。
- **当前基线（Round-6，2026-12-05）**：Round-5 功能保持，并新增进程常驻/托盘/悬浮控件/Windows 右键菜单/`--action` 命令行（见 [`.agents/HANDOFF_RESIDENT_TRAY.md`](../.agents/HANDOFF_RESIDENT_TRAY.md)）；最近一次完整回归与未决问题见 [`.agents/REGRESSION_ROUND6.md`](../.agents/REGRESSION_ROUND6.md)、[`.agents/OPEN_ISSUES.md`](../.agents/OPEN_ISSUES.md)。**文档里不要写死「N/N 全绿」**，改完以自己实跑的 `ctest` / `run_lint.py` 为准。新增 feature/回归用例请放 `tests/unit/tst_*.cpp` / `tests/gui/tst_*.cpp`。
- **lint 组成**（`tools/lint/run_lint.py`，详见 `.clang-tidy`）：
  - `qmllint` + `qmlformat` 解析全部 QML；`i18n` 校验 en/zh_CN 键集合、动态前缀与 QML 引用；`qml.qrc` 资源覆盖；shell `bash -n`；`size` 行数预算（见下）。
  - `size`：`src/` 与 `qml/` 的单文件行数预算——C++/头文件 **≤600 行**、QML **≤400 行**；超标必须拆文件，或就地写 `// lint:allow-long-file: <原因>`。`tools/lint/long-file-baseline.txt` 是只减不增的历史基线，**当前已清零，新代码不得再进基线**。
  - C++：基于 `compile_commands.json` 的 `g++ -Wall -Wextra -Wpedantic -fsyntax-only` 告警 + `clang-tidy`（bugprone/clang-analyzer/performance）。`clang-format` 漂移仅报告，`--strict-format` 才阻断。
- **注意事项**：
  - **测试绝不能从真实扬声器发声**：GUI/手动/音频相关测试必须先 `source tests/support/quiet-audio.env`（ctest 已自动注入 `PULSE_SERVER`/`PIPEWIRE_REMOTE`/`ALSA_CONFIG_PATH`，已验证 Qt 默认音频设备为 null）。ctest 另外注入 `FFCHAN_TRANSLATION_DIR`（服务层消息读源码树 `translations/`）、`FFCHAN_FFMPEG`、`FFCHAN_TEST_FIXTURES`。
  - 全局 shell 可能预设 `QT_QPA_PLATFORM=wayland`；ctest 已为测试设置 `offscreen` + `QT_QUICK_BACKEND=software` + `QT_FORCE_STDERR_LOGGING=1`。直接运行测试二进制时请显式覆盖。
  - GUI 手动/截图测试必须使用**自建 Xvfb**（如 `Xvfb :97 -screen 0 1600x1000x24`，`DISPLAY=:97 QT_QPA_PLATFORM=xcb`）；同时清空 `DBUS_SESSION_BUS_ADDRESS`、`WAYLAND_DISPLAY`、`XDG_CURRENT_DESKTOP` 并设 `QT_QPA_PLATFORMTHEME=none`，否则 `QFileDialog` 会经 xdg-desktop-portal 弹到用户真实桌面。
  - 视频预览需要 OpenGL/RHI，`QT_QUICK_BACKEND=software` 下 `VideoOutput` 会一直黑屏，只能用于无视频的 QML 冒烟/截图。
  - CI：`.github/workflows/ci.yml`（Linux 全量 ctest + lint；Windows 构建 + `tst_core_utils` 冒烟，并用合成 payload 编译一次 NSIS 安装器）。新问题优先记进 [`.agents/OPEN_ISSUES.md`](../.agents/OPEN_ISSUES.md)，整轮报告按轮次放 `.agents/archive/roundN/`；目录索引见 [`.agents/README.md`](../.agents/README.md)，测试方法论见 [`.agents/TEST_METHODOLOGY.md`](../.agents/TEST_METHODOLOGY.md)。
