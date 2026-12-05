# `.agents/` — 测试证据与未决问题库

> 本目录是**测试/巡检证据与问题台账**，不是产品代码；产品行为以根目录 [`AGENTS.md`](../AGENTS.md) 为准。
> **只读当前该看的两份**：
> - 现在还有什么没修 → **[`OPEN_ISSUES.md`](OPEN_ISSUES.md)**
> - 最近一次全链路回归 → **[`REGRESSION_ROUND6.md`](REGRESSION_ROUND6.md)**
>
> 归档规则：**只移动、不删除**；`archive/` 里的行号、路径、commit 都反映当时工作树，**不要按它定位今天的代码**（2026-12 已把大文件拆成「门面 + 子目录」）。

---

## 1. 目录地图

| 路径 | 内容 | 时效 |
|---|---|---|
| [`OPEN_ISSUES.md`](OPEN_ISSUES.md) | 跨轮次去重的未修缺陷 / 待用户拍板 / 仅 Windows 可验证 + 自动化基线 | **当前，先读** |
| [`REGRESSION_ROUND6.md`](REGRESSION_ROUND6.md) | Round-6（2026-12-05）全链路只读回归总报告：覆盖矩阵、P1–P3、Round-4/5 复核、建议顺序 | 当前 |
| [`r6-findings/`](r6-findings/) | Round-6 五个测试流逐条记录：`lead` / `img` / `media` / `doc` / `ui`（行号、复现、期望 vs 实际、截图路径） | 当前 |
| [`r6-tools/`](r6-tools/) | 可复用工具：`gui_lib.sh`（隔离 Xvfb 会话/文件对话框/截图）、`xdnd_drop.c`（真实 X11 拖放注入）、`make_assets.py`（确定性素材，含 150/409 MP 图与 OFD/扫描 PDF）、`imgcheck.py`（像素核验） | 当前 |
| [`HANDOFF_RESIDENT_TRAY.md`](HANDOFF_RESIDENT_TRAY.md) | 进程常驻 / 托盘 / 悬浮控件 / Windows 右键菜单 交接单（**未提交工作**：已完成、已验证、剩余步骤、未验证项） | **进行中** |
| [`TEST_METHODOLOGY.md`](TEST_METHODOLOGY.md) | **现行测试方法论**：六条原则、交付门禁、隔离环境、层级选择、案例方案库、证据工具、判定与记录 | **规范，写测试前先读** |
| [`archive/round1-2/`](archive/round1-2/) | 第一/二轮：6 份 task 测试报告、问题总表、修复报告、人工 GUI 测试、Round-2 方法论快照 | 历史 |
| [`archive/round3/`](archive/round3/) | Round-3 全链路只读巡检（编解码/字幕/UI/文档/多引擎/新功能 + 交接单）与 `review/` 代码审阅 100 条 | 历史 |
| [`archive/round4/`](archive/round4/) | Round-4 修复报告（Round-3 P0/P1 + 审阅 100 条） | 历史 |
| [`archive/round5/`](archive/round5/) | Round-5 功能与修复报告 + HLS/字幕方案 | 历史 |
| [`archive/refactor/`](archive/refactor/) | 2026-12 模块化重构的晨报、阶段 0 修复设计与 5 份拆分方案（行为不变拆解） | 历史 |
| [`archive/reports/`](archive/reports/) | 专题报告：CodeShot、追加格式（MP2/RMVB/H.263/Speex/DTS/M1V/HLS）、复古编码、打包与构建故障、实现日志 | 历史 |
| [`screenshots/`](screenshots/) · [`screenshots-round2/`](screenshots-round2/) | 约 1000 张 GUI 证据（Round-1/2/6；**未被 git 跟踪**，本地保留） | 本地 |

### 分级与归档规则

| 级别 | 内容 | 位置 |
|---|---|---|
| L0 活状态 | 未决问题台账（**唯一真源**，状态只在这里改） | `OPEN_ISSUES.md` |
| L1 当前入口 | 目录索引、进行中的交接单 | `README.md`、`HANDOFF_*.md` |
| L2 当前轮证据 | 本轮总报告 + 分片 + 截图 | `REGRESSION_ROUND<N>.md`、`r<N>-findings/`、`screenshots/r<N>/` |
| L3 历史轮次 | 旧报告 / 审阅 / 交接（只读） | `archive/roundN/` |
| L4 规范与专题 | 方法论、打包与构建记录、实现报告 | `archive/reports/` 或对应轮次 |
| 暂存 | 草稿与一次性脚本（**不要提交**，已在 `.gitignore`） | `_work/` |

规则：新一轮开始后，上一轮的 L2 整体移入 `archive/roundN/`；**旧报告不改状态**，状态只在 `OPEN_ISSUES.md` 维护。

---

## 2. 怎么用

