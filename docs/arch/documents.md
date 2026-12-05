# 办公文档与容器（document + ZipMini）

> **职责**：办公文档的格式识别、引擎选择与转换（含 PDF 渲染、OFD 原生解析），以及所有 ZIP/OOXML 容器的安全解包（`ZipMini`）。
> **什么时候读**：加输入/输出格式、改引擎回退、动 PDF/OFD 渲染、调超时与大小判定、改 ZipMini 预算时。
> **代码入口**：门面 `src/services/DocumentService.h` + `src/services/document/DocumentServiceCore.cpp`；转换主流程在 `src/services/document/DocumentConvert.cpp`；OFD 在 `src/services/document/ofd/`；ZIP 容器在 `src/core/ZipMini.h`；页面在 `qml/pages/documents/`。
> **权威说明**：用户可读的格式与引擎说明见 [DOCUMENTS.md](../../DOCUMENTS.md)；引擎超时等配置键见 [CONFIG.md](../../CONFIG.md)。

## 1. 它在整体里的位置

- 调用方：`qml/MainWindow.qml` 的文档标签页、拖入路由、任务队列（`category == "doc"` 的任务）。输入：一个办公文档路径 + 目标扩展名（外加可选的页码/DPI 等参数）；输出：目标文件（走临时文件 + 校验 + 原子替换），或渲染出的预览位图。
- 相邻模块：引擎探测/安装与向导共享（见 [wizard.md](wizard.md)）；转换任务由队列调度、超时与取消由 `TaskQueueManager` 触发（见 [queue.md](queue.md)）；`ZipMini` 同时服务 OOXML、OFD、EPUB 与 `tst_zipmini`。

最小数据流（一次转换）：

1. 页面/队列调 `convertDocument()` → 判输入/输出格式是否支持。
2. 选引擎：`enginePriority`（设置）或 `auto` 链路；每个引擎子进程都带 `FFCHAN_ENGINE_TOKEN`。
3. 引擎写同目录临时文件 → 校验 → 原子替换；失败或垃圾输出不会截断用户原文件。
4. 进度、stderr、错误经 `cleanEngineOutput()` 归一化后进任务日志。

最小数据流（预览）：

1. `requestRichPreview()` 先看有没有缓存 PDF：有则秒开。
2. 没有缓存时按「小文档允许自动预览」规则决定是否跳过，再转临时 PDF（或原生渲染器出图）。
3. `DocPdfPreview` 显示指定页；超大输入只显示提示条（`docs.largeFileHint`），用户仍可点「仍要预览」。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 门面、引擎状态属性 | `src/services/DocumentService.h`、`src/services/document/DocumentServiceCore.cpp` |
| 转换主流程与引擎顺序 | `src/services/document/DocumentConvert.cpp` |
| 引擎探测、安装与外部 CLI | `DocumentEngineProbe.cpp`、`DocumentEngineInstall.cpp`、`DocumentEnginesCli.cpp`、`DocumentEnginesWineWps.cpp` |
| 原生解析（OOXML/ODF/EPUB/RTF/XPS）与 PDF 渲染/文本层 | `DocumentNative.cpp`、`DocumentOoxml*.cpp`、`DocumentOdfEpub.cpp`、`DocumentPdf.cpp`、`DocumentPreview.cpp` |
| OFD 解析 / 渲染 / 导出 | `src/services/document/ofd/`（`OfdPackage*` / `OfdTextExtractor` / `OfdRenderer` / `OfdExport` / `OfdWriter`） |
| 大小判定与超时 | `DocumentServiceCore.cpp`（`isLargeInput` / `isPreviewTooLarge`）、`DocumentEnginesCli.cpp`（`engineTimeoutMs`） |
| 进程树清理与错误归一化 | `DocumentEnginesCli.cpp`（`killEngineTree`、`engineEnvironment`）、`src/core/ToolOutputCleanup.h`（`cleanEngineOutput`） |
| ZIP 容器与预算 | `src/core/ZipMini.h`、`third_party/miniz` |

## 3. 关键设计

### 3.1 PDF 页面渲染与文本层探测

- `hasPdfRender()` 在 `FFCHAN_HAS_QT_PDF`（构建时链接 `Qt6::Pdf`）下恒为 true，此时导图与预览都不需要外部程序。
- 只有未内置 Qt PDF 的构建（Arch 包、自建）才需要 `pdftoppm`。注意它属于 poppler；`-decoders` 不需要装。
- 安装向导有「PDF 页面渲染（poppler / pdftoppm）」卡片：
  - 内置 Qt PDF 时显示「内置 · 无需安装」并隐藏安装按钮。
  - 未内置时给 `installEngine("pdftoppm")`（pacman `poppler` / apt·dnf `poppler-utils` / zypper `poppler-tools`，经 pkexec）、复制命令和 poppler 官网。
