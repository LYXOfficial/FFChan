# DocumentService 无行为变更拆分方案（代码考古 / 重构规划）

目标文件：`src/services/DocumentService.cpp`（5844 行）、`src/services/DocumentService.h`（185 行）。
产出目标：把单一 5844 行实现拆成 19 个 `.cpp` 实现单元 + 1 个内部头文件，**每个 < 600 行**，公开头文件与全部 QML / 测试可见符号逐字节不变。

> 本文只读仓库得出，所有行号均为 `DocumentService.cpp` / `DocumentService.h` 当前 HEAD（`30bd329`）真实行号。
> 本文件是唯一被写入的文件；未修改任何源码、未构建、未跑测试。

---

## 0. 不变量（拆分过程中任何一步都不得破坏）

| # | 不变量 | 校验方式 |
|---|--------|----------|
| I1 | `DocumentService.h` 的类名、`Q_OBJECT`、18 个 `Q_PROPERTY`、18 个 `Q_INVOKABLE`、7 个 signal、10 个 private 方法签名、全部成员变量一字不改 | `git diff src/services/DocumentService.h` 必须为空 |
| I2 | QML 上下文属性名 `docService` 不变（`src/app/Loader.cpp:201`），因此类名/头文件路径不变 | 无 qmlRegisterType，改名即破坏 |
| I3 | 18 个属性 / 18 个方法的**语义**不变（含 `hasPdfRender()` 的 `#ifdef` 分支、`installing()` 以 `m_installProc != nullptr` 判定） | 见 §3 清单 |
| I4 | 全部用户可见中文字符串（错误信息、引擎标签）逐字节不变 | `git diff` 只允许出现「整块搬移」 |
| I5 | `convertDocument()` 的引擎顺序、暂存文件 → 校验 → 原子 rename 流程、`enginePriority` 分支顺序不变 | `tests/unit/tst_document_service.cpp` 全绿 |
| I6 | 不新增可变静态状态、不改锁粒度、不新增 `QObject` 子类 | code review |
| I7 | `#ifdef Q_OS_WIN` / `Q_OS_LINUX` / `FFCHAN_HAS_QT_PDF` 的条件编译分支必须原样随迁，且保留各自的 `#else Q_UNUSED(...)` 存根 | Linux + Windows 双平台 CI |

---

## 1. 现状结构：逐块清单

### 1.1 顶层骨架

| 行号 | 内容 | 职责 |
|------|------|------|
| 1–44 | `#include` 主体（自有头 + Qt + yaml-cpp） | 单一 TU 的隐式依赖来源（见 §5.4） |
| 46–49 | `#ifdef FFCHAN_HAS_QT_PDF` 内 `<QPdfDocument>`/`<QPdfSelection>` | Qt6::Pdf 可选依赖 |
| 51 | `namespace FFChan {` | 命名空间开 |
| 53 | `namespace {` | **匿名 namespace 开（全部内部实现，2538 行）** |
| 2590 | `} // namespace` | 匿名 namespace 闭 |
| 2592–5842 | `DocumentService` 成员函数定义 | 类实现（3251 行） |
| 5844 | `} // namespace FFChan` | 命名空间闭 |

### 1.2 匿名 namespace（53–2590）

按出现顺序，行号区间 / 符号 / 一句话职责：

| 行号 | 符号 | 职责 |
|------|------|------|
| 55–56 | `isExcelOoxml` / `isOdfExcel` 前置声明 | 供 `isSpreadsheetExt` 前向调用 |
| 58–62 | `kMaxTextInputBytes` / `kMaxXlsxCollectedRows` / `kMaxXlsxColumns` / `kMaxXlsxDeclaredRows` / `kMaxStitchPixels` | 输入与导出预算常量 |
| 66–70 | `shellSingleQuote` | POSIX sh 单参数转义 |
| 74–84 | `xmlSafeText` | 剔除 XML 1.0 禁止的 C0 控制字符 |
| 86 | `xmlEscapeText` | `xmlSafeText` + `toHtmlEscaped` |
| 92–125 | `sanitizeHtmlFragment` | EPUB/XHTML 主动内容白名单清洗（script/iframe/on*/javascript:） |
| 129–136 | `localAttribute` | 按 local name 取 XML 属性（绕开 `w:val` 前缀问题） |
| 138–147 | `isExecutableFile` | 可执行文件判定（Windows 只判存在） |
| 151–169 | `expandPageIndexToken` | 展开 `{n}` / `{n:0Nd}` |
| 174–187 | `indexedPageStem` | 按用户正则生成分页文件名主干（剥离路径分隔符） |
| 189–200 | `stagingPathForOutput` | 目标同目录隐藏暂存名（`.<name>.ffchan-<pid>-<seq>.<ext>`） |
| 202–207 | `readFilePrefix` | 读文件头 N 字节 |
| 209–220 | `readFileSuffix` | 读文件尾 N 字节 |
| 222–226 | `looksLikeZipArchive` | ZIP 魔数 + EOCD 尾标记 |
| 228–233 | `looksLikePdfDocument` | `%PDF-` 头 + `%%EOF` 尾 |
| 235–238 | `looksLikeRtfDocument` | `{\rtf` 头或 OLE2 CFBF 头 |
| 243–288 | `validateConvertedOutput` | 引擎产物按扩展名校验（PDF/ZIP/RTF/HTML 魔数） |
| 293–307 | `publishStagedOutput` | 校验通过后覆盖最终目标（失败只删暂存） |
| 309–338 | `decodeRtfByteRun` | RTF `\hh` 字节串按 `\ansicpg` 解码（GB18030/Big5/SJIS/EUC-KR） |
| 340–343 | `isSpreadsheetExt` | 表格族扩展名归并判定 |
| 345–348 | `resolvedFFmpegPath` | 取设置里的 FFmpeg 路径（WebP 兜底用） |
| 350–394 | `parseDelimited` | CSV/TSV 带引号解析 |
| 396–411 | `serializeDelimited` | CSV/TSV 序列化（引号转义） |
| 413–425 | `rowsToHtmlTableFragment` | 行集 → `<table>` 片段（首行 th） |
| 427–433 | `rowsToHtmlTable` | 行集 → 完整 HTML 文档 |
| 435–460 | `rowsToMarkdownTable` | 行集 → Markdown 表格 |
| 462–495 | `yamlToJson` | YAML 节点 → `QJsonValue` |
| 497–519 | `jsonToYaml` | `QJsonValue` → YAML 节点 |
| 521–528 | `renderTextDocToPdf` | `QTextDocument` → PDF（150 dpi / A4 / 16mm 边距） |
| 530–559 | `saveImageWithFormat` | 图片按格式落盘（WebP 缺失时 FFmpeg 兜底） |
| 561–613 | `stitchPagesGrid` | 页面位图拼 C×R 长图（含 32768 / 2 亿像素上限） |
| 615 | `// ===== Pure C++ Native OOXML / ODF / PDF Parsers & Writers =====` | 分区注释 |
| 617–627 | `xmlColumnToIndexHelper` | 单元格引用 → 列字母 |
| 629–641 | `colLettersToZeroBased` | 列字母 → 0 基列号（饱和到 XFD） |
| 643–652 | `colZeroBasedToLetters` | 0 基列号 → 列字母 |
| 654 | `isWordOoxml` | Word OOXML 扩展名族 |
| 656–659 | `isPptOoxml` | PowerPoint OOXML 扩展名族 |
| 661–663 | `isExcelOoxml` | Excel OOXML 扩展名族 |
| 665 | `isOdfWord` | ODF 文字族 |
| 667 | `isOdfPpt` | ODF 演示族 |
| 669 | `isOdfExcel` | ODF 表格族 |
| 671–697 | `wordComFormatId` | Word COM `SaveAs` 格式号表 |
| 699–723 | `excelComFormatId` | Excel COM 格式号表 |
| 725–753 | `pptComFormatId` | PowerPoint COM 格式号表 |
| 755–792 | `tryXpsToPdf` | XPS→PDF：xpstopdf / mutool / gxps 三级外部工具 |
| 794–888 | `writePdfToXps` | PDF→XPS：Qt6::Pdf 逐页栅格 + 手写 XPS 包（无 Qt6::Pdf 时报错） |
| 890–942 | `extractXpsToHtmlAndText` | 纯 C++ 从 `.fpage` 的 `Glyphs UnicodeString` 抽文本 |
| 944–947 | `isLegacyOffice` | 97-2003 / WPS 二进制扩展名族 |
| 949–964 | `mimeForImagePath` | 图片扩展名 → MIME（data URI 用） |
| 966–981 | `resolveZipRelativePath` | ZIP 内部相对路径解析（去 `#`/`?`/百分号解码/`cleanPath`） |
| 983–1012 | `writeMinimalRtfDoc` | 纯文本 → 最小 RTF（`\uN?` Unicode 转义） |
| 1014 | `stripRtfToPlainText` 前置声明 | 供 `extractLegacyOfficeText` 前向调用 |
| 1016–1134 | `extractLegacyOfficeText` | 97-2003 文本提取：伪装 RTF/HTML → antiword/catdoc/xls2csv/catppt → OLE2 UTF-16LE 扫描 |
| 1136–1145 | OFD 结构注释块 | 说明 `OFD.xml → DocRoot → Document.xml → Pages/Page_N/Content.xml` |
| 1146 | `enum class OfdReadResult` | `Ok/NotOfd/Encrypted/GlyphOnly/NoText/Corrupt` |
| 1148–1157 | `findOfdEntry` | 大小写不敏感查 ZIP 条目 |
| 1159–1172 | `resolveOfdPart` | OFD 部件相对路径解析 |
| 1174–1179 | `isOfdEncryptionMarker` | `encryptions.xml` / `decryptseed.dat` / `entriesmap.dat` 判定 |
| 1181–1185 | `struct OfdTextRun` | `{x, y, text}` |
| 1189–1206 | `ofdLineText` | 同一基线多 TextCode 合并成行（ASCII 词间补空格） |
| 1208–1231 | `ofdRunsToText` | 按 y/x 排序 → 行（±2.0 容差） |
| 1233–1283 | `parseOfdPageRuns` | 解析 Content.xml 的 `TextObject`/`TextCode`，处理绝对/相对坐标 |
| 1285–1368 | `extractOfdToHtmlAndText` | OFD 全文 → HTML + 纯文本，返回 `OfdReadResult` |
| 1370–1373 | `enum class PdfTextLayerState` | `HasText/NoText/Encrypted/Unknown` |
| 1375–1416 | `probePdfTextLayer` | PDF 文本层探测（Qt6::Pdf 前 3 页，pdftotext 复核） |
| 1418–1593 | `extractDocxToHtmlAndText` | DOCX → HTML/纯文本（标题/对齐/粗斜下划线删除线/颜色/字号/表格/内嵌图片 data URI） |
| 1595–1643 | `extractPptxToHtmlAndText` | PPTX 按 `slideN.xml` 顺序逐页抽 `<a:t>` |
| 1645–1698 | `xlsxSheetOrder` | `workbook.xml` + rels → 工作表名/路径（缺失时按 `sheetN.xml` 兜底） |
| 1700–1746 | `extractXlsxSheetRows` | 单工作表 → 行集（共享字符串、列号饱和、行数上限） |
| 1748–1768 | `readXlsxSharedStrings` | 读 `sharedStrings.xml` |
| 1770–1803 | `extractXlsxSheets` | 按工作簿顺序读全部工作表（总行数预算） |
| 1805–1820 | `extractXlsxToRows` | 只读首表（交互预览用） |
| 1822–1842 | `extractOdfToHtmlAndText` | ODF `content.xml` 的 `p`/`h` → HTML/纯文本 |
| 1844–1872 | `writeMinimalDocx` | 纯文本 → 最小 DOCX（`w:p`/`w:t`） |
| 1874–1929 | `writeTableDocx` | 行集 → DOCX 表格（首行加粗/底色/边框） |
| 1931–1987 | `writeTableRtfDoc` | 行集 → RTF 表格（`\trowd`/`\cellx`） |
| 1989–2035 | `writeMinimalXlsx` | 行集 → 最小 XLSX（inlineStr） |
| 2037–2085 | `stripLatexMathExpr` | 行内 LaTeX 数学 → 可读 Unicode |
| 2087–2227 | `stripMarkdownToPlainText` | Markdown → 纯文本（保护 fenced/inline code、剥离公式、`QTextDocument::setMarkdown`） |
| 2229–2386 | `extractEpubToHtmlAndText` | EPUB：container→OPF→spine→XHTML，合并 CSS、内联图片、清理 HTML |
| 2388–2503 | `stripRtfToPlainText` | RTF → 纯文本状态机（跳过 fonttbl/colortbl/pict、`\uN`、`\bin`、码页） |
| 2505–2541 | `stripLatexToPlainText` | LaTeX → 纯文本（去环境/命令/注释） |
| 2543–2588 | `stripMarkupToPlainText` | reST / Org / AsciiDoc → 纯文本 |
| 2590 | `} // namespace` | — |

