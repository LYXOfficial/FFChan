# 构建、测试与 CI

日常三条：**并发 ≤4、串行**；**交付前构建 + 冒烟**；**数字以实跑为准**。

## 测试（手动优先）

```bash
make test          # 编译 build-tests + 全量 ctest（夜间 / 发版）
make lint          # 严格 lint（夜间 / 发版）
make lint-report   # 只报告、不失败
make check         # lint + test
```

- 自动化只保留 **5 个纯逻辑单测**（`tests/unit/`）：`tst_core_utils`、`tst_zipmini`、`tst_app_paths`、`tst_task_queue`、`tst_output_naming`。
- 手动慢测方法论（场景库、环境陷阱、判定标准）见 [`.agents/TEST_METHODOLOGY.md`](../.agents/TEST_METHODOLOGY.md)。
- `tests/fixtures/generate_fixtures.sh` 生成确定性素材；`tests/support/ffchan_test.h` 是公共辅助。
- `build-tests/` 用 `tools/test/build_tests.sh`（内部 `flock`）构建；单测用 `tools/test/run_test.sh <正则>`。

## 构建与产物

- 应用拆成 `ffchan_core` 静态库 + `FFChan` 可执行文件；测试链接同一份代码。
- Windows 预设：`CMakePresets.json` 的 `windows-msvc` / `windows-mingw` / `windows-clang-mingw` / `windows-clang-cl`，`QT_DIR` 指向对应 Qt kit。
- CMake 开关：`FFCHAN_BUILD_TESTS`、`FFCHAN_STRICT_WARNINGS`、`FFCHAN_BUNDLE_YAMLCPP`。

## CI

- `ci.yml`：push/PR 跑 **构建 + 5 个纯逻辑测试 + lint**（Linux）；Windows 构建 + `tst_core_utils` 与 NSIS 脚本冒烟。
- `nightly.yml`：`quality` job 跑全量 ctest；`publish-nightly` 依赖它，**只有质检通过才发版**。
- `packages.yml`：debian / fedora / arch 容器里打 `.deb` / `.rpm` / pacman 包，并真实安装 + 离屏启动冒烟。
- 版本号：`-DFFCHAN_VERSION=vYY.MM.DD.N` 或 `make VERSION=...`；`tools/version.sh` 按 HEAD 日期生成。
- Nightly：有代码更新才发 release；Windows 提供无 FFmpeg / with-ffmpeg ZIP 与 NSIS 安装器。

## lint

`tools/lint/run_lint.py`：`qmllint` / `i18n` / `qrc` / `bash -n` / 文件行数（C++ ≤600、QML ≤400）/ `-Wall -Wextra -Wpedantic` / `clang-tidy`；`clang-format` 只报告。

## 测试环境

- **启动应用/测试一律用 `tools/test/run-isolated.sh [--offscreen] <命令>`**：它隔离配置目录、清 DBus/Wayland、必要时起私有 Xvfb，避免窗口泄漏到桌面或与用户实例抢锁。
- 不发真实声音：`source tests/support/quiet-audio.env`（启动器已自动 source）。
- GUI / 截图测试必须自建 Xvfb，并清空 `DBUS_SESSION_BUS_ADDRESS`、`WAYLAND_DISPLAY`、`XDG_CURRENT_DESKTOP`。
- `QT_QUICK_BACKEND=software` 下 `VideoOutput` 会黑屏，只能做无视频冒烟。