- PDF→TXT/MD/HTML/DOCX/DOC/RTF 前先跑 `probePdfTextLayer()`：用 Qt6::Pdf 看前 3 页，必要时用 `pdftotext` 复核。
- 无文本层（扫描件/纯图片）或加密 PDF 直接返回可操作提示（导出图片后 OCR / 先解除密码），不要交给 Word COM 空转到 60–180 秒。Office COM 对 PDF 的超时放宽到 180 秒，其他格式仍为 60 秒。

### 3.2 引擎状态与 Wine 校验

- `enginePriority`（配置键 `doc/engine-priority`）只使用「真的能用」的引擎，设置页只是展示。
- Wine Office 的判定不再只看 ProgID 是否存在：`inspectWinePrefix()` 检查 `Software\Classes\<ProgID>\CLSID`（含 Wow6432Node）段里有没有 `@="{...}"` 值。
- Office 修复或覆盖安装后常见「键在但 CLSID 空」，这种前缀会让 VBScript `CreateObject` 返回 424。
- 现在这种前缀会被标记为 installed-but-unregistered：`wineOfficeInstalled=true`、`wineOfficeComRegistered=false`、`hasWineOffice()=false`。
- 标记后既不浪费一次 `wine cscript`，设置页也会灰显「Wine … · COM 未注册」。
- 设置页引擎状态**常显所有引擎**：未安装、未注册、缺 pywpsrpc 都是灰色 chip，不需要点进安装向导才发现。

### 3.3 引擎顺序与回退链

- `auto` 顺序：Office/WPS COM → Pandoc（富文本对）→ 原生解析 → LibreOffice。
- 更准确地说：`runAllOffice()` 之后是 Pandoc；**纯文本/表格目标（csv/tsv/txt/md/html/json/yaml）会让原生解析提前到 LibreOffice 前面**——LibreOffice 的 CSV 导出只保留第一张工作表，docx/pdf→txt 还慢。
- 大文档也走完整链路，见 §3.5。最后还有一条「Pandoc → HTML → 原生 PDF」兜底，给没装 LibreOffice 的 rst/org/tex/adoc → PDF 用。
- `enginePriority` 由设置决定；新增引擎必须同时接入 `missingEngineFor()`（给用户缺件提示）与 `runXxx()` 回退链（真正执行），只接一处会出现「提示有引擎但转换永远走不到」。

### 3.4 大小判定：三个量别混用

| 量 | 含义 |
|---|---|
| `documentBodyBytes()` | zip 主部件解压后大小（docx 的 `word/document.xml`、PPT 幻灯片、Excel 工作表、ODF `content.xml`）；只读 zip 目录不解压；`.doc/.ppt/.xls` 这类 OLE 二进制返回 0 |
| 「解析量」（`parseBytes`） | 有正文用正文；读不到正文时退回文件大小（老格式/EPUB 整个文件就是解析量）。没有单独的 `documentPayloadBytes()` 函数，这个量在 `engineTimeoutMs()` 里就地算 |
| 文件大小 | 压缩包大小（含图片与 WPS 虚胖） |

- 提示与预览跳过只看「解析量」（`isLargeInput()` / `isPreviewTooLarge()`）：
  - zip 格式用正文：提示 = 正文 ≥16 MiB；默认跳过版式预览 = 正文 ≥64 MiB。
  - 老格式 `.doc/.ppt/.xls`（OLE 容器，正文与媒体混在一个 blob 里，拆不开）只有文件 ≥128 MiB 才算大。
- **图片/视频和 WPS 虚胖绝不能被判成超大**：100 MB 的 PPTX/PPT 可能全是图片，转换几秒就完，必须照常自动预览（用户仍可点「仍要预览」）。
- 提示出现在文档页底栏与队列行（`docs.largeFileHint`，队列侧由 `Job::stats` 带出）。已缓存过 PDF 的文件仍走秒开路径。

### 3.5 原生解析的边界：大正文快速失败，遗留表格走 CSV 中转

