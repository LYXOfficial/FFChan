# 办公文档与容器（document + ZipMini）

范围：`src/services/document/`（含 `ofd/`）、`qml/pages/documents/`、`src/core/ZipMini.h`。

## 办公文档转换

- **PDF 页面渲染（qtpdf / poppler）**：`hasPdfRender()` 在 `FFCHAN_HAS_QT_PDF`（构建时链接 Qt6::Pdf）下恒为 true，此时导图与预览都不需要外部程序；只有未内置 Qt PDF 的构建（Arch 包、自建）才需要 `pdftoppm`（`-decoders` 不需要，注意它属于 poppler）。安装向导新增「PDF 页面渲染（poppler / pdftoppm）」卡片：内置 Qt PDF 时显示「内置 · 无需安装」并隐藏安装按钮；未内置时给 `installEngine("pdftoppm")`（pacman `poppler` / apt·dnf `poppler-utils` / zypper `poppler-tools`，经 pkexec）、复制命令和 poppler 官网。
- **引擎状态与 Wine 校验**：`engine-priority`/auto 只使用“真的能用”的引擎。Wine Office 的判定不再只看 ProgID 是否存在：`inspectWinePrefix()` 会检查 `Software\Classes\<ProgID>\CLSID`（含 Wow6432Node）段里有没有 `@="{...}"` 值——Office 修复/覆盖安装后常见的“键在但 CLSID 空”会让 `CreateObject` 返回 424，现在这种前缀会被标记为 installed-but-unregistered（`wineOfficeInstalled=true`、`wineOfficeComRegistered=false`、`hasWineOffice()=false`），既不浪费一次 `wine cscript`，设置页也会灰显「Wine … · COM 未注册」。设置页引擎状态**常显所有引擎**，未安装/未注册/缺 pywpsrpc 都是灰色 chip，不需要点进安装向导才能发现。
- 引擎顺序（auto）：Windows Office/WPS COM → Pandoc（富文本对）→ 原生解析 → LibreOffice；`enginePriority` 由设置决定，新增引擎必须同时接入 `missingEngineFor()` 与 `runXxx()` 回退链。
- **PDF 文本层探测**：PDF→TXT/MD/HTML/DOCX/DOC/RTF 前先跑 `probePdfTextLayer()`（Qt6::Pdf 前 3 页，必要时 pdftotext 复核）。无文本层（扫描件/纯图片）或加密 PDF 直接返回可操作提示（导出图片后 OCR / 先解除密码），不要交给 Word COM 空转到 60–180 秒。Office COM 对 PDF 的超时放宽到 180 秒，其他格式仍为 60 秒。
- **OFD（GB/T 33190）原生解析 + 渲染**：`extractOfdToHtmlAndText()` 经 `ZipMini` 解析 `OFD.xml → DocRoot → Document.xml → Pages/Page_N/Content.xml`，提取 `TextCode` 文本并按基线合并成行；`services/document/ofd/`（`OfdPackage*` / `OfdTextExtractor` / `OfdRenderer` / `OfdExport` / `OfdWriter`）已能**原生渲染页面**并导出 PDF/PNG/JPG/WebP/XPS 等目标，**不再需要外部 OFD 阅读器**——旧结论「版式渲染必须用 WPS」已过期，不要再加这类提示。加密包（`encryptions.xml`/`decryptseed.dat`/`entriesmap.dat`）和不含 Unicode 的纯字形 OFD 仍分别报错。OFD 输入必须在 Office/WPS/LibreOffice 之前走原生分支（COM 打不开 OFD，只会超时并吐 CLIXML）。
- **大小判定分三个量，别混用**：`documentBodyBytes()`＝zip 主部件解压后大小（docx 的 `word/document.xml`、PPT 幻灯片、Excel 工作表、ODF `content.xml`，只读 zip 目录不解压；`.doc/.ppt/.xls` 这类 OLE 二进制返回 0）；`documentPayloadBytes()`＝前者，读不到时退回文件大小（老格式/EPUB 整个文件就是解析量）；文件大小＝压缩包（含图片与 WPS 虚胖）。
- **超大正文不精简引擎链**：文档再大，`convertDocument()` 也按 `enginePriority`/auto 的完整链路尝试（Windows Office/WPS COM → Pandoc → 原生 → LibreOffice → Pandoc+HTML 兜底）——哪个引擎能正常处理这份异常文档无法预测（WPS 可能比 LibreOffice 快），而且每个引擎已有按大小缩放的超时，静默跳过只会减少机会。唯一必须的特殊处理是**原生解析器快速失败并报准原因**：正文超预算时报「文档内容过大（解压后约 N MB，内置解析上限 128 MB），请使用 LibreOffice 或 Office/WPS 引擎」，不要报「文件可能已损坏/加密」。原生解析上限＝`kMaxTextInputBytes`（128 MB），txt/csv/md/html 等纯文本输入走同一个常量。
- **提示与预览跳过只看「解析量」**（`isLargeInput()` / `isPreviewTooLarge()`）：zip 格式用正文——提示＝正文 ≥16 MiB，默认跳过版式预览＝正文 ≥64 MiB；老格式 `.doc/.ppt/.xls`（OLE 容器，正文与媒体混在一个 blob 里，拆不开）只有文件 ≥128 MiB 才算大。**图片/视频和 WPS 虚胖绝不能被判成超大**：100 MB 的 PPTX/PPT 可能全是图片，转换几秒就完，必须照常自动预览（用户仍可点「仍要预览」）。提示出现在文档页底栏与队列行（`docs.largeFileHint`，队列侧由 `Job::stats` 带出）。已缓存过 PDF 的文件仍走秒开路径。
- **引擎子进程必须整棵树清理**：LibreOffice 的 `oosplash` 会 **fork** `soffice.bin`，WPS 自动化服务器会被 pywpsrpc 双 fork——只 `QProcess::kill()` 直接子进程会留下 100 % CPU 的孤儿，越积越多会把整机拖死。所有引擎子进程都由 `DocumentService::engineEnvironment()` 打上 `FFCHAN_ENGINE_TOKEN`（每次运行唯一），超时/取消时走 `killEngineTree()`：按 token 扫 `/proc/*/environ` 全杀（Windows 用 `taskkill /T`）。超时时间（`engineTimeoutMs()`）：设置页「转换超时」可固定为 0–3600 秒（30 秒步进，写入 `doc/conversion-timeout`），非 0 时直接覆盖自动值；自动模式下面 ≤32 MiB 仍是 60 秒，之后每 MiB 加 2 秒；**媒体只加很轻的一项**——非正文部分（图片/视频）超过 64 MiB 后每 MiB 加 0.5 秒；上限 10 分钟。老格式没有正文可读，按文件大小算正文。**不要按压缩包大小估**：26 MB 的 docx 可以带 304 MB 的 `document.xml`（1166 页），LibreOffice 需要分钟级时间，60 秒会把它掐断，然后回退到 WPS/Wine 再各烧一个超时。
- **遗留表格（.xls/.xlt/.et/.ett/.xlsb）**：没有原生 BIFF 读取器，`tryNativeConvert()` 必须先转 CSV（`xls2csv`，否则 LibreOffice → CSV）再递归进 CSV 管线（`.xls → .csv → txt/csv/md/html/pdf/...`），**禁止**交给 Word 式 OLE 文本抽取器——它会把 property-set/样式流当正文吐出来（UTF-16 当单字节读成「愁爀椀愀…」这类乱码）。`isLegacyOffice(inExt) && !isSpreadsheetExt(inExt)` 就是为了不再让表格进那条分支；两种工具都没有时给可操作提示（装 catdoc/LibreOffice 或先另存 xlsx）。
- **外部引擎错误归一化**：PowerShell/Office COM 的 stderr 是 CLIXML，统一经 `src/core/ToolOutputCleanup.h` 的 `cleanEngineOutput()` 提取 `<S S="Error">` 文本（解码 `_xHHHH_` 转义）后再写入任务日志；不要把 `<Objs …>` XML 原样展示给用户。
- 新增输入格式时手动验证：用最小 OFD/PDF 各转一次目标格式，确认能打开。

