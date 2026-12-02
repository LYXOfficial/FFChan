# `.agents/` — FFChan 测试证据与问题清单

本目录是测试阶段产出的**问题证据**，不是产品代码。修复 Agent 请先读：

1. **[`ISSUES.md`](ISSUES.md)** — 汇总问题表（P0–P3、源码位置、复现命令、验证顺序），从这份开始。
2. **[`FIX_REPORT.md`](FIX_REPORT.md)** — 修复与最终验证报告（所有 P1–P3、lint 清零、GIF 转视频功能及 10/10 测试通过记录）。
3. `.agents/findings-ffmpeg.md` — FFmpegService 基础/兼容性测试（task-1）。
3. `.agents/findings-media-matrix.md` — 622 组容器×编码真实矩阵 + 极端叠加（task-4）。
4. `.agents/findings-hw-params.md` — 硬件编码参数、软硬编差异、reverse+trim P1（task-5）。
5. `.agents/findings-image-doc.md` — ImageService/DocumentService 基础测试（task-2）。
6. `.agents/findings-image-extreme.md` — 图片极端参数/损坏输入（task-6）。
7. `.agents/findings-qml-gui.md` — QML 冒烟、GUI 截图、Wizard、UI 容错（task-3）。
8. `.agents/screenshots/` — 第一轮 45 张截图；`.agents/screenshots-round2/` — 第二轮 96 张人工 GUI 截图。
9. `.agents/ISSUES_ROUND2.md` — 第二轮新问题（反向预览、小 GIF 硬编、1×1、jpegtran 等）。
10. `.agents/TEST_METHODOLOGY.md` — 测试方法论、隔离方案、案例目录、Round-2 结果。
11. `.agents/MANUAL_ROUND2.md` / `.agents/FEAT_ROUND2.md` — 第二轮人工/自动化独立报告。
12. `.agents/BUILD_PACKAGING_NOTES.md` — Windows nightly CMake 4 / Linux 便携包 libyaml-cpp 故障与修复记录。
13. `.agents/IMPLEMENTATION_LOG.md` — 本轮构建、发布、版本、FFmpeg 内置、APV/AMR 能力过滤的实现总览。

## 重要前提

- 测试时工作树包含**用户并发未提交改动**（`src/`、`qml/`、`translations/` 等）。**不要 revert 这些改动**；行号以当前工作树为准，找不到时按符号名定位。
- 本目录只记录问题与测试，不包含产品修复。
- 测试基础设施（`tests/`、`tools/lint/`、`Makefile` 的 test/lint/check、`.github/workflows/ci.yml`）的说明已写入根目录 `AGENTS.md` 的「自动化测试与 lint 体系」。
