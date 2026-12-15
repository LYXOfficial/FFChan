# AGENTS.md — FFChan 协作指南

> 每次会话唯一自动加载的说明。只放**会出事**的规则和导航；模块细节看 `docs/arch/<主题>.md`，文档分层与阅读顺序看 [`docs/README.md`](docs/README.md)。

## 0. 铁律（违反就返工）

- **并发 ≤4，重型任务串行**：构建 / ctest / lint 不同时跑；禁 `-j$(nproc)`、裸 `--parallel`。
- **交付前只做两件事**：`cmake --build build -j4`，再跑 `tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan`（期望 `EXIT=124`）。**不跑全量测试、不跑 lint**。
- **禁止直接运行 `./build/src/FFChan`**：一律走 `tools/test/run-isolated.sh [--offscreen] <命令>`。直接跑会把窗口泄漏到用户桌面，并与用户自己的实例抢单实例锁。
- **测试不是开发步骤**：自动化只保留 5 个纯逻辑单测（命令见 `docs/BUILD_AND_CI.md`）；夜间手动慢测看 `.agents/TEST_METHODOLOGY.md`。测试红了记台账，第二天再修。
- **问题只记一处**：`.agents/OPEN_ISSUES.md`。不写轮次报告、不存归档截图。
- **行为变了改对应文档**：用户可见行为改根目录 `MANUAL.md` / `CODECS.md` / `DOCUMENTS.md` / `CONFIG.md`；开发约定改 `AGENTS.md` 或 `docs/arch/<主题>.md`。不写 changelog。
- **跨平台同时成立**：Linux 与 Windows（x64 & ARM64）；进程暂停/恢复、路径、硬编探测、着色器尤其注意。macOS 是尽力而为的降级支持——改动不得破坏它（`Q_OS_MAC` 分支不进 CI）。原生 ObjC++ 只允许一处例外：`src/app/MacWindowTweaks.mm`（悬浮控件的透明 NSWindow 与原生窗口层级，Qt 无对应 API）；它是 `if(APPLE)` 才参与编译的独立翻译单元，不要扩散到别的模块。
- **禁止读取或修改 `.vscode/`**。

## 1. 项目

FFChan（「媒体小工坊！」，Alckan 的继任者）：**C++23 + Qt 6**（Quick / QuickControls2 / Widgets / Multimedia / ShaderTools，可选 Pdf）+ **FFmpeg / FFprobe**，跨平台本地媒体、图片、代码截图、文字编码与办公文档处理桌面软件。主产物 `FFChan`（Windows 为 `FFChan.exe`；MinSizeRel + LTO + strip 后约 1.8 MB，以实际打包为准）。

- **移动端 fork**：`mobile/` 是 Android 优先的独立目标（不链接 Qt Widgets），范围、构建与侧载见 [`MOBILE.md`](MOBILE.md)，交接与下一步见 [`HANDOVER.md`](HANDOVER.md)。桌面规则仍适用于 `src/` 中被共享的服务；共享改动要用 `FFCHAN_MOBILE` 保留桌面路径。

Windows 便携包另带可选的 `FFChanShell.dll`、`FFChanShell.msix` 与 `FFChanShell.cer`（Win11 新菜单 COM 处理器与 Sparse 包）；缺失时只有 Win11 新菜单不可用。Linux 右键菜单是用户级原生配置（KDE ServiceMenu / Nemo action / Thunar UCA / Nautilus·Caja 脚本），安装版、便携版、AppImage 共用。

## 2. 目录

| 目录 | 内容 |
|---|---|
| 根目录 `*.md` | **用户文档**：`README.md` / `README.en.md` / `MANUAL.md` / `CODECS.md` / `DOCUMENTS.md` / `CONFIG.md` / `BUILDING.md`；`AGENTS.md` 是本文件 |
| `src/` | `app/`（引擎与常驻）、`core/`（队列/配置/系统集成）、`services/`（媒体/图片/截图/文字编码/文档）、`shell/`（Win11 右键菜单 DLL） |
| `qml/` | `pages/<模块>/`、`components/`、`wizard/` |
| `tests/` | `unit/`（仅保留 5 个纯逻辑测试）、`support/`、`fixtures/` |
| `docs/` | **开发文档**：`README.md`（入口）、`ARCHITECTURE.md`（总览）、`arch/`（模块避坑）、`BUILD_AND_CI.md`、`STRUCTURE.md` |
| `packaging/` | AppImage、deb/rpm/pacman、Windows 便携包与 NSIS、macOS bundle 素材（`macos/`） |
| `translations/` | 界面 `en/zh_CN`、服务层 `services_en.json` |

## 3. 命令