### 1.3 类成员实现（2592–5842）

| 行号 | 方法 | 一句话职责 | 分组 |
|------|------|-----------|------|
| 2592–2609 | 构造函数 | 读 `doc/engine-priority`、建预览临时目录与单线程池、同步轻量探测 + `singleShot` 重量探测 | 生命周期 |
| 2611–2618 | `setEnginePriority` | 落盘优先级并 `emit enginePriorityChanged` | 生命周期 |
| 2620–2636 | `setManualEnginePath` | 5 类引擎手工路径落盘后重探测 | 生命周期 |
| 2638–2660 | 析构函数 | 置 `m_shuttingDown`、等预览池、删临时 PDF、收安装进程 | 生命周期 |
| 2662–2669 | `hasPdfRender` | `FFCHAN_HAS_QT_PDF` 或 `pdftoppm` 可用 | 探测 |
| 2671 | `detectEngines` | `detectEnginesInternal(true)` 包装 | 探测 |
| 2673–2676 | `pandocPathSnapshot` | 加锁取 pandoc 路径 | 探测 |
| 2678–2681 | `libreOfficePathSnapshot` | 加锁取 LibreOffice 路径 | 探测 |
| 2683–3041 | `detectEnginesInternal` | 全引擎探测：LibreOffice/Pandoc/pdftoppm（跨平台）、Office/WPS COM ProgID（Windows）、Wine 前缀扫描、Linux 原生 WPS + pywpsrpc；`heavyProbe` 门控；加锁提交快照后 `emit enginesChanged` | 探测 |
| 3043–3155 | `inspectInstallOptions` | 组装安装向导信息（平台/架构/引擎状态/包管理器/镜像 URL/磁盘估算） | 安装 |
| 3157–3162 | `clearInstallLog` | 清空安装日志并发信号 | 安装 |
| 3164–3168 | `copyToClipboard` | 写系统剪贴板 | 杂项 |
| 3170–3174 | `openUrl` | `QDesktopServices::openUrl` | 杂项 |
| 3176–3341 | `installEngine` | 包管理器安装（winget/pacman/apt/dnf/zypper/flatpak/pywpsrpc），`QProcess` 三路信号接线 | 安装 |
| 3343–3500 | `installBinaryEngine` | 便携 Pandoc 下载安装（Windows PowerShell stdin 脚本 / Linux sh 脚本） | 安装 |
| 3502–3513 | `allTargetFormats` | 全部目标格式表 | 格式表 |
| 3515–3521 | `supportedInputExtensions` | 全部输入扩展名表 | 格式表 |
| 3523–3526 | `isImageTarget` | png/jpg/jpeg/webp 判定 | 格式表 |
| 3528–3575 | `compatibleTargets` | 按输入族给出目标列表（含 OFD/PDF/XPS 特例） | 格式表 |
| 3577–3648 | `missingEngineFor` | 判断缺哪个引擎（`pdfrender` / `pandoc` / `office`） | 格式表 |
| 3650–3665 | `readTextPreview` | 文本类文件截断预览 | 预览 |
| 3667–3915 | `previewDocument` | 统一预览：PDF 渲图/`pdftotext`、OOXML/ODF/EPUB/OFD/XPS/97-2003、表格、Markdown/HTML/RTF/裸文本 | 预览 |
| 3917–4023 | `requestRichPreview` | 异步富预览：会话临时目录缓存 PDF + 单线程池 + `QPointer`/`m_previewReqId` 代际校验 + `queued` 回主线程发信号 | 预览 |
| 4025–4032 | `suggestOutputPath` | `<base>_out.<ext>` 建议输出名 | 格式表 |
| 4034–4180 | `tryRenderPdfToImages` | PDF 逐页渲图 / 长图拼接 / 多分页导出（含像素预算、分页命名规则） | PDF 后端 |
| 4182–4668 | `tryNativeConvert` | 内置引擎总调度：CSV/TSV、JSON/YAML、Markdown/HTML/TXT/RTF/TeX/reST/Org/AsciiDoc、XPS、OFD、OOXML/ODF/EPUB/97-2003、XLSX、PDF 文本 | 内置引擎 |
| 4670–4738 | `tryPandocConvert` | Pandoc 调用（`--extract-media`、`--resource-path`、60s 超时、暂存名还原） | 外部引擎 |
| 4740–4810 | `tryLibreOfficeConvert` | LibreOffice headless + 隔离 profile（`--infilter=writer_pdf_import`、60s 超时、产物复制） | 外部引擎 |
| 4812–4954 | `tryWindowsOfficeComConvert` | Windows Office/WPS COM（PowerShell `-EncodedCommand` UTF-16LE Base64，PDF 放宽 180s，CLIXML 归一化） | 外部引擎 |
| 4956–5260 | `tryWineOfficeConvert` | Linux Wine + cscript VBS（Public Documents 暂存、syswow64 重试、90s 超时） | 外部引擎 |
| 5262–5411 | `tryLinuxWpsConvert` | Linux 原生 WPS + pywpsrpc（内嵌 Python 脚本，60s 超时） | 外部引擎 |
| 5413–5842 | `convertDocument` | 顶层转换编排：入参校验、同文件拒绝、图片目标流水线、PDF 文本层探测、暂存/发布、格式对判定、引擎优先级分派、Pandoc→HTML→PDF、XPS 流水线、错误收敛 | 编排 |

`convertDocument` 内部子块（拆分时按此切分注释边界）：