- 超大正文不精简引擎链：文档再大，`convertDocument()` 也按 `enginePriority` / `auto` 的完整链路尝试。哪个引擎能处理这份异常文档无法预测（WPS 可能比 LibreOffice 快），而且每个引擎已有按大小缩放的超时，静默跳过只会减少机会。
- 唯一必须的特殊处理：**原生解析器快速失败并报准原因**——正文超预算时报「文档内容过大（解压后约 N MB，内置解析上限 128 MB），请使用 LibreOffice 或 Office/WPS 引擎」，不要报「文件可能已损坏/加密」。
- 原生解析上限 = `kMaxTextInputBytes`（128 MB）；txt/csv/md/html 等纯文本输入走同一个常量。
- 遗留表格（`.xls/.xlt/.et/.ett/.xlsb`）没有原生 BIFF 读取器，`tryNativeConvert()` 必须先转 CSV（`xls2csv`，否则 LibreOffice → CSV）再递归进 CSV 管线：`.xls → .csv → txt/csv/md/html/pdf/...`。
- **禁止**交给 Word 式 OLE 文本抽取器：它会把 property-set/样式流当正文吐出来（UTF-16 当单字节读成「愁爀椀愀…」这类乱码）。`isLegacyOffice(inExt) && !isSpreadsheetExt(inExt)` 就是为了不让表格进那条分支。
- 两种工具都没有时给可操作提示（装 catdoc/LibreOffice 或先另存 xlsx）。

### 3.6 引擎子进程必须整棵树清理

- LibreOffice 的 `oosplash` 会 **fork** `soffice.bin`，WPS 自动化服务器会被 pywpsrpc 双 fork。只 `QProcess::kill()` 直接子进程会留下 100 % CPU 的孤儿，越积越多会把整机拖死。
- 所有引擎子进程都由 `DocumentService::engineEnvironment()` 打上 `FFCHAN_ENGINE_TOKEN`（每次运行唯一）。
- 超时/取消时走 `killEngineTree()`：按 token 扫 `/proc/*/environ` 全杀（Windows 用 `taskkill /T`）。只杀直接子进程不够，见上一条。
- 超时时间（`engineTimeoutMs()`）：
  - 设置页「转换超时」可固定为 0–3600 秒（30 秒步进，写入 `doc/conversion-timeout`，见 [CONFIG.md](../../CONFIG.md)）；非 0 时直接覆盖自动值。
  - 自动模式：正文 ≤32 MiB 仍是 60 秒，之后每 MiB 加 2 秒；非正文部分（图片/视频）超过 64 MiB 后每 MiB 只加 0.5 秒；上限 10 分钟。老格式没有正文可读，按文件大小算正文。
- **不要按压缩包大小估**：26 MB 的 docx 可以带 304 MB 的 `document.xml`（1166 页），LibreOffice 需要分钟级时间，60 秒会把它掐断，然后回退到 WPS/Wine 再各烧一个超时。
- 外部引擎错误要归一化：PowerShell/Office COM 的 stderr 是 CLIXML，统一经 `src/core/ToolOutputCleanup.h` 的 `cleanEngineOutput()` 提取 `<S S="Error">` 文本（解码 `_xHHHH_` 转义）后再写入任务日志。
- 不要把 `<Objs …>` XML 原样展示给用户，也不要自己再写一套解析。

### 3.7 OFD（GB/T 33190）原生解析 + 渲染

- `extractOfdToHtmlAndText()` 经 `ZipMini` 解析 `OFD.xml → DocRoot → Document.xml → Pages/Page_N/Content.xml`，提取 `TextCode` 文本并按基线合并成行。
- `src/services/document/ofd/` 已能**原生渲染页面**并导出 PDF/PNG/JPG/WebP/XPS 等目标，**不再需要外部 OFD 阅读器**。旧结论「版式渲染必须用 WPS」已过期，不要再加这类提示。
- 加密包（`encryptions.xml` / `decryptseed.dat` / `entriesmap.dat`）和不含 Unicode 的纯字形 OFD 仍分别报错，不要假装能处理。
- OFD 输入必须在 Office/WPS/LibreOffice 之前走原生分支：COM 打不开 OFD，只会超时并吐 CLIXML。

### 3.8 ZIP / OOXML 容器（ZipMini + miniz）

- `src/core/ZipMini.h` 只保留业务逻辑与 IO：
  - 读取：`QFile` 读字节 → `mz_zip_reader_init_mem` → 预算校验 → `mz_zip_reader_extract_to_heap`（miniz 负责中央目录/本地头校验、zip64、CRC32、UTF-8 名）→ `mz_zip_end`。
  - 写入：`mz_zip_writer_init_heap` + `mz_zip_writer_add_mem` + `mz_zip_writer_finalize_heap_archive` → `QSaveFile` 原子提交。
