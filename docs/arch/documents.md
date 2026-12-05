# 办公文档与容器（document + ZipMini）

范围：`src/services/document/`（含 `ofd/`）、`qml/pages/documents/`、`src/core/ZipMini.h`。

## 办公文档转换

- 引擎顺序（auto）：Windows Office/WPS COM → Pandoc（富文本对）→ 原生解析 → LibreOffice；`enginePriority` 由设置决定，新增引擎必须同时接入 `missingEngineFor()` 与 `runXxx()` 回退链。
- **PDF 文本层探测**：PDF→TXT/MD/HTML/DOCX/DOC/RTF 前先跑 `probePdfTextLayer()`（Qt6::Pdf 前 3 页，必要时 pdftotext 复核）。无文本层（扫描件/纯图片）或加密 PDF 直接返回可操作提示（导出图片后 OCR / 先解除密码），不要交给 Word COM 空转到 60–180 秒。Office COM 对 PDF 的超时放宽到 180 秒，其他格式仍为 60 秒。
- **OFD（GB/T 33190）原生解析 + 渲染**：`extractOfdToHtmlAndText()` 经 `ZipMini` 解析 `OFD.xml → DocRoot → Document.xml → Pages/Page_N/Content.xml`，提取 `TextCode` 文本并按基线合并成行；`services/document/ofd/`（`OfdPackage*` / `OfdTextExtractor` / `OfdRenderer` / `OfdExport` / `OfdWriter`）已能**原生渲染页面**并导出 PDF/PNG/JPG/WebP/XPS 等目标，**不再需要外部 OFD 阅读器**——旧结论「版式渲染必须用 WPS」已过期，不要再加这类提示。加密包（`encryptions.xml`/`decryptseed.dat`/`entriesmap.dat`）和不含 Unicode 的纯字形 OFD 仍分别报错。OFD 输入必须在 Office/WPS/LibreOffice 之前走原生分支（COM 打不开 OFD，只会超时并吐 CLIXML）。
- **大文件（≥ `DocumentService::kLargeInputBytes`，16 MiB）**：1）文档页底栏与队列行显示「文件较大，转换可能需要较久」（`docs.largeFileHint`，队列侧由 `Job::stats` 带出）；2）Office/RTF 的高保真预览必须先转 PDF，首次不再自动转换，改为发 `richPreviewSkipped`、预览顶部提示「文件较大，已跳过版式预览」并给「仍要预览」按钮（`requestRichPreview(force=true)`）。已缓存过 PDF 的文件仍走秒开路径。
- **引擎子进程必须整棵树清理**：LibreOffice 的 `oosplash` 会 **fork** `soffice.bin`，WPS 自动化服务器会被 pywpsrpc 双 fork——只 `QProcess::kill()` 直接子进程会留下 100 % CPU 的孤儿，越积越多会把整机拖死。所有引擎子进程都由 `DocumentService::engineEnvironment()` 打上 `FFCHAN_ENGINE_TOKEN`（每次运行唯一），超时/取消时走 `killEngineTree()`：按 token 扫 `/proc/*/environ` 全杀（Windows 用 `taskkill /T`）。超时时间：输入 ≥ `kLargeInputBytes`（16 MiB）时 LibreOffice/Pandoc/Office COM 放宽到 180 秒，避免大文件被 60 秒掐断后回退到更慢的引擎再转一遍。
- **外部引擎错误归一化**：PowerShell/Office COM 的 stderr 是 CLIXML，统一经 `src/core/ToolOutputCleanup.h` 的 `cleanEngineOutput()` 提取 `<S S="Error">` 文本（解码 `_xHHHH_` 转义）后再写入任务日志；不要把 `<Objs …>` XML 原样展示给用户。
- 新增输入格式时手动验证：用最小 OFD/PDF 各转一次目标格式，确认能打开。

## ZIP / OOXML 容器解析（ZipMini + miniz）

- `src/core/ZipMini.h` 只保留业务逻辑与 IO：读取 = `QFile` 读字节 → `mz_zip_reader_init_mem` → 预算校验 → `mz_zip_reader_extract_to_heap`（miniz 负责中央目录/本地头校验、zip64、CRC32、UTF-8 名）→ `mz_zip_end`；写入 = `mz_zip_writer_init_heap` + `mz_zip_writer_add_mem` + `mz_zip_writer_finalize_heap_archive` → `QSaveFile` 原子提交。
- 硬性预算：条目 ≤10000、归档 ≤1 GiB、单条目解压 ≤64 MiB、总解压 ≤256 MiB、deflate 压缩比 ≤1000:1（+64 KiB 余量）；任何越界一律 fail closed。
- **不要**恢复自研 inflate/deflate、直接 zlib 调用，或改用 miniz 的 `*_file` API：源文件编译时带 `MINIZ_NO_STDIO`，Windows 非 ASCII 路径必须走 `QFile` + 内存 API。
- 升级 miniz 时整组替换 `third_party/miniz`，更新其 `README.md` 的版本记录并跑 `tst_zipmini`（畸形中央目录/坏 CRC/压缩比炸弹/非 ASCII 名往返）。