| 行号 | 子块 |
|------|------|
| 5415–5429 | 结果初始化 + 输入/输出校验 |
| 5431–5444 | 引擎状态快照 + 同文件（canonical）拒绝 |
| 5446–5496 | 图片目标流水线（PDF 直渲 / 先转临时 PDF 再渲） |
| 5498–5516 | PDF 文本层预探测（加密 / 扫描件快速失败） |
| 5518–5539 | 暂存文件 + `StagingGuard` + `publish()` |
| 5541–5555 | `dataFormats` / `pandocFriendly` / `loFriendlyIn` 与格式对判定 |
| 5557–5673 | `traceLog` + 7 个引擎 lambda（`finalizeSuccess` / `runNative` / `runWinOffice` / `runLinuxWps` / `runWineOffice` / `runAllOffice` / `runPandoc` / `runLibre`) |
| 5675–5687 | OFD 专用快路径 |
| 5689–5777 | `enginePriority` 七路分派（native/libreoffice/pandoc/linux-wps/wine-office/office/auto） |
| 5779–5799 | Pandoc → HTML → 内置 PDF 兜底 |
| 5801–5803 | LibreOffice 兜底 |
| 5805–5829 | XPS 流水线（PDF→XPS / 其他→临时 PDF→XPS） |
| 5831–5841 | 错误收敛与最终文案 |

---

## 2. 两类可独立簇与耦合点

### 2.1 无状态工具函数簇（纯字符串 / XML / 路径 / 格式判断）

| 簇 | 符号（行号） | 纯度 | 备注 |
|----|--------------|------|------|
| XML 文本 | `xmlSafeText`(74) `xmlEscapeText`(86) `sanitizeHtmlFragment`(92) `localAttribute`(129) | 纯 | 仅 `QRegularExpression` 函数内 `static const` |
| 字符串清洗 | `stripLatexMathExpr`(2037) `stripMarkdownToPlainText`(2087) `stripRtfToPlainText`(2388) `stripLatexToPlainText`(2505) `stripMarkupToPlainText`(2543) | 纯 | 会构造临时 `QTextDocument`（需 GUI-less 也可用，已有行为） |
| 表格编解码 | `parseDelimited`(350) `serializeDelimited`(396) `rowsToHtmlTableFragment`(413) `rowsToHtmlTable`(427) `rowsToMarkdownTable`(435) | 纯 | — |
| 结构化数据 | `yamlToJson`(462) `jsonToYaml`(497) | 纯 | 依赖 yaml-cpp |
| 路径/命名 | `expandPageIndexToken`(151) `indexedPageStem`(174) `stagingPathForOutput`(189) `readFilePrefix`(202) `readFileSuffix`(209) `resolveZipRelativePath`(966) `mimeForImagePath`(949) | 纯 | `stagingPathForOutput` 内含 `static std::atomic` 计数器 |
| 魔数/校验 | `looksLikeZipArchive`(222) `looksLikePdfDocument`(228) `looksLikeRtfDocument`(235) `validateConvertedOutput`(243) `publishStagedOutput`(293) | 纯 IO | 唯一写盘：覆盖目标 |
| 格式判定 | `isWordOoxml`(654) `isPptOoxml`(656) `isExcelOoxml`(661) `isOdfWord`(665) `isOdfPpt`(667) `isOdfExcel`(669) `isLegacyOffice`(944) `isSpreadsheetExt`(340) | 纯 | 字符串比较，零依赖 |
| COM 格式号 | `wordComFormatId`(671) `excelComFormatId`(699) `pptComFormatId`(725) | 纯 | 纯查表 |
| 图像/PDF 渲染 | `renderTextDocToPdf`(521) `saveImageWithFormat`(530) `stitchPagesGrid`(561) `writePdfToXps`(794) | 半纯 | `saveImageWithFormat` 可拉起 FFmpeg 子进程 |
| 编码解码 | `decodeRtfByteRun`(309) | 纯 | `QStringDecoder` |

### 2.2 可独立后端簇

| 后端 | 符号（行号） | 依赖的成员状态 | 可独立成 TU |
|------|--------------|----------------|-------------|
| **原生 OOXML（Word）** | `extractDocxToHtmlAndText`(1418) `writeMinimalDocx`(1844) `writeTableDocx`(1874) | 无 | ✅ |
| **原生 OOXML（Sheet）** | `xmlColumnToIndexHelper`(617) `colLettersToZeroBased`(629) `colZeroBasedToLetters`(643) `xlsxSheetOrder`(1647) `extractXlsxSheetRows`(1700) `readXlsxSharedStrings`(1748) `extractXlsxSheets`(1772) `extractXlsxToRows`(1805) `writeMinimalXlsx`(1989) | 无 | ✅ |
| **原生 OOXML（Slides）** | `extractPptxToHtmlAndText`(1595) | 无 | ✅ |
| **原生 ODF** | `extractOdfToHtmlAndText`(1822) | 无 | ✅ |
| **原生 EPUB** | `extractEpubToHtmlAndText`(2229) `sanitizeHtmlFragment`(92) `resolveZipRelativePath`(966) `mimeForImagePath`(949) | 无 | ✅ |
| **97-2003 / WPS 二进制** | `extractLegacyOfficeText`(1016) `writeMinimalRtfDoc`(983) `writeTableRtfDoc`(1931) | 无 | ✅ |
| **XPS** | `tryXpsToPdf`(755) `writePdfToXps`(794) `extractXpsToHtmlAndText`(890) | 无（外部工具按需探测） | ✅ |
| **OFD** | 1146–1368 全簇（含 `OfdReadResult`） | 无 | ✅ |
| **PDF 文本层 / 分页渲图** | `PdfTextLayerState`(1373) `probePdfTextLayer`(1375) `tryRenderPdfToImages`(4034) `saveImageWithFormat`(530) `stitchPagesGrid`(561) `expandPageIndexToken`(151) `indexedPageStem`(174) | `m_pdftoppmPath`（加锁快照） | ✅ |
| **Office COM（Windows）** | `tryWindowsOfficeComConvert`(4812) + COM 格式号表 | `m_hasWordCom/m_hasExcelCom/m_hasPptCom`（加锁快照） | ✅ |
| **Wine Office（Linux）** | `tryWineOfficeConvert`(4956) + COM 格式号表 | `m_wineBin/m_winePrefix/m_wineOfficeName`（加锁）+ `m_hasWineWord/Excel/Ppt`（**未加锁直读**） | ✅ |
| **Linux WPS（pywpsrpc）** | `tryLinuxWpsConvert`(5262) + COM 格式号表 | `m_linuxWpsPython/m_linuxWpsPath/m_hasLinuxWpsPyRpc`（加锁） | ✅ |
| **LibreOffice** | `tryLibreOfficeConvert`(4740) | `m_libreOfficePath`（经 `libreOfficePathSnapshot()`） | ✅ |
| **Pandoc** | `tryPandocConvert`(4670) | `m_pandocPath`（经 `pandocPathSnapshot()`） | ✅ |
| **引擎探测** | `detectEnginesInternal`(2683) + `isExecutableFile`(138) | 写 17 个成员，持 `m_engineMutex` | ✅ |
| **引擎安装** | `inspectInstallOptions`(3043) `installEngine`(3176) `installBinaryEngine`(3343) `shellSingleQuote`(66) | 读成员（**部分未加锁**）+ 写 `m_installProc/m_installLog` | ✅ |

### 2.3 耦合点清单（拆分时必须同步处理）

**C1 共享私有成员（`DocumentService.h:155–182`）**
- 引擎路径：`m_libreOfficePath` `m_pandocPath` `m_pdftoppmPath` `m_officeComName` `m_wineBin` `m_winePrefix` `m_wineOfficeName` `m_linuxWpsPath` `m_linuxWpsPython`
- COM 能力位：`m_hasWordCom` `m_hasExcelCom` `m_hasPptCom` `m_hasWineWord` `m_hasWineExcel` `m_hasWinePpt` `m_hasLinuxWpsPyRpc`
- 运行时：`m_previewLoading` `m_shuttingDown` `m_previewReqId` `m_previewTempPdfs` `m_installProc` `m_installLog` `m_enginePriority` `m_engineMutex` `m_previewTempDir` `m_previewPool`

**C2 锁纪律（必须逐字保留，不能"顺手修"）**
- 加锁快照：`detectEnginesInternal` 3020–3037 提交；`tryRenderPdfToImages` 4040–4043；`tryWindowsOfficeComConvert` 4818–4823；`tryWineOfficeConvert` 4962–4967；`tryLinuxWpsConvert` 5267–5271。
- **未加锁直读（既有行为，迁移时保持原样）**：`inspectInstallOptions` 3059–3076、3089–3090；`tryWineOfficeConvert` 5038、5099、5140（读 `m_hasWineWord/Excel/Ppt`）；`missingEngineFor` 3615–3618。
- 结论：这些方法拆分后仍是同一个类的成员函数，锁语义天然不变；**若改成 free function 就必须显式传快照结构体，那是行为改动，禁止在本次重构中做**。

**C3 静态状态 / 懒初始化**
- `stagingPathForOutput` 190：`static std::atomic<quint64> sequence{0}`（进程级暂存序号）
- `tryWineOfficeConvert` 5015：`static std::atomic<quint64> wineSeq{0}`（Wine 暂存序号）
- 函数内 `static const`（线程安全魔法静态，迁移安全）：`sanitizeHtmlFragment` 94–113；`expandPageIndexToken` 152；`validateConvertedOutput` 254；`stripMarkdownToPlainText` 2081–2224；`stripRtfToPlainText` 2500；`stripLatexToPlainText` 2516/2521/2524/2532/2534/2538；`stripMarkupToPlainText` 2548–2585；`readTextPreview` 3651；`tryLinuxWpsConvert` 5303；`convertDocument` 5541–5553；`extractXpsToHtmlAndText` 906；`xlsxSheetOrder` 1688。
- 懒初始化：构造函数 2604 同步 `detectEnginesInternal(false)`，2605–2608 `QTimer::singleShot(0, ...)` 重量探测；`heavyProbe` 门控在 2941（Wine 注册表）与 2991（pywpsrpc 子进程）。