- 硬性预算：条目 ≤10000、归档 ≤1 GiB、单条目解压 ≤128 MiB、总解压 ≤512 MiB、deflate 压缩比 ≤1000:1（+64 KiB 余量）。任何越界一律 fail closed（输出 map 保持空）。
- **不要**恢复自研 inflate/deflate、直接 zlib 调用，或改用 miniz 的 `*_file` API：源文件编译时带 `MINIZ_NO_STDIO`，Windows 非 ASCII 路径必须走 `QFile` + 内存 API。

## 4. 硬性规则（违反会坏）

- **引擎子进程必须按 token 整树清理**：直接 `kill()` 会留下 fork 出来的孙进程。违反症状：每次超时多一个 100 % CPU 的孤儿，几次之后整机卡死。
- **大小判定用正文，不用压缩包大小**：压缩包里可能全是图片。违反症状：100 MB 图片型 PPTX 被误判超大变慢，或 26 MB 的 docx 被 60 秒掐断。
- **不因为文档大就跳过引擎**：能处理异常文档的引擎不可预测。违反症状：明明装了 WPS 能转，却被静默跳过，用户只看到失败。
- **原生解析超限要报「内容过大」而不是「损坏/加密」**：错误信息决定用户下一步动作。违反症状：用户以为文件坏了去重下，实际只是超了内置上限。
- **OFD 必须先走原生分支**：COM 打不开 OFD。违反症状：每次转 OFD 都要等一个超时，然后吐一堆 CLIXML。
- **遗留表格禁止走 OLE 文本抽取**：会把样式流当正文。违反症状：`.xls` 转出「愁爀椀愀…」乱码。
- **ZipMini 必须 fail closed 且只用内存 API**：解包的是不可信输入；`MINIZ_NO_STDIO` 下没有 `*_file` 符号，Windows 非 ASCII 路径需要 `QFile`。违反症状：压缩比炸弹或坏 CRC 把内存打爆，或把半截内容交给上层解析。
- **新增引擎两处都接**：`missingEngineFor()` 管提示，`runXxx()` 管执行。违反症状：设置页说可用，转换却永远走不到它。
- **错误文本先归一化再进日志**：CLIXML 原样展示等于把 XML 丢给用户。

## 5. 常见改动怎么做

1. 加输入格式：`DocumentFormats.cpp` 的格式表/`isXxx` 分类 → `missingEngineFor()` → `DocumentConvert.cpp` 的引擎链 → 原生解析分支（`DocumentNative.cpp`），最后用最小样本各转一次。
2. 加外部引擎：新 `runXxx()` → 接入 `missingEngineFor()` 与 auto 链 → `engineEnvironment()` 打 token → 超时走 `killEngineTree()`。
3. 改超时或大小阈值：超时只动 `engineTimeoutMs()` 并同步根目录 [CONFIG.md](../../CONFIG.md)；阈值在 `DocumentService.h` 的 `kLargeBodyBytes` / `kPreviewSkipBytes` / `kLegacyLargeInputBytes`，不要在各调用点写数字。
4. 改 PDF/OFD 渲染：先确认 `hasPdfRender()` 分支与 `FFCHAN_HAS_QT_PDF` 编译开关，再改 `DocumentPdf.cpp` / `DocumentOfd.cpp`。
5. 升级 miniz：整组替换 `third_party/miniz`，更新其 `README.md` 的版本记录，并跑 `tst_zipmini`。

## 6. 验证

```bash
cmake --build build -j4
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"   # 期望 124
```

手工验证（没有文档转换的自动化用例）：

1. 新增输入格式：用最小 OFD/PDF 各转一次目标格式，确认能打开。
2. PDF/OFD 边界：扫描件 PDF 转 txt 应立刻提示「先导图再 OCR」；OFD 转 PDF/PNG 原生渲染正常，加密 OFD 报加密而不是崩溃。
3. 超大文档：用一个大 docx 转 PDF，确认没有因为体积被跳过引擎、且超时按正文增长。
4. 遗留表格：`.xls` 转 txt/csv，确认没有乱码。
5. ZipMini：`tools/test/run_test.sh tst_zipmini`（畸形中央目录/坏 CRC/压缩比炸弹/非 ASCII 名往返）。
