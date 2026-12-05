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
14. `.agents/RETRO_EXTREME_REPORT.md` — 复古编码器极限/能力过滤/UI 追加测试报告（ctest 16/16、lint 7/7、4 个真实导出缺陷 + 1 个 UI 规格展示问题）。
15. `.agents/CODEC_SUPPORT_REPORT.md` — MP2 / RMVB / H.263 / Speex / DTS / MPEG-1 Part 2 / M3U-M3U8(HLS) 追加与文档化记录，含 ENOSPC(/tmp) 事故与 `TMPDIR` 规避说明。
16. 根目录 `CODEC.md` — 全部容器、编码器、像素格式、兜底规则、HLS 分片参数/字幕矩阵与输入识别的权威文档。
17. `.agents/HLS_SUBTITLE_PLAN.md` — HLS 分片参数、软字幕、烧录字幕（字体/字号/语言）、sidecar 与 HLS WebVTT 的探测结果。
17. `.agents/CODESHOT_REPORT.md` — 代码截图工坊：独立页面、22 语言/10 配色/3 边框、编辑器实时高亮、比例锁定与自动缩放、预览灯箱、导出与本地文件打开；含测试结果与截图索引。

## Round-3（2026-12-03，最终树 `a2826674`，只读全链路）

18. **[`round3/HANDOFF.md`](round3/HANDOFF.md) — 交接单（先读这份）**：待修复（P0/P1/P2/P3）+ 待用户决定 + 测试/CI 修复 + 历史报告标记结果，已去重浓缩。
19. [`round3/codec.md`](round3/codec.md) — 编解码/容器/HLS/约束/门控真实出片矩阵；`media.md` 28 条逐条状态。
20. [`round3/subtitles.md`](round3/subtitles.md) — 字幕烧录效果截图、软/烧录/sidecar/HLS 实测、S-01…S-08 与用户字幕改造项。
21. [`round3/ui-ux.md`](round3/ui-ux.md) — 六页 × 主题/语言/分辨率、Wizard、队列、编码约束反馈、拖入清空参数；UI3-01…07。
22. [`round3/docs.md`](round3/docs.md) — 办公文档 69 产物全链路、DOC3-01…09、D1–D30 状态、D1 实机崩溃证据。
23. [`round3/docs-engines.md`](round3/docs-engines.md) — 多引擎 170 次真实转换、保真度对比、DOCE3-01…18、引擎优先级。
24. [`round3/features.md`](round3/features.md) — CodeShot/批量/右键菜单/单实例/并行队列；FEAT3-01…11；CSS 高亮逐项。
25. [`round3/lead-findings.md`](round3/lead-findings.md) — Lead 复核：ZipMini P0、LO 超时/孤儿、docx 表格结尾根因、测试漂移、拖入清空参数。
26. `.agents/round3/screenshots/{subtitles,ui,docs,docs-engines,features}/` — Round-3 截图（约 130 张）。


## 重要前提

- 测试时工作树包含**用户并发未提交改动**（`src/`、`qml/`、`translations/` 等）。**不要 revert 这些改动**；行号以当前工作树为准，找不到时按符号名定位。
- 本目录只记录问题与测试，不包含产品修复。
- 测试基础设施（`tests/`、`tools/lint/`、`Makefile` 的 test/lint/check、`.github/workflows/ci.yml`）的说明已写入根目录 `AGENTS.md` 的「自动化测试与 lint 体系」。

## Round-6（2026-12-05，只测不修，基线 `30bd329` = `a4a5e09` + Qt 6.8 CI 兼容修复）

31. **[`REGRESSION_ROUND6.md`](REGRESSION_ROUND6.md) — 本轮总报告（先读这份）**：自动化基线（ctest 23/23、lint 7/7、离屏冒烟 124）、
    图片工坊 `cropAngle` 全角度矩阵与预览/导出一致性、媒体字幕双语/内嵌/trim、文档 OFD/扫描件 PDF/CodeShot fallbackFont/单实例、
    UI/i18n 热切换与窄窗；**P0=0、P1=1 类、P2=11、P3=20**，含待用户拍板 12 项与 Windows 未测 9 项。
32. `.agents/r6-findings/{lead,img,media,doc,ui}.md` — 五个测试流的逐条记录（行号、复现、实际/期望、截图路径）。
33. `.agents/screenshots/r6/{lead,img,media,doc,doc2,ui,ui2,rot}/` — 本轮约 640 张证据截图。
34. `.agents/r6-tools/` — 可复用工具：`gui_lib.sh`（隔离 Xvfb 会话/文件对话框/截图）、`xdnd_drop.c`（真实 X11 拖放注入）、
    `make_assets.py`（确定性素材，含 150MP/409MP 图与 OFD/扫描 PDF）、`imgcheck.py`（像素核验）。
35. 说明：本轮唯一源码改动是 `30bd329`（`QImage::flipped` 的 Qt 6.8 兼容，已 push）；其余全部问题只记录、未修复。
    报告行号基于 `30bd329`；`ImageService.cpp` 中 271 行之后的行号比 `a4a5e09` 大 11（兼容修复插入了 11 行）。