**C4 互调用（拆分后跨 TU 的调用边）**
```
convertDocument → stagingPathForOutput / publishStagedOutput / validateConvertedOutput
                → tryNativeConvert / tryPandocConvert / tryLibreOfficeConvert
                → tryWindowsOfficeComConvert / tryWineOfficeConvert / tryLinuxWpsConvert
                → tryRenderPdfToImages / renderTextDocToPdf / writePdfToXps / probePdfTextLayer
                → isImageTarget / isSpreadsheetExt / isWordOoxml… / isLegacyOffice（注意：convertDocument **不**调用 compatibleTargets，后者只服务 QML 与测试）
                → hasLibreOffice / hasPandoc / hasOfficeCom / hasLinuxWps / hasWineOffice
                → enginePriority / officeComName / wineOfficeName
tryNativeConvert → 8 个 extract*（docx/pptx/odf/epub/legacy/xps/ofd/xlsxSheets）
                + 5 个 write*（writeMinimalDocx / writeMinimalRtfDoc / writeTableDocx / writeTableRtfDoc / writeMinimalXlsx）
                + renderTextDocToPdf + tryXpsToPdf
                → tryLibreOfficeConvert（XPS 桥，4426）+ hasLibreOffice
previewDocument → readTextPreview + 8 个 extract*（docx/pptx/odf/epub/legacy/xps/ofd/xlsxToRows）
                + stripRtfToPlainText + parseDelimited + rowsToMarkdownTable + serializeDelimited
                + tryLibreOfficeConvert（3842）
requestRichPreview → hasPdfRender + hasAnyOfficeEngine + tryLibreOfficeConvert + convertDocument + previewDocument
tryXxxConvert → wordComFormatId / excelComFormatId / pptComFormatId + isXxx 判定 + 引擎路径快照
detectEnginesInternal → isExecutableFile + AppPaths::dataDirectory + getSetting
installEngine/installBinaryEngine → inspectInstallOptions + detectEngines + shellSingleQuote
```

**C5 与仓库其它模块的耦合**
- `app/Settings.h`：`getSetting` / `setSetting`（构造函数 2593、`setEnginePriority` 2616、`setManualEnginePath` 2623–2631、探测 2700/2739/2808/2819/2961、安装 3067–3092）。
- `core/AppPaths.h`：`AppPaths::dataDirectory()`（2684、3077、3088、3230、3358）。
- `core/ZipMini.h`：`readAllEntries` / `writeAllEntries`（892、1287、1420、1597、1775、1808、1824、1871、1928、2034、2231、881）。
- `core/ToolOutputCleanup.h`：`cleanEngineOutput`（4941，仅 Office COM）。
- `app/Settings` 与 yaml-cpp 均为 `ffchan_core` 全局依赖，拆分**不需要**改链接项。

---

## 3. 必须 100% 保留的公开 API 与实际使用符号

### 3.1 `DocumentService.h` 全量 API

**18 个 `Q_PROPERTY`（h:19–36）**
`libreOfficePath` `pandocPath` `hasLibreOffice` `hasPandoc` `hasPdfRender` `hasOfficeCom` `officeComName` `hasWineOffice` `wineOfficeName` `winePrefix` `hasLinuxWps` `hasLinuxWpsBinary` `linuxWpsPath` `hasAnyOfficeEngine` `previewLoading` `installing` `installLog` `enginePriority`（唯一可写属性，WRITE `setEnginePriority`）。

**18 个 `Q_INVOKABLE`（h:104–123；`Q_INVOKABLE` 关键字位于 104–122，`convertDocument` 声明延续到 123）**
`detectEngines` `setManualEnginePath` `inspectInstallOptions` `installEngine` `installBinaryEngine` `clearInstallLog` `copyToClipboard` `openUrl` `allTargetFormats` `supportedInputExtensions` `compatibleTargets` `missingEngineFor` `isImageTarget` `readTextPreview` `previewDocument` `requestRichPreview` `suggestOutputPath` `convertDocument`。

**7 个 signal（h:125–132）**
`enginesChanged` `enginePriorityChanged` `previewLoadingChanged` `richPreviewReady(QString, QVariantMap)` `installingChanged` `installLogChanged` `installFinished(bool, QString)`。

**10 个 private 方法（h:134–153）**
`detectEnginesInternal` `pandocPathSnapshot` `libreOfficePathSnapshot` `tryNativeConvert` `tryRenderPdfToImages` `tryPandocConvert` `tryLibreOfficeConvert` `tryWindowsOfficeComConvert` `tryWineOfficeConvert` `tryLinuxWpsConvert`。

**默认参数（调用点依赖，不可删）**：`readTextPreview(maxChars=6000)`、`previewDocument(pageIndex=0, maxChars=16000)`、`requestRichPreview(pageIndex=0)`、`convertDocument(opts={})`、`installEngine/installBinaryEngine(useChinaMirror=false)`。

### 3.2 `tests/unit/tst_document_service.cpp` 实际使用（grep 实测）

| 符号 | 次数 | 说明 |
|------|------|------|
| `convertDocument` | 92 | 主入口，含 2 参与 3 参（opts）两种调用 |
| `previewDocument` | 13 | 断言 `mode`/`imageUrl`/`tableRows`/`pageText` |
| `missingEngineFor` | 9 | — |
| `hasLibreOffice` | 9 | 属性 |
| `isImageTarget` | 8 | 大小写不敏感断言 |
| `hasPdfRender` | 7 | 属性；`pdf_renderUnavailable` 用 `#ifdef` 分支断言 |
| `hasPandoc` | 7 | 属性 |
| `suggestOutputPath` | 5 | — |
| `readTextPreview` | 5 | 截断文案 `... (已截断预览)` 被断言 |
| `libreOfficePath` | 4 | 属性，`hasLibreOffice() == !path.isEmpty()` |
| `hasAnyOfficeEngine` | 3 | 属性 |
| `compatibleTargets` | 3 | 矩阵断言 |
| `supportedInputExtensions` | 2 | 集合去重断言 |
| `setManualEnginePath` | 2 | — |
| `setEnginePriority` | 2 | 经 `EnginePriorityGuard`（tst:142–148） |
| `pandocPath` | 2 | 属性 |
| `detectEngines` | 2 | — |
| `allTargetFormats` | 2 | — |
| `inspectInstallOptions` | 1 | 断言 Office 字段存在 |
| `DocumentService::enginesChanged` | 1 | `QSignalSpy`（tst:334），**同值重探测必须 0 次发射** |

补充（同仓库其它测试）：
- `tests/unit/tst_round2_features.cpp:1750` — `DocumentService docService; convertDocument(txt→pdf)`、`convertDocument(pdf→txt)`，断言 PDF→TXT 不出现逐字符换行。
- `tests/unit/tst_task_queue.cpp:178/195/790-796` — 构造 + `convertDocument` 失败路径（`"输入文档不存在"`）。
- `tests/gui/tst_qml_smoke.cpp:179` — 仅成员持有并注册上下文属性，未直调符号。

### 3.3 QML 实际使用（grep 实测）

`qml/pages/DocumentsPage.qml`（任务指定页）：

| 符号 | 次数 | 行号 |
|------|------|------|
| `allTargetFormats` | 4 | 65、165、310、476 |
| `compatibleTargets` | 4 | 137、160、302、335 |
| `previewDocument` | 3 | 40、244（注释引用）+ 288（实际调用） |
| `isImageTarget` | 3 | 1399、1654、1657 |
| `copyToClipboard` | 3 | 777、873、1124 |
| `requestRichPreview` | 2 | 276、293 |
| `hasPdfRender` | 2 | 97（属性变化依赖块 92–97）、292 |
| `previewLoading` | 1 | 1133 |
| `missingEngineFor` | 1 | 99 |
| `hasLibreOffice` / `hasPandoc` / `hasOfficeCom` / `hasWineOffice` / `hasLinuxWps` | 各 1 | 92–97（属性变化触发重算） |

`qml/components/DocEngineWizardDialog.qml`（同样必须保留，`installing` 等仅在此使用）：
`installing`×14、`hasPandoc`×12、`hasLibreOffice`×11、`setManualEnginePath`×10、`hasLinuxWps`×10、`hasLinuxWpsBinary`×7、`hasWineOffice`×6、`hasOfficeCom`×6、`detectEngines`×6、`openUrl`×5、`installLog`×4、`inspectInstallOptions`×4、`hasPdfRender`×4、`copyToClipboard`×4、`installEngine`×3、`wineOfficeName`×2、`officeComName`×2、`installBinaryEngine`×2、`enginePriority`×2、`winePrefix`×1、`pandocPath`×1、`linuxWpsPath`×1、`libreOfficePath`×1、`clearInstallLog`×1。

> 结论：18 属性 / 18 方法 / 7 信号中，除 `hasAnyOfficeEngine`（测试）、`readTextPreview`（测试）、`suggestOutputPath`（测试）、`setEnginePriority`（测试）、`installBinaryEngine`/`clearInstallLog`（向导）外，其余全部被 QML 直接使用。**没有任何符号可以删。**

---

## 4. 目标目录与文件划分

### 4.1 目录

