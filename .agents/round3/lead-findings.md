# Lead 复核发现（Round-3，待并入汇总）

> 时间：2026-12-03 18:15。只读测试，未修改产品代码。

## L-01（P1，文档/资源）LibreOffice 转换超时后不 kill，留下孤儿进程 + 每次 60 s 停顿
- 位置：`src/services/DocumentService.cpp:3306`（`tryLibreOfficeConvert` 的 `proc.waitForFinished(60000)`），失败分支直接 `return false`，QProcess 析构，子进程继续运行。
- 现场证据：
  - 全量 ctest 首轮 `tst_document_service` 超时 300 s；其启动的 `soffice.bin --headless --convert-to txt .../md.docx` 在测试被杀后**继续存活 94 分钟**（PID 148214，后手动 kill）。
  - 隔离 HOME 重跑 `tst_document_service`：每个 docx→txt 路径都打印
    `QWARN: QProcess: Destroyed while process ("/usr/bin/soffice") is still running.`，并留下孤儿 `soffice.bin`；全测 477 s（38 pass / 2 fail / 1 skip）。
  - 用探针直接转换 `generated.docx → txt`：`elapsedMs = 60059`，结果 `engine=Native`——先等 LibreOffice 60 s 超时，再回退内置引擎；期间留下孤儿 LO。
- **根因已定位（2026-12-03 18:44 复核）**：本机 LibreOffice 26.8.3.1 的 Text 导出遇到「body 以表格结尾、表格后没有段落」的 docx 会挂起并写 300+ MB 临时文件；FFChan 原生 `writeMinimalDocx` 生成的 rich.docx 正是这种结构。
  - A/B：`generated.docx`（表格结尾）→ `--convert-to txt` 挂起，25 s 被 KILL；在同一 XML 的 `</w:tbl>` 后插入一个 `<w:p/>` → **rc=0，162 B 正常输出**。
  - 因此这不是单纯的 LO 环境噪声，而是 **FFChan docx writer 的 OOXML 结构缺陷**（表格后缺尾随段落），会让所有 docx→txt 引擎路径在 LO 26.8 上卡 60 s/挂起；同时 `tryLibreOfficeConvert` 超时不 kill，留下孤儿进程。
  - docs-engine 的 rich 素材（表格后有正文）不复现，与本结论不矛盾。
- 影响：文档转 txt/预览路径每次卡 60 s，GUI 无进度提示；孤儿 soffice 累积占 CPU/内存，后续 LO 转换更慢/失败。

## L-02（P2，测试/引擎优先级）新引擎优先级让 2 个旧断言失败，不是功能回归
- `convertDocument()` 默认 auto 顺序现在是：Office/WPS → Pandoc → LibreOffice → Native（`DocumentService.cpp:4079` 起）。
- `tst_document_service::native_csv` 断言 xlsx→html 含 `<table>`：实际走 LibreOffice，输出是 `<table border=...>`，无字面 `<table>`。
- `tst_document_service::pdf_pipeline` 断言 pdf→html 含 `<pre>`：实际走 LibreOffice，输出 `<p>`。
- 用探针复现：`csv.xlsx→html` engine=LibreOffice（473 ms，`htmlTableTags=1`）；`sample.pdf→html` engine=LibreOffice（427 ms，`htmlPreTags=0`）。
- 结论：功能可用，测试断言与新引擎选择脱节；需更新测试（按引擎/属性容错），或明确“native 优先”的产品决策。

## L-03（P2，UI/参数）拖入新文件“清空参数”只清了一部分
- 位置：`qml/pages/ConvertPage.qml:893-967`（`loadInputFile` 的 `if (!preserveParams)` 分支）。
- 已清：裁剪/起止时间、旋转翻转、反向、亮度对比度饱和度、滤镜、模糊锐化、EQ、音量、混响、压缩、限制器、响度、裁剪框、自定义宽高。
- **未清**：输出容器、视频/音频编码器、速率模式/码率/CRF、像素格式、线程、字幕（路径/模式/字体/字号/语言）、HLS 分片参数、采样率/声道、输出文件名（由 `updateOutputSuggestion()` 单独处理）。
- 影响：用户勾选「拖入新文件时清空参数」后，仍继承上一文件的容器/编码器/码率/字幕，输出预期不符；与用户的现场描述一致（“拖入新文件后清空参数没有清空”）。
- 建议：把可持久化参数抽成 `resetEdits(scope)` 或显式列出“清空”语义；批量 `removeBatchItem` 同类问题（P2-8）一并核对。

## L-04（P1，安全）ZipMini P0 仍存在
- 独立 ASAN 探针：伪造 ZIP 中央目录 `uncompressed size=0xFFFFFFFF` → inflate 向零容量缓冲区写入，`SEGV`（`src/core/ZipMini.h:85`）。
- 0x80000000 同样崩溃；0x7FFFFFFF 会分配 2 GB 并返回成功（内存炸弹）。
- 已在 /tmp 保留 `zipprobe_asan`、`bad_ff.zip`；详见 docs 报告。

## L-05（测试体系）
- `tst_codec_matrix` 单跑 264 s，默认 CTest 超时 300 s；并发时超时。建议 TIMEOUT 调至 900–1800 s。
- `tst_document_service` 正常约 477 s（含上述 60 s LO 超时），默认 300 s 必超时。
- `tst_hw_params::vaapiArgConstruction` 仍断言默认 `-qp 23`，实现已改默认目标码率；`tst_round2_features::markdownPreviewConfiguration` 仍匹配 QML 源码字面量。两者需随实现更新。

## L-06（复核：M-02/M-07 误报）
- M4V 实际路径不带 `-f m4v`，FFmpeg 按扩展名选 mp4 muxer，音频/`mov_text` 软字幕均保留；历史审阅的“M4V 丢音轨/软字幕必失败”不成立。