## ZIP / OOXML 容器解析（ZipMini + miniz）

- `src/core/ZipMini.h` 只保留业务逻辑与 IO：读取 = `QFile` 读字节 → `mz_zip_reader_init_mem` → 预算校验 → `mz_zip_reader_extract_to_heap`（miniz 负责中央目录/本地头校验、zip64、CRC32、UTF-8 名）→ `mz_zip_end`；写入 = `mz_zip_writer_init_heap` + `mz_zip_writer_add_mem` + `mz_zip_writer_finalize_heap_archive` → `QSaveFile` 原子提交。
- 硬性预算：条目 ≤10000、归档 ≤1 GiB、单条目解压 ≤128 MiB、总解压 ≤512 MiB、deflate 压缩比 ≤1000:1（+64 KiB 余量）；任何越界一律 fail closed。
- **不要**恢复自研 inflate/deflate、直接 zlib 调用，或改用 miniz 的 `*_file` API：源文件编译时带 `MINIZ_NO_STDIO`，Windows 非 ASCII 路径必须走 `QFile` + 内存 API。
- 升级 miniz 时整组替换 `third_party/miniz`，更新其 `README.md` 的版本记录并跑 `tst_zipmini`（畸形中央目录/坏 CRC/压缩比炸弹/非 ASCII 名往返）。