```
src/services/DocumentService.h                 # 公开头，原位不动（QML/moc/测试都依赖此路径）
src/services/document/DocumentInternals.h      # 新增：内部共享声明（唯一内部头）
src/services/document/DocumentServiceCore.cpp  # 由 DocumentService.cpp 改名演进而来
src/services/document/DocumentEngineProbe.cpp
src/services/document/DocumentEngineInstall.cpp
src/services/document/DocumentFormats.cpp
src/services/document/DocumentTextUtil.cpp
src/services/document/DocumentTableUtil.cpp
src/services/document/DocumentOoxml.cpp
src/services/document/DocumentOoxmlSheet.cpp
src/services/document/DocumentOdfEpub.cpp
src/services/document/DocumentRtfLegacy.cpp
src/services/document/DocumentXps.cpp
src/services/document/DocumentOfd.cpp
src/services/document/DocumentPdf.cpp
src/services/document/DocumentEnginesCli.cpp
src/services/document/DocumentEnginesOfficeCom.cpp
src/services/document/DocumentEnginesWineWps.cpp
src/services/document/DocumentPreview.cpp
src/services/document/DocumentNative.cpp
src/services/document/DocumentConvert.cpp
```

`src/CMakeLists.txt` 的 `FFCHAN_CORE_SOURCES`（当前 18–46 行）把 `services/DocumentService.cpp` 替换为上述 19 个 `.cpp`，并追加 `services/DocumentInternals.h`；`services/DocumentService.h` 保留。`tests/CMakeLists.txt` 用 glob 自动发现测试，无需改动。

### 4.2 文件职责 / 行数（源行号 → 目标文件）

| # | 目标文件 | 搬入内容（源行号） | 预计行数 |
|---|----------|--------------------|----------|
| 1 | `DocumentInternals.h` | 内部 API 声明（见 §4.4） | ~220 |
| 2 | `DocumentServiceCore.cpp` | 2592–2609、2611–2618、2620–2636、2638–2660、2662–2669、2671、2673–2681、3157–3162、3164–3168、3170–3174 | ~135 |
| 3 | `DocumentEngineProbe.cpp` | 2683–3041 + `isExecutableFile` 138–147 | ~400 |
| 4 | `DocumentEngineInstall.cpp` | 3043–3155、3176–3341、3343–3500 + `shellSingleQuote` 66–70 | ~470 |
| 5 | `DocumentFormats.cpp` | 3502–3513、3515–3521、3523–3526、3528–3575、3577–3648、4025–4032 + 格式判定 340–343/654/656–659/661–663/665/667/669/944–947 + COM 表 671–753 + 前置声明 55–56（`isSpreadsheetExt` 定义在格式判定之前，需保留） | ~285 |
| 6 | `DocumentTextUtil.cpp` | 74–84、86、129–136、309–338、521–528、2037–2085、2087–2227、2388–2503、2505–2541、2543–2588 | ~480 |
| 7 | `DocumentTableUtil.cpp` | 350–394、396–411、413–425、427–433、435–460、462–495、497–519 | ~190 |
| 8 | `DocumentOoxml.cpp` | 617–627、629–641、643–652、1418–1593、1595–1643、1844–1872、1874–1929 | ~380 |
| 9 | `DocumentOoxmlSheet.cpp` | 1647–1698、1700–1746、1748–1768、1772–1803、1805–1820、1989–2035 | ~250 |
| 10 | `DocumentOdfEpub.cpp` | 92–125、949–964、966–981、1822–1842、2229–2386 | ~270 |
| 11 | `DocumentRtfLegacy.cpp` | 983–1012、1014、1016–1134、1931–1987 | ~235 |
| 12 | `DocumentXps.cpp` | 755–792、794–888、890–942 | ~215 |
| 13 | `DocumentOfd.cpp` | 1136–1145、1146、1148–1157、1159–1172、1174–1179、1181–1185、1189–1206、1208–1231、1233–1283、1285–1368 | ~240 |
| 14 | `DocumentPdf.cpp` | 1370–1373、1375–1416、151–169、174–187、345–348、530–559、561–613、4034–4180 | ~345 |
| 15 | `DocumentEnginesCli.cpp` | 4670–4738（Pandoc）、4740–4810（LibreOffice） | ~180 |
| 16 | `DocumentEnginesOfficeCom.cpp` | 4812–4954（`#if Q_OS_WIN` 原样 + `#else` 存根） | ~190 |
| 17 | `DocumentEnginesWineWps.cpp` | 4956–5260（Wine）、5262–5411（Linux WPS） | ~485 |
| 18 | `DocumentPreview.cpp` | 3650–3665、3667–3915、3917–4023 | ~400 |
| 19 | `DocumentNative.cpp` | 4182–4668 | ~515 |
| 20 | `DocumentConvert.cpp` | 189–200、202–220、222–238、243–288、293–307、5413–5842 | ~560 |

> 合计约 6.4k 行（原 5844 行 + 每文件 ~25 行 include 块与边界空行）。**最逼近上限的是 `DocumentConvert.cpp`（~560）**；若希望留余量，可把 189–307 的"暂存/校验/发布"簇再独立为 `DocumentStaging.cpp`（~130 行）。该簇函数已被 `convertDocument` 跨 TU 调用，届时把 `stagingPathForOutput` / `validateConvertedOutput` / `publishStagedOutput` 一并加入 §4.3 B 类声明即可（当前它们被设计为留在 `DocumentConvert.cpp` 内，属 C 类）。
>
> 备选（更粗）：`DocumentEnginesCli.cpp` + `DocumentEnginesOfficeCom.cpp` + `DocumentEnginesWineWps.cpp` 三者不可合并（合计 855 行，超限）；`DocumentXps.cpp` 与 `DocumentOfd.cpp` 已是两个独立后端，不再拆分。

### 4.3 纯移动（move verbatim）vs 需要提升到内部头

**A 类 — 纯移动，零改写**
- 所有 §1.2 匿名 namespace 内的函数：整块搬移，函数体**一个字符不改**（包括注释、中文错误串、`static const` 正则）。
- 所有 §1.3 成员函数：整块搬移，签名与默认参数不动（默认参数只在头文件）。
- 唯一允许的机械改动：把 `namespace { ... }` 的包裹改成目标文件里的新包裹；补 `#include`。

**B 类 — 需要"提升声明"到 `document/DocumentInternals.h`（定义仍只有一份）**
判定规则：符号的定义所在 TU 之外**还有任何 TU 调用它**，就必须在内部头里声明（与调用次数无关）。下表"使用方"列即定义 TU 之外的外部使用者，均已按 §1.3 / §2.3 的调用边核对：

| 符号 | 行号 | 定义 TU | 外部使用 TU |
|------|------|---------|--------------|
| `xmlEscapeText` | 86 | TextUtil | Ooxml、OoxmlSheet |
| `localAttribute` | 129 | TextUtil | Ooxml、OoxmlSheet、OdfEpub、Ofd |
| `stripRtfToPlainText` | 2388 | TextUtil | RtfLegacy、Native、Preview |
| `stripMarkdownToPlainText` | 2087 | TextUtil | Native |
| `stripLatexToPlainText` | 2505 | TextUtil | Native |
| `stripMarkupToPlainText` | 2543 | TextUtil | Native |
| `renderTextDocToPdf` | 521 | TextUtil | Native、Convert |
| `parseDelimited` | 350 | TableUtil | Native、Preview |
| `serializeDelimited` | 396 | TableUtil | Native、Preview |
| `rowsToHtmlTableFragment` | 413 | TableUtil | Native |
| `rowsToHtmlTable` | 427 | TableUtil | Native |
| `rowsToMarkdownTable` | 435 | TableUtil | Native、Preview |
| `yamlToJson` / `jsonToYaml` | 462 / 497 | TableUtil | Native |
| `mimeForImagePath` | 949 | OdfEpub | Ooxml |
| `isWordOoxml` `isPptOoxml` `isExcelOoxml` `isOdfWord` `isOdfPpt` `isOdfExcel` | 654–669 | Formats | Preview、Native、EnginesOfficeCom、EnginesWineWps、Convert |
| `isLegacyOffice` | 944 | Formats | Preview、Native、EnginesOfficeCom、EnginesWineWps、Convert |
| `isSpreadsheetExt` | 340 | Formats | Convert |
| `wordComFormatId` / `excelComFormatId` / `pptComFormatId` | 671 / 699 / 725 | Formats | EnginesOfficeCom、EnginesWineWps |
| `extractDocxToHtmlAndText` | 1418 | Ooxml | Preview、Native |
| `extractPptxToHtmlAndText` | 1595 | Ooxml | Preview、Native |
| `extractXlsxSheets` | 1772 | OoxmlSheet | Native |
| `extractXlsxToRows` | 1805 | OoxmlSheet | Preview |
| `extractOdfToHtmlAndText` | 1822 | OdfEpub | Preview、Native |
| `extractEpubToHtmlAndText` | 2229 | OdfEpub | Preview、Native |
| `extractLegacyOfficeText` | 1016 | RtfLegacy | Preview、Native |
| `extractXpsToHtmlAndText` | 890 | Xps | Preview、Native |
| `extractOfdToHtmlAndText` + `enum class OfdReadResult` | 1285 / 1146 | Ofd | Preview、Native |
| `writeMinimalDocx` / `writeTableDocx` | 1844 / 1874 | Ooxml | Native |
| `writeMinimalRtfDoc` | 983 | RtfLegacy | Native |
| `writeTableRtfDoc` | 1931 | RtfLegacy | Native |
| `writeMinimalXlsx` | 1989 | OoxmlSheet | Native |
| `tryXpsToPdf` | 755 | Xps | Native、Preview |
| `writePdfToXps` | 794 | Xps | Convert |
| `probePdfTextLayer` + `enum class PdfTextLayerState` | 1375 / 1373 | Pdf | Convert |

