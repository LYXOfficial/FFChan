# AGENTS.md — FFChan 项目协作指南

> 本文件是**每次 Agent 会话唯一自动加载**的说明，只放「到处都适用、违反就会出事」的铁律与导航。
> **模块细节不在这里**：`docs/arch/<主题>.md`（改对应模块前必读）；构建/测试/CI 完整说明在 `docs/BUILD_AND_CI.md`。

**先看哪里**

| 要做的事 | 入口 |
|---|---|
| 找文件 / 看完整目录树 | [`docs/STRUCTURE.md`](docs/STRUCTURE.md) |
| 改某个模块前 | [`docs/arch/README.md`](docs/arch/README.md) 的表格 → 对应 `docs/arch/<主题>.md`（代码位置 + 避坑要点） |
| 跑构建 / 测试 / lint / 发版 | 本文件 §3 速查；细节看 [`docs/BUILD_AND_CI.md`](docs/BUILD_AND_CI.md) |
| 写测试 / 跑回归 | [`.agents/TEST_METHODOLOGY.md`](.agents/TEST_METHODOLOGY.md)（原则、隔离、案例、判定） |
| 找历史问题 / 待办 / 未修项 | [`.agents/README.md`](.agents/README.md) → [`.agents/OPEN_ISSUES.md`](.agents/OPEN_ISSUES.md) |
| 配置键、便携目录、迁移与损坏恢复 | [`docs/CONFIG.md`](docs/CONFIG.md) |
| 容器 / 编码器 / 字幕支持边界 | [`CODECS.md`](CODECS.md) |
| 软件功能概览与使用手册 | [`MANUAL.md`](MANUAL.md) |

---

## 0. 铁律（违反就是返工）

- **并发 ≤4，重型任务串行**：构建 / `ctest` / `make lint` 不要同时跑；严禁 `-j$(nproc)`、裸 `--parallel`。
- **交付前必须构建 + 冒烟**：`cmake --build build -j4`（或 `make JOBS=4`）后跑 `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan`，期望 `EXIT=124`。
- **行为变了先改文档**：旧结论被推翻就直接改 `AGENTS.md` / `docs/arch/`，不要只在 `.agents/` 里记录。
- **问题状态只写一处**：[`.agents/OPEN_ISSUES.md`](.agents/OPEN_ISSUES.md)；旧报告只读，不回改。
- **跨平台同时成立**：Linux 与 Windows（x64 & ARM64）都要过；进程暂停/恢复、路径、硬编探测、着色器尤其注意。
- **禁止读取或修改 `.vscode/`**。

---

## 1. 项目概况

**FFChan**（「媒体小工坊！」，Alckan 的继任者）是一款跨平台（**Linux & Windows**，x64 & ARM64）本地媒体、图片与办公文档处理桌面软件，基于 **C++23**、**Qt 6**（`Quick`、`QuickControls2`、`Qml`、`Widgets`、`Multimedia`、`ShaderTools`，可选 `Pdf`）和 **FFmpeg / FFprobe** 开发。

最终编译产物为主程序 **`FFChan`**（Windows 下为 `FFChan.exe`；`MinSizeRel` + LTO + strip 后约 1.8 MB，`dist/` 2026-12-03 实测 1,885,136 B，此后代码有增长，以实际打包为准）。Windows 便携包另带可选的 **`FFChanShell.dll`**（Win11 右键菜单 COM 处理器）；该 DLL 缺失时只有 Win11 新菜单不可用，其余功能不受影响。Linux 右键菜单是用户级原生配置文件（KDE ServiceMenu / Nemo action / Thunar UCA / Nautilus·Caja 脚本），安装版与便携版、AppImage 共用同一套实现。

---

## 2. 仓库目录结构

仓库根的顶层目录（**完整树与每个文件的作用见 [`docs/STRUCTURE.md`](docs/STRUCTURE.md)**）：

| 目录 | 装什么 | 细节 |
|---|---|---|
| `src/` | C++：`app/`（引擎与常驻）、`core/`（队列/配置/系统集成）、`services/`（媒体/图片/截图/文档）、`shell/`（Win11 右键菜单 DLL） | [STRUCTURE](docs/STRUCTURE.md) |
| `qml/` | 页面（`pages/<模块>/`）、通用控件（`components/`）、向导（`wizard/`） | [STRUCTURE](docs/STRUCTURE.md) |
| `tests/` | `unit/` `gui/` `e2e/` `fixtures/` `support/` `win/`（CMake glob 自动发现） | [TEST_METHODOLOGY](.agents/TEST_METHODOLOGY.md) |
| `tools/` | `lint/`、`test/`、`demo/`、`i18n_add.py`、`version.sh` | — |
| `docs/` | `CONFIG.md`、`BUILD_AND_CI.md`、`STRUCTURE.md`、`arch/`（模块避坑） | — |
| `packaging/` | AppImage、deb/rpm/pacman、Windows 便携包与 NSIS 安装程序 | [packaging](docs/arch/packaging.md) |
| `translations/` | 界面 `en/zh_CN`、服务层 `services_en.json` | — |

