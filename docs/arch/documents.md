# 办公文档与容器（document + ZipMini）

> **职责**：办公文档的格式识别、引擎选择与转换（含 PDF 渲染、OFD 原生解析），以及所有 ZIP/OOXML 容器的安全解包（`ZipMini`）。
> **什么时候读**：加输入/输出格式、改引擎回退、动 PDF/OFD 渲染、调超时与大小判定、改 ZipMini 预算时。
> **代码入口**：门面 `src/services/DocumentService.h` + `src/services/document/DocumentServiceCore.cpp`；转换主流程在 `src/services/document/DocumentConvert.cpp`，引擎链与 OFD/XPS/标记桥接阶段在 `src/services/document/DocumentConvertEngines.cpp`；OFD 在 `src/services/document/ofd/`；ZIP 容器在 `src/core/ZipMini.h`；页面在 `qml/pages/documents/`。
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
| 转换主流程与引擎顺序 | `src/services/document/DocumentConvert.cpp`（校验/图片导出/引擎 lambda）、`src/services/document/DocumentConvertEngines.cpp`（引擎链、OFD/XPS/标记桥接、PDF/OFD/XPS 兜底） |
| 引擎探测、安装与外部 CLI | `DocumentEngineProbe.cpp`、`DocumentEngineInstall.cpp`、`DocumentEnginesCli.cpp`、`DocumentEnginesWineWps.cpp` |
| 原生解析（OOXML/ODF/EPUB/RTF/XPS）与 PDF 渲染/文本层/扫描页嵌图 | `DocumentNative.cpp`、`DocumentOoxml*.cpp`、`DocumentOdfEpub.cpp`、`DocumentPdf.cpp`、`DocumentPdfStitch.cpp`（分页/纸张拼版）、`DocumentPdfExport.cpp`、`DocumentPdfPageRender.cpp`（逐页光栅化）、`DocumentPreview.cpp` |
| Kindle 电子书（MOBI/AZW/AZW3） | `DocumentMobi.cpp`（包装 vendored `third_party/libmobi`，见该目录 README） |
| OFD 解析 / 渲染 / 导出 | `src/services/document/ofd/`（`OfdPackage*` / `OfdTextExtractor` / `OfdRenderer` / `OfdExport` / `OfdWriter`） |
| 大小判定与超时 | `DocumentServiceCore.cpp`（`isLargeInput` / `isPreviewTooLarge`）、`DocumentEnginesCli.cpp`（`engineTimeoutMs`） |
| 进程树清理与错误归一化 | `DocumentEnginesCli.cpp`（`killEngineTree`、`engineEnvironment`）、`src/core/ToolOutputCleanup.h`（`cleanEngineOutput`） |
| ZIP 容器与预算 | `src/core/ZipMini.h`、`third_party/miniz` |
| 图片转 PDF / 矩阵讲义（多文件合成） | `src/services/document/DocumentCompose.h`、`DocumentComposeCommon.cpp`、`DocumentImageToPdf.cpp`、`DocumentMatrixHandout.cpp`；页面 `qml/pages/documents/DocCompose*.qml` + `DocComposeLogic.js` |

## 3. 关键设计

### 3.1 PDF 页面渲染与文本层探测

- `hasPdfRender()` 在 `FFCHAN_HAS_QT_PDF`（构建时链接 `Qt6::Pdf`）下恒为 true，此时导图与预览都不需要外部程序。
- 只有未内置 Qt PDF 的构建（Arch 包、自建）才需要 `pdftoppm`。注意它属于 poppler；`-decoders` 不需要装。
- 安装向导有「PDF 页面渲染（poppler / pdftoppm）」卡片：
  - 内置 Qt PDF 时显示「内置 · 无需安装」并隐藏安装按钮。
  - 未内置时给 `installEngine("pdftoppm")`（pacman `poppler` / apt·dnf `poppler-utils` / zypper `poppler-tools`，经 pkexec）、复制命令和 poppler 官网。