> 说明：`writePdfToXps`、`probePdfTextLayer`、`stripMarkdown/Latex/Markup`、`writeMinimal*` 都只有**一个**外部使用者，但仍需提升；把它们塞进使用方 TU 会让 `DocumentNative.cpp`（515 行）或 `DocumentConvert.cpp`（560 行）越界。

**C 类 — 保持文件内私有（不提升，避免污染内部头）**
`kMaxTextInputBytes`（仅 Native 用，可留 Native 匿名 namespace）、`kMaxXlsxCollectedRows` / `kMaxXlsxColumns` / `kMaxXlsxDeclaredRows`（仅 OoxmlSheet）、`kMaxStitchPixels`（仅 Pdf）、`xmlSafeText`（仅 TextUtil，被同文件 `xmlEscapeText` 使用）/ `sanitizeHtmlFragment`（仅 OdfEpub）/ `decodeRtfByteRun`（仅 TextUtil，`stripRtfToPlainText` 同 TU）/ `isExecutableFile`（仅 Probe）/ `shellSingleQuote`（仅 Install）/ `resolvedFFmpegPath`（仅 Pdf）/ `expandPageIndexToken` / `indexedPageStem` / `saveImageWithFormat` / `stitchPagesGrid`（仅 Pdf 的 `tryRenderPdfToImages`）/ `xmlColumnToIndexHelper` / `colLettersToZeroBased` / `colZeroBasedToLetters`（仅 OoxmlSheet）/ `findOfdEntry` / `resolveOfdPart` / `isOfdEncryptionMarker` / `OfdTextRun` / `ofdLineText` / `ofdRunsToText` / `parseOfdPageRuns`（仅 Ofd）/ `resolveZipRelativePath`（仅 OdfEpub）/ `stagingPathForOutput` / `readFilePrefix` / `readFileSuffix` / `looksLike*` / `validateConvertedOutput` / `publishStagedOutput`（仅 Convert，同 TU）。

> 实现要点：`DocumentInternals.h` 里**只放声明**（`namespace FFChan { namespace document { ... } }`），定义在唯一的 `.cpp` 里。每个新 `.cpp` 在 `namespace FFChan {` 内加一行 `using namespace document;`，使原调用点（`xmlEscapeText(...)`、`OfdReadResult::Ok` 等）**无需改写**。`using namespace` 仅限 .cpp，不进头文件。
> 备选（更省事）：把这些声明直接放进 `namespace FFChan`。已验证这些名字在 `src/` 内没有同名符号（grep `parseDelimited|serializeDelimited|rowsToHtmlTable|rowsToMarkdownTable|xmlEscapeText|sanitizeHtmlFragment|localAttribute|mimeForImagePath` 在 DocumentService.cpp 之外 0 命中），但长期看 `FFChan::document` 更安全。

### 4.4 `DocumentInternals.h` 内容（约 220 行）

```cpp
#pragma once
#include <QByteArray>   // 仅声明所需的前置类型尽量用 fwd decl
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class QTextDocument;

namespace FFChan {
namespace document {

// --- 格式判定表（纯字符串）---
bool isWordOoxml(const QString &ext);
bool isPptOoxml(const QString &ext);
bool isExcelOoxml(const QString &ext);
bool isOdfWord(const QString &ext);
bool isOdfPpt(const QString &ext);
bool isOdfExcel(const QString &ext);
bool isLegacyOffice(const QString &ext);
bool isSpreadsheetExt(const QString &ext);
int  wordComFormatId(const QString &outExt);
int  excelComFormatId(const QString &outExt);
int  pptComFormatId(const QString &outExt);

// --- 文本/表格工具 ---
QString xmlEscapeText(const QString &text);
QString localAttribute(const QXmlStreamReader &xml, const char *localName); // 需 #include <QXmlStreamReader>
QString stripRtfToPlainText(const QString &rtf);
QString stripMarkdownToPlainText(const QString &md);
QString stripLatexToPlainText(const QString &tex);
QString stripMarkupToPlainText(const QString &text, const QString &ext);
bool    renderTextDocToPdf(const QTextDocument &doc, const QString &outputPath);
QList<QStringList> parseDelimited(const QString &text, QChar delim);
QString serializeDelimited(const QList<QStringList> &rows, QChar delim);
QString rowsToHtmlTableFragment(const QList<QStringList> &rows);
QString rowsToHtmlTable(const QList<QStringList> &rows);
QString rowsToMarkdownTable(const QList<QStringList> &rows);
QJsonValue yamlToJson(const YAML::Node &node);   // 需 #include <yaml-cpp/yaml.h>
YAML::Node jsonToYaml(const QJsonValue &val);
QString mimeForImagePath(const QString &path);

// --- 原生读取/写入后端 ---
bool extractDocxToHtmlAndText(const QString &docxPath, QString &htmlOut, QString &plainOut, bool includeImages = true);
bool extractPptxToHtmlAndText(const QString &pptxPath, QString &htmlOut, QString &plainOut);
bool extractXlsxSheets(const QString &xlsxPath, QList<QPair<QString, QList<QStringList>>> &sheetsOut);
bool extractXlsxToRows(const QString &xlsxPath, QList<QStringList> &rowsOut);
bool extractOdfToHtmlAndText(const QString &odfPath, QString &htmlOut, QString &plainOut);
bool extractEpubToHtmlAndText(const QString &epubPath, QString &htmlOut, QString &plainOut, bool includeImages = true);
bool extractLegacyOfficeText(const QString &filePath, const QString &ext, QString &htmlOut, QString &plainOut);
bool extractXpsToHtmlAndText(const QString &filePath, QString &htmlOut, QString &plainOut);

enum class OfdReadResult { Ok, NotOfd, Encrypted, GlyphOnly, NoText, Corrupt };
OfdReadResult extractOfdToHtmlAndText(const QString &ofdPath, QString &htmlOut, QString &plainOut);

enum class PdfTextLayerState { HasText, NoText, Encrypted, Unknown };
PdfTextLayerState probePdfTextLayer(const QString &filePath);
bool tryXpsToPdf(const QString &inPath, const QString &outPdfPath, QString &errorOut);
bool writePdfToXps(const QString &pdfPath, const QString &outXpsPath, QString &errorOut);

bool writeMinimalDocx(const QString &outPath, const QString &plainText);
bool writeTableDocx(const QString &outPath, const QList<QStringList> &rows);
bool writeMinimalRtfDoc(const QString &outPath, const QString &plainText);
bool writeTableRtfDoc(const QString &outPath, const QList<QStringList> &rows);
bool writeMinimalXlsx(const QString &outPath, const QList<QStringList> &rows);

} // namespace document
} // namespace FFChan
```

> `yamlToJson` / `jsonToYaml` 是唯一会把 yaml-cpp 类型带进声明的两行。若不想让内部头依赖 yaml-cpp：把 462–519 改放到 `DocumentNative.cpp` 内保持文件局部，并同时从 §4.1 #7 与 §4.3 B 表删掉这两行。**二选一，不要两处都放**（两处都放 = 重复定义）。

---

## 5. 风险点

### 5.1 静态/全局状态
- `stagingPathForOutput` 的 `static std::atomic<quint64> sequence{0}`（190）与 `tryWineOfficeConvert` 的 `static std::atomic<quint64> wineSeq{0}`（5015）：**只能存在一份定义**。若搬迁时误留旧副本，会编译期重复定义（安全失败）；若两处各留一份匿名 namespace 副本，则序号会从 1 重新开始（暂存名仍唯一，行为可接受，但违反"纯移动"）。→ 搬迁后 `grep -rc "static std::atomic<quint64> sequence" src/services/document/ | grep -v ':0'` 与 `grep -rc "static std::atomic<quint64> wineSeq" src/services/document/ | grep -v ':0'` 都必须恰好各命中 1 个文件。
- 函数内 `static const QRegularExpression/QStringList/QString`（§2.3 C3）迁移后首次初始化时机变化，但都是不可变对象，无线程语义差异。
- **不得新增**任何缓存（如"格式表用 static QHash 缓存"）——那会引入新的全局状态。

### 5.2 懒初始化与线程
- 构造函数 2592–2609 的顺序（临时目录 → 线程池 → 同步探测 → `singleShot`）必须保持；`m_shuttingDown` 在析构第一步置位（2639），`m_previewPool->waitForDone(120000)`（2644）必须在删临时文件之前。
- `convertDocument` 是 `const` 且会在 `TaskQueueManager` 的 worker 线程执行（`src/core/TaskQueueManager.cpp:1091-1102`），新 TU 中任何自由函数都必须无共享可写状态。
- `requestRichPreview` 的池任务（3970–4022）通过 `guard->` 访问成员；类被拆到别的 TU 后**仍是成员函数**，`QPointer`/`m_previewReqId`/`m_shuttingDown` 语义不变。若误把它改成自由函数，必须传 8 个状态参数 → 禁止。

### 5.3 QObject / moc
- `Q_OBJECT` 类在 `DocumentService.h`，只要该头仍在 `FFCHAN_CORE_SOURCES` 中，AUTOMOC 不受 .cpp 拆分影响；**不要**把类声明移进 `document/`。
- `installEngine`/`installBinaryEngine` 里的 `connect(m_installProc, ...)` lambda 捕获 `this`（3299、3309、3325、3450、3460、3476、3491）：必须留在成员函数内。
- `emit` 只在成员函数中出现（3040、3160、3295、3305、3317–3319、3332–3337、3390、3446–3488），拆分不得把这些改成 helper 回调。