---

## 3. 常用命令

### 资源占用与并发限制（本地必守）

为避免本机在编译、跑测试或静态检查时占满 CPU/内存导致桌面卡顿，所有本地命令和编码 Agent **必须严格控制并发度**：
- **默认并发上限 `JOBS=4`（或更低 `2`）**：调用 `make`、`cmake --build`、`tools/test/build_tests.sh`、`tools/lint/run_lint.py` 时，并发度不得超过 4（例如 `cmake --build build -j4`、`make lint JOBS=4`、`run_lint.py --all --jobs 4`）。**严禁**不限并发直接用 `cmake --build ... --parallel` 或 `nproc` 全核拉满编译 / `clang-tidy`。
- **禁止同时并发多个重型任务**：不要在同一时间把编译、`ctest` 测试、`make lint`（尤其是 `clang-tidy`）一起放到后台并发运行；必须**串行**执行（先构建 → 再运行测试 → 再运行 lint）。
- **日常优先局部构建与精准单测**：修改局部代码时优先只编目标靶点并跑对应测试（例如 `tools/test/build_tests.sh tst_image_service && tools/test/run_test.sh tst_image_service`），确认通过后再视改动范围决定是否跑更广的回归。
- **`ctest` 并行度同样 ≤4**：用 `ctest -j4`；不要 `ctest --parallel` 不带数字，也不要 `ctest -j$(nproc)`。直接跑 `tools/lint/run_lint.py` 时必须显式 `--jobs 4`（它自带的默认值是半核数）。

### 构建 / 冒烟

**构建**（无网络时复用 `build/_deps/qtawesome-src` 缓存，必须带 `-DFETCHCONTENT_UPDATES_DISCONNECTED=ON` 或 `OFFLINE=1`）：

```bash
# 通过 Makefile
make OFFLINE=1

# 或直接调用 CMake
cmake -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build -j4
```

**冒烟**——每次修改 QML、着色器或 C++ 导出属性后都要跑一次，确保无 QML 编译错误、着色器加载异常或缺失图标：

```bash
QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan 2>&1; echo "EXIT=$?"
```
- 正常结果：`EXIT=124`（进程平稳运行至超时），无 QML / `ShaderEffect` / FontAwesome 警告。
- offscreen 模式与 `FFCHAN_ALLOW_MULTI_INSTANCE=1` 会跳过单实例锁，冒烟不会因残留实例而失败。

### 测试与 lint（夜间批 / 发版门禁，不是日常）

**日常开发不跑测试**：改完只做 `cmake --build build -j4` + 2 秒离屏冒烟。全量 ctest / lint 属于夜间批或发版门禁，测试红了记台账、第二天修，不阻塞当天继续加功能。CI 在 push/PR **只构建**，全量测试由 nightly 与手动触发跑。

```bash
make test          # 配置 + 编译 build-tests/ + 全量 ctest（unit + gui + e2e）——夜间/发版用
make fixtures      # 只生成确定性测试素材
make lint          # 严格 lint（qmllint / i18n / qrc / shell / size / C++ 告警 + clang-tidy / format）——夜间/发版用
make check         # lint + test

# 单点改动优先局部：
tools/test/build_tests.sh tst_image_service && tools/test/run_test.sh tst_image_service
```

- 测试放哪一层：`tests/unit/tst_*.cpp`（纯逻辑，链接 `ffchan_core`）、`tests/gui/tst_*.cpp`（真实 QML + 截图）、`tests/e2e/test_*.sh`（真实进程）。CMake glob 自动发现，新增文件不用改 CMake。
- **不要在文档里写死用例数量**；以 `ctest -N` / 实跑为准。
- 测试/lint 完整体系、构建产物、Windows 预设、版本号、nightly 与发行版包门禁、CMake 开关、环境注意事项：见 [`docs/BUILD_AND_CI.md`](docs/BUILD_AND_CI.md)。

### 翻译键一致性检查

确认 `translations/zh_CN.json`、`translations/en.json` 与所有 `qml/` 中的 `i18n.tr("...")` 调用完全一致：

```bash
python3 -c '
import json, glob, re
zh = json.load(open("translations/zh_CN.json"))
en = json.load(open("translations/en.json"))
used = set()
for p in glob.glob("qml/**/*.qml", recursive=True):
    used.update(re.findall(r"i18n\.tr\(\"([^\"]+)\"\)", open(p).read()))
assert set(zh) == set(en) and not (used - set(zh)), (set(zh)-set(en), set(en)-set(zh), used-set(zh))
print("i18n OK:", len(zh), "keys")
'
```