```bash
# 构建（无网络时加 OFFLINE=1 或 -DFETCHCONTENT_UPDATES_DISCONNECTED=ON）
cmake --build build -j4

# 冒烟：每次改完 QML / 着色器 / 导出属性后跑（隔离环境，不碰桌面）
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"
# 期望 EXIT=124；需要看真实窗口时去掉 --offscreen（自动起私有 Xvfb）

# 自动化单测：只有 5 个纯逻辑用例；夜间批 / 发版才跑
JOBS=4 tools/test/build_tests.sh
ctest --test-dir build-tests -j4 --output-on-failure

# 发版门禁：全量测试 + lint，一次
make check JOBS=4
```

i18n 键一致性（改过 `translations/` 或 QML 文案后跑）：

```bash
python3 -c '
import json, glob, re
zh = json.load(open("translations/zh_CN.json")); en = json.load(open("translations/en.json"))
used = set()
for p in glob.glob("qml/**/*.qml", recursive=True):
    used.update(re.findall(r"i18n\.tr\(\"([^\"]+)\"\)", open(p).read()))
assert set(zh) == set(en) and not (used - set(zh))
print("i18n OK:", len(zh), "keys")
'
```

## 4. 模块地图

| 主题 | 代码位置 | 先读 |
|---|---|---|
| 媒体转码 / 预览 / 字幕 / 硬编 | `qml/pages/convert/`、`src/services/ffmpeg/` | [`docs/arch/media.md`](docs/arch/media.md) |
| 图片工坊 | `qml/pages/pictures/`、`src/services/image/` | [`docs/arch/pictures.md`](docs/arch/pictures.md) |
| 代码截图 | `qml/pages/codeshot/`、`src/services/codeshot/` | [`docs/arch/codeshot.md`](docs/arch/codeshot.md) |
| 办公文档 / OFD / OOXML | `src/services/document/`（含 `ofd/`）、`ZipMini.h` | [`docs/arch/documents.md`](docs/arch/documents.md) |
| 文字编码 / Base / 字符集 / 摘要 | `qml/pages/textcodec/`、`src/services/textcodec/` | [`docs/arch/textcodec.md`](docs/arch/textcodec.md) |
| 任务队列 / 单实例 | `src/core/queue/`、`TaskQueueManager`、`QueueFlyout.qml` | [`docs/arch/queue.md`](docs/arch/queue.md) |
| 常驻 / 托盘 / 悬浮控件 / 右键菜单 | `src/app/AppShell.*`、`src/core/shell/`、`src/shell/` | [`docs/arch/shell.md`](docs/arch/shell.md) |
| 设置 / 主题 / 配置真源 | `qml/pages/settings/`、`src/app/settings/`、`AppPaths` | [`docs/arch/settings.md`](docs/arch/settings.md) |
| 首次向导 / FFmpeg 安装 | `qml/wizard/`、`src/services/linuxsetup/` | [`docs/arch/wizard.md`](docs/arch/wizard.md) |
| Qt 6 / QML 坑点 | 全局 | [`docs/arch/qml-pitfalls.md`](docs/arch/qml-pitfalls.md) |
| 打包 / 安装程序 | `packaging/` | [`docs/arch/packaging.md`](docs/arch/packaging.md) |

## 5. 约定

- **界面文案**：中英文简洁直接，不在界面里写多余括号解释；品牌语「媒体小工坊！」；图标无边框展示。
- **产物体积**：不引入未使用的 `qt_add_qml_module` 动态库或多余 Controls 样式。
- **测试**：新功能默认不写测试；只给「曾经坏过 / 高风险」的点补，放 `tests/unit/tst_*.cpp`，CMake glob 自动发现。
- **文档分层**：用户文档放根目录（写「怎么用」），开发文档放 `docs/`（写「改哪里、为什么、怎么验证」）。同一事实只写一处，另一处给链接；开发文档按 `docs/arch` 统一骨架（职责 / 代码地图 / 设计 / 规则 / 改动 / 验证）。先读 [`docs/README.md`](docs/README.md) 与 [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)。
- **交付说明**：只写构建目录/类型 + 冒烟结果，不复述改动清单。
- **文档**：`.agents/` 只保留 `OPEN_ISSUES.md` 与 `TEST_METHODOLOGY.md`；不建轮次报告、归档目录、截图。
- **临时文件**：一律放 `.agents/_work/`（已 gitignore）；会话开始/结束各清一次，不提交。
- **交接报告**：只在 token 快用完时写 `.agents/HANDOFF.md`（已 gitignore、**单文件覆盖**、完成即删），≤1 屏，只写：目标 / 已完成 / 下一步 / 阻塞 / 涉及文件。超过 1 屏就是该拆任务。