### 5.4 `#include` 隐式依赖（最易踩的坑）
现在一个 TU 吃到全部头。拆分后每个新文件必须显式补齐：

| 目标文件 | 必须显式补的 include |
|----------|----------------------|
| `DocumentServiceCore.cpp` | `QCoreApplication` `QDir` `QFile` `QMutexLocker` `QThreadPool` `QTemporaryDir` `QTimer` `QClipboard` `QGuiApplication` `QDesktopServices` `QUrl` |
| `DocumentEngineProbe.cpp` | `QSettings`（Windows 注册表）`QSysInfo` `QStandardPaths` `QProcess` `QDir` `QFile` `QFileInfo` `AppPaths.h` `Settings.h` |
| `DocumentEngineInstall.cpp` | `QProcess` `QSysInfo` `QStandardPaths` `QDir` `QFileInfo` `Settings.h` `AppPaths.h` |
| `DocumentFormats.cpp` | `QFileInfo` `QStringList`（属性 getter 在头文件内联，无需额外 include） |
| `DocumentTextUtil.cpp` | `QStringConverter`（`QStringDecoder`）`QRegularExpression` `QTextDocument` `QPdfWriter` `QPageSize` `QPageLayout` `QFileInfo` |
| `DocumentTableUtil.cpp` | `QJsonArray/Document/Object` `yaml-cpp/yaml.h` |
| `DocumentOoxml.cpp` | `QXmlStreamReader` `QDir` `QMap` `QRegularExpression`（`QBuffer` 不需要） |
| `DocumentOoxmlSheet.cpp` | `QXmlStreamReader` `QRegularExpression` `QDir` |
| `DocumentOdfEpub.cpp` | `QXmlStreamReader` `QUrl` `QDir` `QTextDocument` `QRegularExpression` |
| `DocumentRtfLegacy.cpp` | `QProcess` `QStandardPaths` `QTextDocument` `QFile` `QRegularExpression` |
| `DocumentXps.cpp` | `QProcess` `QStandardPaths` `QBuffer` `QImage` `QPainter` `QMap` + `#ifdef FFCHAN_HAS_QT_PDF` `<QPdfDocument>` |
| `DocumentOfd.cpp` | `QXmlStreamReader` `QDir` `algorithm` `utility`（`std::as_const`） |
| `DocumentPdf.cpp` | `QImage` `QPainter` `QTemporaryFile` `QTemporaryDir` `QProcess` `QStandardPaths` `QFileInfo` + `#ifdef` `<QPdfDocument>` |
| `DocumentEnginesCli.cpp` | `QProcess` `QStandardPaths` `QTemporaryDir` `QFileInfo` `QDir` `QUrl`（Pandoc 的 `--extract-media` 与 LibreOffice 的 `-env:UserInstallation`） |
| `DocumentEnginesOfficeCom.cpp` | `QProcess` `QFileInfo` `QDir` `ToolOutputCleanup.h`（`cleanEngineOutput`）+ `#if !defined(Q_OS_WIN)` 时 `QStringList` 仍需要 |
| `DocumentEnginesWineWps.cpp` | `QProcess` `QProcessEnvironment` `QStandardPaths` `QTemporaryDir` `QDir` `QFile` `QFileInfo` `QCoreApplication` `QStringList` `atomic` |
| `DocumentPreview.cpp` | `QFile` `QTextStream` `QThreadPool` `QPointer` `QMetaObject` `QUrl` `QDir` `QPainter` `QImage` + `#ifdef` `<QPdfDocument>` `<QPdfSelection>` |
| `DocumentNative.cpp` | `QFile` `QTextDocument` `QJson*` `yaml-cpp/yaml.h` `QStandardPaths` `QProcess`（PDF 分支）`QTextStream` |
| `DocumentConvert.cpp` | `QFile` `QFileInfo` `QDir` `QTemporaryFile` `QMutexLocker` `QTextDocument`（Pandoc→HTML→PDF 分支） |

漏 include 的症状是"本平台能编、Windows 编不过"（`QSettings`、`QProcessEnvironment`）或"Qt6.8 能编、Qt6.9 编不过"（`QPdfSelection`）。每次拆完必须在**同一个平台**先跑 `cmake --build build -j4`，CI 覆盖另一平台。

### 5.5 Windows-only / 平台条件编译（原样随迁，禁止重排 `#if`）
| 行号 | 条件 | 归属文件 |
|------|------|----------|
| 46–49 | `FFCHAN_HAS_QT_PDF` includes | 4 个文件各自复制（Xps / Pdf / Preview / Native） |
| 142–146 | `Q_OS_WIN`：`isExecutableFile` 只判存在 | Probe |
| 2710–2735 | `Q_OS_WIN` / `Q_OS_MAC` LibreOffice 候选路径 | Probe |
| 2749–2767 | `Q_OS_WIN` Pandoc 候选路径 | Probe |
| 2775–2793 | `Q_OS_WIN` 注册表 ProgID（Word/Excel/PPT/KWPS/KET/KWPP） | Probe |
| 2806–3007 | `Q_OS_LINUX` Wine 前缀扫描 + Linux WPS + pywpsrpc | Probe |
| 3049–3055 / 3099–3103 / 3113–3148 | 平台字段、`canBinaryInstallPandoc`、包管理器探测 | Install |
| 3189–3287 | `Q_OS_WIN` winget / `Q_OS_LINUX` pacman/apt/dnf/zypper/flatpak/pywpsrpc | Install |
| 3364–3443 | `Q_OS_WIN` PowerShell 脚本 / `Q_OS_LINUX` sh 脚本 / `#else` 报错 | Install |
| 4814–4953 | `Q_OS_WIN` COM 实现 + `#else Q_UNUSED` 存根 | EnginesOfficeCom |
| 4958–5259 | `Q_OS_LINUX` Wine 实现 + `#else` 存根 | EnginesWineWps |
| 5264–5410 | `Q_OS_LINUX` Linux WPS + `#else` 存根 | EnginesWineWps |
| 795–887 | `FFCHAN_HAS_QT_PDF`（`writePdfToXps` 全文）+ `#else` 报错 | Xps |
| 1377–1398 | `FFCHAN_HAS_QT_PDF`（Qt6::Pdf 探测段） | Pdf |
| 2663–2668 | `FFCHAN_HAS_QT_PDF`（`hasPdfRender`） | Core |
| 3687–3719 | `FFCHAN_HAS_QT_PDF`（PDF 预览渲图段） | Preview |
| 4046–4079 | `FFCHAN_HAS_QT_PDF`（PDF 逐页渲图段） | Pdf |
| 4600–4665 | `FFCHAN_HAS_QT_PDF`（PDF 文本抽取段） | Native |

注意：`tryWindowsOfficeComConvert` 在非 Windows 上必须仍然**存在定义**（返回 false），否则 Linux 链接失败；同理 Wine/LinuxWPS 在 Windows 上。这三个的 `#else` 存根是链接契约，不可删。

### 5.6 CMake / 构建
- `src/CMakeLists.txt:23-24` 现在是 `services/DocumentService.cpp|.h` 两行；需替换为 19 个 `.cpp` + 保留 `.h` + 新增 `.h`。**不要**改用 `file(GLOB)`（项目风格是显式列表，且 lint 依赖 compile_commands 稳定）。
- `ffchan_core` 的 `target_include_directories` 已是 `src/`（72–75），`#include "services/document/..."` 直接可用。
- 新文件自动进入 lint（`tools/lint/run_lint.py` 基于 `compile_commands.json`，377 行按 `.cpp/.cc/.cxx` 过滤），无需登记。
- 若某步忘记删旧文件而同时加入新文件 → 重复符号；`cmake --build` 会立刻报 `multiple definition`。

### 5.7 ODR / 符号冲突
- 已 grep 验证：`parseDelimited`、`serializeDelimited`、`rowsToHtmlTable*`、`rowsToMarkdownTable`、`xmlEscapeText`、`sanitizeHtmlFragment`、`localAttribute`、`mimeForImagePath` 在 `src/` 内除 DocumentService.cpp 外**零命中**，提升到 `FFChan::document` 无冲突。
- 风险来源是"同名提升但两个 TU 各写一份定义"。规则：内部头只放声明；每个符号全仓库**唯一的定义处**由 §4.3 表格指定。
- 匿名 namespace 里的 `struct OfdTextRun` 不进头（仅 Ofd 用）→ 无 ODR 风险。
- `enum class OfdReadResult` / `PdfTextLayerState` 进头后是外部链接类型，成员函数里的 `switch (extractOfd...)` 与 `OfdReadResult::Encrypted` 写法不变（靠 `using namespace document`）。