---

## 4. 模块地图（改代码前先读对应文档）

| 主题 | 代码位置 | 先读 |
|---|---|---|
| 媒体转码 / 预览 / 字幕 / 硬编 | `qml/pages/convert/`、`src/services/ffmpeg/` | [`docs/arch/media.md`](docs/arch/media.md) |
| 图片工坊 | `qml/pages/pictures/`、`src/services/image/` | [`docs/arch/pictures.md`](docs/arch/pictures.md) |
| 代码截图 | `qml/pages/codeshot/`、`src/services/codeshot/` | [`docs/arch/codeshot.md`](docs/arch/codeshot.md) |
| 办公文档 / OFD / OOXML 容器 | `src/services/document/`（含 `ofd/`）、`ZipMini.h` | [`docs/arch/documents.md`](docs/arch/documents.md) |
| 任务队列 / 单实例 | `src/core/queue/`、`TaskQueueManager`、`QueueFlyout.qml` | [`docs/arch/queue.md`](docs/arch/queue.md) |
| 常驻 / 托盘 / 悬浮控件 / 右键菜单 | `src/app/AppShell.*`、`src/core/shell/`、`src/shell/` | [`docs/arch/shell.md`](docs/arch/shell.md) |
| 设置页 / 主题 / 配置真源 | `qml/pages/settings/`、`src/app/settings/`、`AppPaths` | [`docs/arch/settings.md`](docs/arch/settings.md) |
| 首次启动向导 / FFmpeg 安装 | `qml/wizard/`、`src/services/linuxsetup/` | [`docs/arch/wizard.md`](docs/arch/wizard.md) |
| Qt 6 / QML 坑点 | 全局 | [`docs/arch/qml-pitfalls.md`](docs/arch/qml-pitfalls.md) |
| 打包 / 安装程序 | `packaging/`、nightly / packages 产物 | [`docs/arch/packaging.md`](docs/arch/packaging.md) |

---

## 5. 仓库约定与约束

- **禁止读取或修改 `.vscode/`**。
- **文档与证据维护（每轮结束必做，规则写在这里就是为了下次会话一定加载到）**：
  - **产品行为变了先改本文件**：被推翻的旧结论要直接删掉或改写，不要只记在 `.agents/` 里。本文件是所有 Agent 每次会话唯一自动加载的说明，`.agents/` 里的内容没人会主动读。
  - **新问题只记一处**：测试/巡检结论按轮次放 `.agents/REGRESSION_ROUND<N>.md` + `r<N>-findings/`；**问题状态只维护 [`.agents/OPEN_ISSUES.md`](.agents/OPEN_ISSUES.md)**。旧报告只读，**不要回去改旧报告的状态**。
  - **归档**：新一轮开始时，把上一轮的整轮报告、分片、截图整体移入 `.agents/archive/roundN/`（`archive/` 只移动不删除）。目录索引与分级规则见 [`.agents/README.md`](.agents/README.md)。
  - **不写 changelog、不复制报告正文**：本文件只留「稳定规则 + 去哪找」。数字（用例数、语言数、文件数、体积）一律写「以实跑 / 实际打包为准」，**不要写死 N/N**。
  - **体积预算**：本文件保持 **≤180 行 / ≤18 KB**；新的模块细节写成 `docs/arch/<主题>.md` 并在 §4 表里挂链接，**不要继续往这里堆**。
  - **自检**：`python3 tools/docs/check_agent_docs.py` 校验本文件链接、`.agents/` 根目录白名单、跨文档引用与「写死数字」；改完文档跑一次（适合和 lint 一起跑）。
- **跨平台一致性**：所有功能、进程暂停/恢复（Unix `SIGSTOP`/`SIGCONT` 与 Windows `SuspendThread`/`ResumeThread`）、路径处理、硬编探测与着色器均须同时兼容 **Linux** 与 **Windows**（x64 & ARM64）。
- **界面文案**：中英文标签保持简洁直接，避免在界面文案里写多余的括号解释；品牌标语为「媒体小工坊！」；FFChan 图标保持无边框展示。
- **产物体积**：不要重新引入未使用的 `qt_add_qml_module` 动态库或多余的 QtQuick Controls 样式。
- **交付前必须编译**：每次向用户交付功能、修复或文档改动前，都要实际执行一次用户侧构建（**`cmake --build build -j4`** 或 **`make JOBS=4`**；**不要** `-j$(nproc)` 或裸 `--parallel`，理由见 §3「资源占用与并发限制」），确认 `build/src/FFChan` 是最新可执行产物；不能只改源码、只跑测试或只更新文档就宣告交付。交付说明中注明构建目录、构建类型（如 `MinSizeRel` / `Debug`）和离屏冒烟结果（`QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan`），方便用户直接运行验证。