- PDF→`txt`/`md`/`html`/`htm`/`docx`/`docm`/`dotx`/`dotm`/`doc`/`odt`/`ott`/`rtf` 前先跑 `probePdfTextLayer()`：用 Qt6::Pdf 检查全部页面（>500 页时按步长抽样，含末页），必要时用 `pdftotext` 全文复核。
- 加密 PDF 直接返回解除密码提示；无文本层（扫描件/纯图片）时：
  - 纯文本目标（`txt`/`md`）直接拦截并给出「先导图再 OCR 或改用支持图片格式」的可操作提示。
  - 支持图片的文档目标（`html`/`htm`/`docx`/`docm`/`dotx`/`dotm`/`doc`/`rtf`/`odt`/`ott`）不再空转 Word COM 或直接失败，而是走 `exportScannedPdfWithImages()`（`DocumentPdfExport.cpp`）逐页渲染并通过 `ZipMini::StreamWriter` 流式打包（ODT/OTT 首项写无压缩 `mimetype` 且 `manifest.xml` 补 `manifest:version="1.2"`），同时在完成消息里标明不含可编辑文字及任何 DPI 夹取/降采样。单页渲染失败必须报错，不得静默丢页。
  - `ofd`/`xps` 不在 `exportScannedPdfWithImages()` 中，继续走 `DocumentConvertEngines.cpp` 链尾的 `writePdfToOfd` / `writePdfToXps`（固定 200 DPI）。Office COM 对含文本 PDF 的超时放宽到 180 秒，其他格式仍为 60 秒。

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
- **可编辑 Word 目标走 PDF 桥**：`docx` / `doc` / `rtf` 需要流式文档，而原生写入器只输出纯文本。`DocumentConvertEngines.cpp` 的 OFD 分支先判 `enginePriority != native` 且本机有 Office/WPS/Wine/LibreOffice，再用 `tryOfdToPdf` 渲染无损 PDF，然后**递归调用 `convertDocument(pdf, out)`** 复用整条 PDF→Word 链（引擎优先级、文本层探测、180 s COM 超时、staging/原子替换全部继承）。桥接前必须先 `extractOfdToHtmlAndText()` 确认有 Unicode 文本：纯图 OFD 否则会白渲染一遍再产出空 Word。没有重排引擎时保持原有纯文本提取，不白渲染。
- 桥接失败（引擎超时/崩溃）会回退到原生纯文本提取，日志里有 `[OFD → PDF → Word]` 记录；`enginePriority=native` 时**永不桥接**（用户显式要求只用内置引擎）。
- 已知取舍：LibreOffice 的 `writer_pdf_import` 会把每行文字变成整页文本框，并把部分中日韩字形映射到康熙部首/兼容汉字（如 `一` → `⼀`，视觉一致但搜索/复制会失配）；Word 的 PDF 重排没有这个问题。这是引擎侧行为，不要在本项目里写清洗补丁。

### 3.7.1 XPS / OXPS 的同类桥接

- XPS 同样是固定版式：内置读取器只从 `.fpage` 抽 `<Glyphs>`，每页拼成**一个段落**，比 OFD 还粗。
- `DocumentNative.cpp` 里原有「XPS→PDF→LibreOffice」桥接**永远走不到**：文本提取成功就先 `return writeMinimalDocx(plain)` 了；且它直接调 `tryLibreOfficeConvert`，绕过引擎优先级。
- 现在与 OFD 一致：`DocumentConvertEngines.cpp` 的判断在引擎链之前——`docx`/`doc`/`rtf` 目标先 `extractXpsToHtmlAndText()` 探一次文本，有文本且本机有重排引擎时 `tryXpsToPdf` → 递归 `convertDocument(pdf, out)`；无工具或无引擎才回退纯文本，并明确提示「仅提取文字，版式不保留」。
- 图像型 XPS（例如本项目 `writePdfToXps` 的产物，整页是 PNG）**不进桥**：转出来的 PDF 没有文本层，PDF→Word 链的文本层探测会拒绝它；这种文件继续走原生读取器里的 LibreOffice 整页图片桥，版式仍然是保留的。
- 桥接一律写在 `convertDocument`（外层），不要写进 `tryNativeConvert`：外层负责 `workPath` staging 与 `publish()`，在里层再递归一次会把两套 staging/引擎标签搅在一起。

### 3.7.2 Markdown / EPUB / Kindle → Word 的 HTML 桥与 OFD 目标顺序