- **接到回归/验收任务**：先读 `OPEN_ISSUES.md` 的「2. 未修缺陷 / 待办」与「5. 自动化基线现状」，再按需查 `REGRESSION_ROUND6.md`。
- **要某条问题的原始证据**：按 `OPEN_ISSUES.md` 的「来源」列找到轮次报告与 `r6-findings/` 记录，截图在 `.agents/screenshots/`（Round-6 在 `screenshots/r6/<stream>/`）。
- **新增一轮巡检**：在 `.agents/` 建 `REGRESSION_ROUND<N>.md`，逐条记录放 `r<N>-findings/`，并**同步更新 `OPEN_ISSUES.md`**（新问题入表、已修项移到「已修索引」）；旧轮次整体移入 `archive/`。
- **改产品代码前**：不要以本目录为准，回到 `AGENTS.md` §4 的避坑要点。

---

## 3. 重要前提（仍然适用）

- 测试期间工作树**包含用户并发未提交改动**（`src/`、`qml/`、`translations/` 等）。**不要 revert 这些改动**；行号以当时工作树为准，找不到时按符号名定位。
- 本目录只记录问题与证据，**不包含产品修复**。
- 测试基础设施（`tests/`、`tools/lint/`、`Makefile` 的 test/lint/check、CI）说明已写入根 [`AGENTS.md`](../AGENTS.md) §3，不在这里重复。

---

## 4. 各轮次速查

### Round-6（2026-12-05，只测不修，基线 `30bd329`）
- 自动化：ctest 23/23、lint 7/7、离屏冒烟 `EXIT=124`。问题分布 **P0=0、P1=1 类、P2=11、P3=20**，另 12 项待用户拍板、9 项 Windows 未验证。
- **唯一源码改动**是 `30bd329`（`QImage::flipped` 的 Qt 6.8 CI 兼容，已 push）；其余只记录、未修复 → 详见 [`OPEN_ISSUES.md`](OPEN_ISSUES.md)。
- 注意：报告行号基于 `30bd329`；`ImageService.cpp` 271 行之后比 `a4a5e09` 大 11（兼容修复插入了 11 行）。
- R6 §4 里 R6-05 / R6-14 / R6-16 / R6-17 / R6-19 的状态**已被后续提交推翻**（`8593d8f` / `054c4fc` / `f99a625`），以 [`OPEN_ISSUES.md`](OPEN_ISSUES.md) 为准。

### 历史归档（`archive/`，按轮次）

| 轮次 | 入口 | 一句话 |
|---|---|---|
| Round-1/2 | [`ISSUES.md`](archive/round1-2/ISSUES.md) · [`FIX_REPORT.md`](archive/round1-2/FIX_REPORT.md) · [`ISSUES_ROUND2.md`](archive/round1-2/ISSUES_ROUND2.md) · [`TEST_METHODOLOGY_ROUND2.md`](archive/round1-2/TEST_METHODOLOGY_ROUND2.md) | 6 份 task 测试（FFmpeg / 媒体矩阵 / 硬编参数 / 图片文档 / 图片极端 / QML GUI）+ 第一轮问题表与修复、第二轮人工与自动回归 |
| Round-3 | [`archive/round3/HANDOFF.md`](archive/round3/HANDOFF.md) · [`archive/round3/review/OVERVIEW.md`](archive/round3/review/OVERVIEW.md) | 全链路只读巡检 7 份 + 代码审阅 100 条；交接单已去重浓缩 |
| Round-4 | [`archive/round4/FIX_ROUND4.md`](archive/round4/FIX_ROUND4.md) | Round-3 P0/P1 + 审阅 100 条的修复与验证（94 条全修） |
| Round-5 | [`archive/round5/FEATURES_ROUND5.md`](archive/round5/FEATURES_ROUND5.md) | 字幕多轨/双语、CodeShot 高亮+分页、序号命名/批量冲突、Windows FFmpeg 向导、6 步向导 |
| 重构 | [`archive/refactor/morning-report.md`](archive/refactor/morning-report.md) | 巨型文件拆分为「门面 + 子目录」的晨报与 5 份拆分方案（Round-6 修复 + 模块化） |
| 专题 | [`archive/reports/CODESHOT_REPORT.md`](archive/reports/CODESHOT_REPORT.md) · [`archive/reports/CODEC_SUPPORT_REPORT.md`](archive/reports/CODEC_SUPPORT_REPORT.md) · [`archive/reports/RETRO_EXTREME_REPORT.md`](archive/reports/RETRO_EXTREME_REPORT.md) | CodeShot 实现、追加格式矩阵、复古编码极限；另有 [`PACKAGING.md`](archive/reports/PACKAGING.md)、[`BUILD_PACKAGING_NOTES.md`](archive/reports/BUILD_PACKAGING_NOTES.md)、[`IMPLEMENTATION_LOG.md`](archive/reports/IMPLEMENTATION_LOG.md) |