### 5.8 行为级风险（容易被"顺手优化"破坏）
- **不要**给 `inspectInstallOptions`/`missingEngineFor`/Wine 的 `m_hasWine*` 直读加锁 —— 属既有行为，改动会改变竞态表现，须独立 PR。
- **不要**把 `tryNativeConvert` 内部的 `readAllText`（64 MB 上限文案 `源文件过大（上限 64 MB）`）与 `writeAllText`（写失败即删目标的语义 4206–4211）合并/改写。
- **不要**改 PDF→图片的分页命名默认值 `%1_p%2`（4121）与 `pageIndexRegex` 非法时的回退（4117–4122）；`tst_document_service::pdfPageIndexNamingOptions` 的 7 个子用例逐条断言了它们。
- **不要**改 `convertDocument` 的引擎顺序（尤其 `auto` 分支 5752–5776 的 `preferNativeFirst` 组合），这些顺序有回归测试（`native_csv`、`xlsx_multiSheetPreserved`、`docx_prefixedAttributes`、`pandocLandsMedia`、`libreOfficeUsesIsolatedProfile`）。
- `hasLibreOffice()` 在头里实现（h:50–53），被 QML 高频读取：若为"性能"改成缓存的 bool，会出现探测不一致 → 禁止。
- 错误文案是测试断言的一部分（`输入文档不存在`、`转换引擎未生成输出文件`、`该 PDF 没有文本层`…）：搬迁必须逐字保留。

### 5.9 编译告警（`-Wall -Wextra -Wpedantic`）
- 拆完后若有函数变成某 TU 内"定义但未使用"（例如把 `saveImageWithFormat` 留在 `DocumentTableUtil.cpp`），会触发 `-Wunused-function`。规则：C 类私有符号必须与其唯一调用者同 TU。
- `Q_UNUSED` 只在 `#else` 平台存根里使用，不要为了消除告警新增 `(void)x;`。

---

## 6. 拆分顺序（每步可独立编译，一步一 commit）

原则：**先叶子后枝干**。叶子（无下游依赖）先搬，编排器（`convertDocument`/`tryNativeConvert`）最后搬；每一步只做"搬 + include + CMake"，不夹带任何逻辑修改。所有命令遵守仓库并发上限 `-j4`。

| 步 | 动作 | 新增文件 | commit message |
|----|------|----------|----------------|
| **S0** | `git mv src/services/DocumentService.cpp src/services/document/DocumentServiceCore.cpp`，只改 `src/CMakeLists.txt` 路径，内容 0 改动 | —（改名） | `refactor(docs): move DocumentService impl into services/document/ (no code change)` |
| **S1** | 建 `DocumentInternals.h`（**只放声明**，定义仍留在各实现 TU），搬文本工具簇（§4.2 #6），提升 `xmlEscapeText`/`localAttribute`/`strip*`/`renderTextDocToPdf` | DocumentTextUtil.cpp + Internals.h | `refactor(docs): extract stateless text helpers (DocumentTextUtil)` |
| **S2** | 搬表格/YAML 簇（#7），提升 `parseDelimited`/`serializeDelimited`/`rowsTo*` | DocumentTableUtil.cpp | `refactor(docs): extract table & structured-data helpers` |
| **S3** | 搬格式判定 + COM 表 + 格式表方法（#5，全部是 `DocumentService::` 成员） | DocumentFormats.cpp | `refactor(docs): extract format tables and target matrix` |
| **S4** | 搬 OOXML Word/Slides + DOCX 写入（#8），提升 `writeMinimalDocx`/`writeTableDocx` | DocumentOoxml.cpp | `refactor(docs): extract native OOXML word/slides backend` |
| **S5** | 搬 XLSX（#9） | DocumentOoxmlSheet.cpp | `refactor(docs): extract native XLSX backend` |
| **S6** | 搬 ODF + EPUB + zip/mime（#10） | DocumentOdfEpub.cpp | `refactor(docs): extract native ODF/EPUB backends` |
| **S7** | 搬 RTF 写入 + 97-2003 OLE（#11） | DocumentRtfLegacy.cpp | `refactor(docs): extract RTF writer and legacy OLE text reader` |
| **S8** | 搬 XPS 三件套（#12），提升 `tryXpsToPdf`/`writePdfToXps` | DocumentXps.cpp | `refactor(docs): extract XPS backend` |
| **S9** | 搬 OFD 全簇（#13），提升 `OfdReadResult` + `extractOfdToHtmlAndText` | DocumentOfd.cpp | `refactor(docs): extract native OFD backend` |
| **S10** | 搬 PDF 文本层探测 + 分页渲图 + 图片落盘/拼接/命名（#14），提升 `probePdfTextLayer`/`PdfTextLayerState` | DocumentPdf.cpp | `refactor(docs): extract PDF text-layer probe and page renderer` |
| **S11** | 搬 Pandoc + LibreOffice（#15） | DocumentEnginesCli.cpp | `refactor(docs): extract pandoc and LibreOffice engines` |
| **S12** | 搬 Windows Office COM（#16，`#if Q_OS_WIN` 原样） | DocumentEnginesOfficeCom.cpp | `refactor(docs): extract Windows Office COM engine` |
| **S13** | 搬 Wine + Linux WPS（#17，`#if Q_OS_LINUX` 原样） | DocumentEnginesWineWps.cpp | `refactor(docs): extract Wine and Linux WPS engines` |
| **S14** | 搬预览三件套（#18） | DocumentPreview.cpp | `refactor(docs): extract preview pipeline` |
| **S15** | 搬 `tryNativeConvert`（#19，纯移动，不留逻辑改写） | DocumentNative.cpp | `refactor(docs): extract native conversion dispatcher` |
| **S16** | 搬 `convertDocument` + 暂存/校验/发布簇（#20） | DocumentConvert.cpp | `refactor(docs): extract conversion orchestrator` |
| **S17** | 搬 `detectEnginesInternal` + `isExecutableFile`（#3） | DocumentEngineProbe.cpp | `refactor(docs): extract engine detection` |
| **S18** | 搬安装三件套 + `shellSingleQuote`（#4） | DocumentEngineInstall.cpp | `refactor(docs): extract engine installer` |
| **S19** | 收尾：`DocumentServiceCore.cpp` 只剩生命周期 + 访问器；删空行/校验无残留匿名函数；全量 `make test` + `make lint` | — | `refactor(docs): finalize DocumentService core translation unit` |

为什么 S15/S16 在引擎之后：它们调用全部引擎与全部读写后端，先搬引擎可以让"调用方缺失"的错误集中在最后两步，避免中途反复改 include 顺序。
为什么 S17/S18 最后：它们体量大、平台条件编译多、且只被 QML 触摸（无转换回归覆盖），放最后可用最小的爆炸半径验证。

**每步验收（缺一不可）**
1. `cmake --build build -j4` 通过（= 该平台语法/链接/重复定义检查）。
2. `tools/test/build_tests.sh tst_document_service && tools/test/run_test.sh tst_document_service` 全绿。
3. `git diff --stat` 中，纯移动块的 `+N/-N` 必须对称；对每个搬移块做逐字节比对（下面以 `stripMarkupToPlainText` 为例）：
   ```bash
   git show HEAD:src/services/DocumentService.cpp > /tmp/doc_old.cpp
   sed -n '2543,2588p' /tmp/doc_old.cpp > /tmp/a.cpp     # 旧块（含函数体，不含 namespace 包裹）
   sed -n '<新文件中的对应行区间>p' src/services/document/DocumentTextUtil.cpp > /tmp/b.cpp
   diff -u /tmp/a.cpp /tmp/b.cpp    # 必须为空
   ```
4. 成员函数数量守恒（实测基线：30 + 2 = 32）：
   ```bash
   grep -hE '^(void|bool|QString|QStringList|QVariantMap) DocumentService::[A-Za-z]+' \
        src/services/document/*.cpp | wc -l        # 期望 30
   grep -hE '^DocumentService::' src/services/document/*.cpp | wc -l   # 期望 2（ctor/dtor）
   ```
5. 迁移进度哨兵：`wc -l src/services/document/DocumentServiceCore.cpp` 必须**单调递减**（S0 时 5844 行，S19 时约 135 行）。

**最终验收（S19 之后）**
```bash
make test                                                   # 22/22（含 tst_document_service / tst_round2_features / tst_task_queue / tst_qml_smoke）
make lint                                                   # 7/7（qmllint / i18n / qrc / shell / C++ / clang-tidy）
QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"   # 期望 EXIT=124 且无 QML 警告
git diff --stat src/services/DocumentService.h              # 必须为空
```

---

## 7. 明确不做的事（防止范围蔓延）

1. 不改任何引擎顺序、超时值、重试策略、错误文案。
2. 不新增缓存、不重构 `m_engineMutex` 的锁粒度、不修 `inspectInstallOptions` 的无锁读。
3. 不把 `tryNativeConvert` 的 9 个分支拆成 9 个函数（那是第二期，需独立回归；本期只整块搬移）。
4. 不改 `DocumentService.h`（除万不得已的 include 清理，且需另开 commit 说明）。
5. 不动 `tests/`、`qml/`、`translations/`。
6. 不引入 PIMPL、不抽 `DocumentEngine` 虚基类——本期只做物理拆分，为后续抽象铺路。

---

## 8. 附：拆分前后对照速查

| 关注点 | 现在 | 拆分后 |
|--------|------|--------|
| 单 TU 行数 | 5844 | 最大 ~560（DocumentConvert.cpp） |
| 匿名 namespace 行数 | 2538 | 各 TU 内 0–250 |
| 需要跨 TU 的内部符号 | 0（全匿名） | 43 个函数声明 + 2 个内部枚举（§4.3 B 类） |
| 公开 API 变化 | — | **0** |
| QML 可见变化 | — | **0** |
| 测试可见变化 | — | **0** |
| CMake 改动 | `services/DocumentService.cpp/.h` | 19 `.cpp` + 2 `.h` |
| 新增 include 路径 | — | `services/document/`（复用现有 `src/` include root） |