- Markdown / EPUB / Kindle 容器没有能直接打开它们的引擎：Pandoc 在时由 `pandocRichPair` 接管（Kindle 不在 Pandoc 输入格式里，永远走桥）；没有 Pandoc 时内置只输出纯文本。
- 引擎链之前多一步统一的 **HTML 桥**：目标 `docx/docm/dotx/doc/rtf/odt` + 本机有 LibreOffice / Office / WPS / Wine 任一 + `enginePriority != native` + **Pandoc 写不了该目标**（没装 Pandoc，或目标不在 `pandocFriendly` 里，如 `doc/docm/dotx`）时，内置先出结构化 HTML，再 `convertDocument(html, out)` 递归；引擎按正常优先级选，标签 `Native HTML + <engine>`。失败则照旧回退纯文本（带「仅提取文字，版式不保留」提示）。
  - 判断条件必须是「Pandoc 能不能**同时**读源格式、写目标格式」（`pandocCoversPair`），不能只写「有没有装 Pandoc」：只看写入端会让 `md→doc` 落到内置的 RTF 伪装 `.doc`（325 B、无标题无表格）；而只看安装状态又会让 `mobi→docx` 在装了 Pandoc 的机器上跳过桥、退化成纯文本。
- 因此 **Word / WPS / Wine Office 的 `wordFamily` 必须接受 `html`/`htm` 输入**（`DocumentEnginesCli.cpp` 的 Windows COM、`DocumentEnginesWineWps.cpp` 的 Wine 与 Linux WPS 三处）。
- Linux 原生 WPS 走 pywpsrpc：需要数据目录下的 `pywpsrpc-venv`（`AppPaths::dataDirectory()/pywpsrpc-venv/bin/python` 能 import `pywpsrpc`），否则 `hasLinuxWps()` 为 false、设置页显示灰色 chip。实测 WPS 导入 HTML 会**保留内联 `data:` 图片**（写进 `word/media/`），比 Wine Word 强；首次调用有约 10 s 的 WPS 启动开销。
- **PDF 不能喂给 Wine Word**：实测 `Documents.Open(pdf)` 会把原始 `%PDF-1.7` 字节当正文，导出的 docx 全是二进制垃圾；`tryWineOfficeConvert()` 里对 PDF 的拒绝是有意为之，不要为了“PDF 重排”放开。原生 Windows Word 的 PDF Reflow 反而可用（COM 路径保留 PDF 输入）。
- **Wine Word 的 HTML 导入不嵌图**：`data:` URI 会被写成外部链接，同目录相对路径的 `<img>` 也不会进 `word/media`。文字/标题/列表/表格正常，这是 Wine 侧限制，不要在本项目里再补图片注入。
- **LibreOffice 的 HTML 导入必须带 `--infilter=HTML (StarWriter)`**：默认走 `HTML (StarWriter/Web)` 模块，该模块没有 Word 导出过滤器，`--convert-to docx` 直接报 `no export filter`，`html→docx` 会静默退回纯文本。同理 PDF 用 `writer_pdf_import`，两者都在 `tryLibreOfficeConvert()` 里按「输入格式 + Writer 目标」判断。
- **OFD 目标顺序**：`outExt == ofd` 的原生快捷路径原本排在引擎链之前，而 `writeTextDocToOfd()` 只写文字片段——docx/xlsx/epub→ofd 会**丢图片和分页**。现在 Office/EPUB 类输入先 `convertDocument(input, tmpPdf)` 再 `writePdfToOfd()` 整页封包（200 DPI 页面图，版式完整、文字不可选）；文本/表格类输入仍走文字版 OFD（体积小、可选中）。`enginePriority=native` 时不桥接。
- **内置 HTML→PDF 渲染器（`renderTextDocToPdf`）的两个坑**：
  - 不要用 `QTextDocument::print()`：它会叠加自己的一套页边距，正文被挤进约 138 mm 宽、居中、左右各空 36 mm。现在手动 `clone → setTextWidth(页面净宽) → 逐页 drawContents`，单位统一按 pt 缩放。
  - **`QTextDocument::clone()` 不复制 `baseUrl`**，而 Markdown/HTML 的相对 `<img src="...">` 依赖 baseUrl 解析。克隆后必须 `setBaseUrl(doc.baseUrl())`，否则图片全是 16×16 破图占位符。



### 3.7.3 Kindle 电子书（MOBI / AZW / AZW3）

- 容器本质：PalmDB 记录库，正文用 PalmDOC（1/2）或 HUFF-CDIC（17480）压缩；`.azw3` 是 KF8（FDST + skeleton/fragment 索引），`.azw` 可能是 MOBI6、KF8 或两者合一的 combo 文件。整套二进制解析约 1500 行，所以直接 vendor [libmobi 0.12](https://github.com/bfabiszewski/libmobi)（LGPL-3.0-or-later）到 `third_party/libmobi/`，`DocumentMobi.cpp` 只做桥接。
- vendor 清单写在 `third_party/libmobi/README.md`：只编 13 个 `.c`（加头文件）。**不含** `encryption.c` / `sha1.c` / `randombytes.c`（DRM 规避能力），也**不含** `miniz.c`（用已有的 `ZLIB::ZLIB`，避免与 `third_party/miniz` 的 `mz_*` 符号重复定义）。宏契约：`USE_XMLWRITER`，不定义 `USE_ENCRYPTION` / `USE_MINIZ` / `USE_LIBXML2`。
- 对外契约与 EPUB 完全一致：`extractMobiToHtmlAndText()` 输出 `htmlOut` + `plainOut`，图片按 `resourceNNNNN.ext` 反查 `rawml->resources` 内联成 `data:` URI（50 张 / 单图 2 MiB / 合计 32 MiB 封顶，超限保留原引用）。因此预览、PDF/OFD/图片导出、`docx/odt/rtf` 的 HTML 桥全部自动复用，不需要为 Kindle 单独写导出路径。
- **禁止把 `.mobi` 路径交给任何外部引擎**：LibreOffice 会把 PalmDB 记录当纯文本导入，返回「成功」但内容是一坨二进制乱码。`DocumentConvertEngines.cpp` 用 `kindleContainer` 一次性挡掉 `runWinOffice` / `runLinuxWps` / `runWineOffice` / `runPandoc` / `runLibre` 五个入口，只剩原生读取器；HTML 桥不受影响，它用临时 `.html` 重新进入 `convertDocument()`。
- **DRM 在引擎链之前快速失败**：`probeMobiEncryption()` 只读 PDB 头（0x4C 记录数、记录表首项偏移）和 record 0（`encryption_type` @12、"MOBI" @16），代价是两次 `read`。加密文件直接返回可操作提示，与「加密 PDF 不打给 Word COM」同一策略。禁止为了「能读用户自己的书」打开 `USE_ENCRYPTION`：libmobi 的 V1 密钥直接从文件自身推导（`mobi_drmkey_get_v1`），开启即等于内建规避手段。
- **`epub` / `rst` / `tex` / `org` / `adoc` 目标需要 Pandoc**：Pandoc 读不了 PalmDB，所以先由原生读出 HTML，再 `convertDocument(tmp.html, out)` 交给 Pandoc（标签 `Native HTML + Pandoc`）。没有 Pandoc 时这几个目标直接失败，`missingEngineFor()` 已在界面上提示缺件。不要把它们从 `compatibleTargets()` 里删掉——桥接是可用路径。
- 已知取舍：图片型漫画（如 azw3 漫画）纯文本为空，预览与 `epub` 行为一致；导出 `txt` 会得到空文件。Print Replica（azw4）等没有 HTML 正文的容器返回「没有可提取正文」。

### 3.8 ZIP / OOXML 容器（ZipMini + miniz）
- `src/core/ZipMini.h` 只保留业务逻辑与 IO：
  - 读取：`QFile` 读字节 → `mz_zip_reader_init_mem` → 预算校验 → `mz_zip_reader_extract_to_heap`（miniz 负责中央目录/本地头校验、zip64、CRC32、UTF-8 名）→ `mz_zip_end`。
  - 写入：`ZipMini::StreamWriter`（`mz_zip_writer_init` 自定义 `m_pWrite` 直接流式写入 `QSaveFile` 并支持 `MZ_NO_COMPRESSION` 首项写入），单页/流式导出无需把全包驻留内存；`writeAllEntries()` 亦复用同一路径。
- 硬性预算：条目 ≤10000、归档 ≤1 GiB、单条目解压 ≤128 MiB、总解压 ≤512 MiB、deflate 压缩比 ≤1000:1（+64 KiB 余量）。任何越界一律 fail closed（输出 map 保持空）。
- **不要**恢复自研 inflate/deflate、直接 zlib 调用，或改用 miniz 的 `*_file` API：源文件编译时带 `MINIZ_NO_STDIO`，Windows 非 ASCII 路径必须走 `QFile` + 内存 API。

### 3.9 多文件合成：图片转 PDF 与矩阵讲义

- 代码入口：`DocumentCompose.h`（选项结构与共享工具声明）、`DocumentComposeCommon.cpp`（选项解析、纸张、解码、旋转、裁白边、适配矩形、PDF 写入器、PDF 页面源）、`DocumentImageToPdf.cpp`（`DocumentService::imagesToPdf`）、`DocumentMatrixHandout.cpp`（`DocumentService::exportMatrixHandout`）。
- 页面与队列：`qml/pages/documents/DocCompose*.qml` + `DocComposeLogic.js`；队列入口 `TaskQueueManager::enqueueDocumentComposeTask()`，仍走 `category == "doc"`，管线与输入列表放在 `payloadOpts["mode"]` / `payloadOpts["inputs"]`（这样历史记录、重跑、输出冲突处理全部复用）。
- 选项键一律在 `parseComposeOptions()` 里夹取，QML 传什么都不会产生 0 mm 页面或越界旋转；新增选项必须同时加到 `ComposeOptions`、`parseComposeOptions()` 与 QML 卡片三处。
- 写入统一走 `ComposePdfWriter`：`setResolution(72)` + 0 页边距，画布单位就是 pt。**页面尺寸/方向必须在创建页之前设置**：第一页在 `startPage()` 里连同 writer 一起创建，之后每页 `setPageSize()` / `setPageOrientation()` + `newPage()`（QPdfWriter 支持逐页换纸张，已实测 A4 纵向 → A4 横向 → 自定义 100×200 mm）。
- 图片解码：`QImageReader` + `setAutoTransform(true)`（EXIF），失败回退 FFmpeg；解码后统一 `composeFlattenOnWhite()`，透明像素变纸白，避免 PDF 阅读器把透明区域显示成黑块。
- 落版分辨率：`composePlacedPixels()` 按 `maxDpi` 与 2400 万像素预算算出该放多少像素，再 `composeDownscale()`。**不要**把原图直接 `drawImage` 到页面：5000 万像素的照片会让单页 PDF 体积失控。
- 矩阵讲义的文档输入：PDF 直接读；其它文档先 `convertDocument(in, tmp.pdf)`，再用 `ComposePdfSource` 逐页渲染（内置 Qt PDF；缺失时回退 `pdftoppm` + `pdfinfo`）。文档页按「落版尺寸 × 渲染 DPI」渲染，旋转在渲染之后做一次，避免多留一份全尺寸副本。
- 取消与关闭：`ScopedConversionAbort`（`m_abortConversion` / `m_shuttingDown`），每个输入与每一页都检查；失败或取消时 `StagingGuard` 删掉暂存文件，绝不留下半截 PDF。
- 已知取舍：统一比例模式只用图片头信息（不解码）求最大尺寸，裁白边只会让图片更小，所以系数永远不会溢出页面；「原始大小」超出页面时按裁切处理而不是缩放。

## 4. 硬性规则（违反会坏）

- **引擎子进程必须按 token 整树清理**：直接 `kill()` 会留下 fork 出来的孙进程。违反症状：每次超时多一个 100 % CPU 的孤儿，几次之后整机卡死。
- **大小判定用正文，不用压缩包大小**：压缩包里可能全是图片。违反症状：100 MB 图片型 PPTX 被误判超大变慢，或 26 MB 的 docx 被 60 秒掐断。
- **不因为文档大就跳过引擎**：能处理异常文档的引擎不可预测。违反症状：明明装了 WPS 能转，却被静默跳过，用户只看到失败。
- **原生解析超限要报「内容过大」而不是「损坏/加密」**：错误信息决定用户下一步动作。违反症状：用户以为文件坏了去重下，实际只是超了内置上限。
- **OFD 必须先走原生分支**：COM 打不开 OFD。违反症状：每次转 OFD 都要等一个超时，然后吐一堆 CLIXML。唯一例外是 Word 类目标：先原生渲染 PDF，再把 **PDF** 交给外部引擎重排，绝不能把 `.ofd` 直接丢给 COM。
- **Office 文档 → OFD 必须走 PDF 封包，不能用文字 OFD 省体积**：`writeTextDocToOfd()` 不写图片。违反症状：docx 里的图、表格底板、页眉页脚在 OFD 里全部消失。
- **Pandoc 必须带 `--standalone`**：不带时模板型 writer（rtf/latex/rst/org/html）只输出片段——RTF 连 `{\rtf1` 头都没有，`validateConvertedOutput()` 会判定「不是有效的 RTF/OLE 文档」并退回纯文本。
- **HTML → Word 的 LibreOffice 调用必须带 `--infilter=HTML (StarWriter)`**：否则 LO 用 `HTML (StarWriter/Web)` 模块打开，该模块没有 Word 导出过滤器，`--convert-to docx` 报 `no export filter`。违反症状：HTML 桥和 `html→docx` 静默退回纯文本。
- **原生写 Word 时不许静默**：内置 Word 写入器只出段落。`runNative()` 对结构化输入（非 txt/csv/json/表格）输出 `docx/doc/rtf/odt` 时，消息必须是「仅提取文字，版式不保留」。违反症状：裸机（无 Pandoc / Office / LibreOffice）用户以为版式保住了。
- **遗留表格禁止走 OLE 文本抽取**：会把样式流当正文。违反症状：`.xls` 转出「愁爀椀愀…」乱码。
- **ZipMini 必须 fail closed 且只用内存 API**：解包的是不可信输入；`MINIZ_NO_STDIO` 下没有 `*_file` 符号，Windows 非 ASCII 路径需要 `QFile`。违反症状：压缩比炸弹或坏 CRC 把内存打爆，或把半截内容交给上层解析。
- **新增引擎两处都接**：`missingEngineFor()` 管提示，`runXxx()` 管执行。违反症状：设置页说可用，转换却永远走不到它。
- **错误文本先归一化再进日志**：CLIXML 原样展示等于把 XML 丢给用户。
- **Kindle 容器禁止进外部引擎链**：LibreOffice 会把 PalmDB 记录当文本「成功」导入。违反症状：DRM 或损坏的 `.mobi` 转出几百字节乱码，界面却显示转换完成。
- **不要给 libmobi 加回 `encryption.c` 三件套**：开启 `USE_ENCRYPTION` 后 V1 加密文件无需任何用户密钥即可解密（`mobi_drmkey_get_v1` 从文件自身推导），等于把规避手段编进 MIT 发布物。

## 5. 常见改动怎么做

1. 加输入格式：`DocumentFormats.cpp` 的格式表/`isXxx` 分类 → `missingEngineFor()` → `DocumentConvertEngines.cpp` 的引擎链 → 原生解析分支（`DocumentNative.cpp`），最后用最小样本各转一次。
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
   Kindle：`.mobi`（MOBI6）与 `.azw3`（KF8）各转一次 `txt`/`docx`/`pdf`；加密样本必须立刻报「DRM」而不是跑完引擎链；损坏样本必须报解析失败而不是「成功」。
2. PDF/OFD 边界：扫描件 PDF 转 `txt`/`md` 应立刻提示「先导图再 OCR」，转 `docx`/`html`/`odt`/`rtf` 应直接嵌图成功并提示不含可编辑文字；OFD 转 PDF/PNG 原生渲染正常，加密 OFD 报加密而不是崩溃。
3. 超大文档：用一个大 docx 转 PDF，确认没有因为体积被跳过引擎、且超时按正文增长。
4. 遗留表格：`.xls` 转 txt/csv，确认没有乱码。
5. ZipMini：`tools/test/run_test.sh tst_zipmini`（畸形中央目录/坏 CRC/压缩比炸弹/非 ASCII 名往返）。
