# 文档与图片处理链路代码审阅（DocumentService / ZipMini / ImageService）

> **Round-4（2026-12-03）**：本清单的条目已在本轮修复（P0/P1 全部，P2/P3 约 90%），逐条状态见 [`FIX_ROUND4.md`](../FIX_ROUND4.md)；原文保留作为问题描述与证据。


- 审阅对象：`src/services/DocumentService.h/.cpp`（4162 行）、`src/core/ZipMini.h`（170 行）、`src/services/ImageService.h/.cpp`（1505 行）
- 方式：只读静态审阅 + 逐行核对；未修改任何源码、未执行构建/测试/git 操作。行号基于工作区当前未提交状态（`DocumentService.cpp` 含新增 2710 行）。
- 严重度：P0=崩溃/内存破坏/数据丢失/安全；P1=功能错误或常见路径失败；P2=边界/性能/资源；P3=轻微。
- 统计：**P0 × 1，P1 × 8，P2 × 13，P3 × 8，合计 30 条**。
- 说明：Windows/Wine/WPS 分支为纯静态分析（本机无法执行）；文中“触发条件”均给出可构造的输入或可复现的操作路径。

---

## P0

> **Round-3 复核（2026-12-03 18:40，只读）**：D1 **仍存在并已实机复现**（伪造 `uncompressed size=0xFFFFFFFF` 的 docx → SIGSEGV in libz，`journalctl` 有记录；独立 ASAN 探针同样崩溃）。
> D1–D30 逐条状态：**实机复现 4 条**（D1/D10/D11/D14；D3/D12 部分复现），其余按源码逐行确认代码前提未变（未修复）。
> 新增文档链路问题 9 条（DOC3-01…09）与多引擎问题 17 条（DOCE3-01…17），见 [`.agents/round3/docs.md`](../round3/docs.md)、[`.agents/round3/docs-engines.md`](../round3/docs-engines.md)。
> **ZipMini 是否换用成熟 ZIP 库（libzip/minizip-ng/miniz）的选型评估已写入 [`.agents/round3/HANDOFF.md`](../round3/HANDOFF.md) 的 P0 附录（用户提出，本轮只记录、未改代码）。**

### ❌ [Round-3 已实机复现] D1 [P0] ZipMini inflate 目标缓冲区无边界校验，可堆越界写/崩溃
- **位置**：`src/core/ZipMini.h:78-90`（关键：78、82-83、87-89）
- **代码**：`QByteArray out(static_cast<int>(uncompSize), Qt::Uninitialized);` → `zs.next_out = out.data(); zs.avail_out = uncompSize;` → `inflate(&zs, Z_FINISH)`。
- **触发条件**：打开/预览/转换一个构造过的 OOXML/ODF/EPUB/XPS ZIP，其中央目录声明的 `uncompressed size` ≥ 0x80000000（如 `0xFFFFFFFF`）。`static_cast<int>` 变负 → `QByteArray` 为空（容量 0），但 `zs.avail_out` 仍是数十亿字节；zlib 会把解压数据直接写入容量为 0 的缓冲区。也可声明 `0x7FFFFFFF` 让 2 GB 分配失败得到空 `QByteArray`，同样越界。
- **根因**：声明的解压尺寸既未做上限校验，也未与实际分配尺寸、`inflate` 实际产出交叉验证；`inflate` 返回值只判断 `Z_STREAM_END || Z_OK`，不校验 `total_out == uncompSize`。
- **影响**：内存破坏 → 崩溃；且解析发生在 `previewDocument` 的 GUI 线程（`DocumentsPage.qml:232`），一次选中恶意文件即触发。
- **修复建议**：对 `uncompSize` 设硬上限（如单条目 ≤ 64 MB、总量 ≤ 256 MB）；用 `QByteArray out; out.resize(min(uncompSize, cap));` 并以 `avail_out = out.size()`；仅当 `inflate()==Z_STREAM_END` 且 `total_out` 在合理范围时插入；补 CRC32 校验（见 D12 附注），并为 ZIP 解析增加 fuzz/畸形输入单测。

---

## P1

### D2 [P1] ZIP 解压无总量上限且整包读入内存（zip bomb / 大包 OOM）
- **位置**：`src/core/ZipMini.h:19-23`（`f.readAll()`）、`:54-93`（逐条目累积进 `QMap<QString,QByteArray>`）
- **触发条件**：构造一个高度可压缩、声明解压后数 GB 的 `.docx/.xlsx/.epub`（单条目数十 MB 也会成倍放大：条目在 `QMap` 中同时保留）。`DocumentService` 的所有原生解析（docx/pptx/xlsx/odf/xps/epub）都走这条路径，且调用方无任何大小预检。
- **根因**：`readAllEntries` 只受 32 位字段和内存本身约束，没有“总解压字节”“条目数”“压缩比”阈值；`DocumentService` 各解析函数也未先检查 `QFileInfo(zip).size()`。
- **影响**：预览或转换时进程被 OOM kill（无提示），或整机 swap 抖动。
- **修复建议**：在 `ZipMini` 增加总解压预算与压缩比阈值；`DocumentService` 在进入原生解析前按输入大小拒绝（如 > 200 MB 直接走引擎/报错）；超预算时返回明确错误而不是静默部分成功。

### D3 [P1] xlsx 单元格列号无上限，主线程长循环/OOM
- **位置**：`src/services/DocumentService.cpp:297-303`（`colLettersToZeroBased`，`idx = idx * 26 + ...` 无饱和）、`:999-1010`（`cellCol` → `while (curRow.size() <= cellCol) curRow << QString();`）
- **触发条件**：构造 `<c r="ZZZZZ1">`（列号 ≈ 1.2×10⁷）甚至更长字母前缀的 `xl/worksheets/sheet1.xml`。`colLettersToZeroBased` 的 `int` 乘法会溢出（UB），得到的 `cellCol` 可能是数亿；随后 `while` 循环逐个追加空 `QString`，在 GUI 线程（`previewDocument`）或文档 worker 中长时间占满 CPU 并耗尽内存。
- **根因**：单元格引用未校验为合法列范围（xlsx 上限 XFD = 16383 列），对不可信 XML 直接信任并用于循环上界。
- **影响**：仅“在文档页选中该文件”即可让界面无响应；任务模式下表现为任务永不完成。同类风险也存在于 `extractXlsxToRows` 的行处理路径。
- **修复建议**：把 `cellCol = qBound(0, cellCol, 16383)`；`colLettersToZeroBased` 用 `qint64`/饱和加法；对 `curRow` 设最大列数；`rowsOut` 设最大行数（如 20 万行）；补畸形 xlsx 单测。

### D4 [P1] LibreOffice 未隔离 user profile，与已运行实例/并发调用冲突
- **位置**：`src/services/DocumentService.cpp:3292-3305`
- **代码**：`args << "--headless" ... << "--convert-to" << outExt << "--outdir" << tmpDir.path() << inPath;`（无 `-env:UserInstallation`，无 `--norestore/--nofirststartwizard/--nolockcheck`）
- **触发条件**：① 用户开着 LibreOffice GUI 时执行文档转换（`--headless` 会尝试连接/复用同一用户配置目录，常表现为立即返回 0 但没有输出 → 报“LibreOffice 未生成预期输出文件”）；② FFChan 内“文档任务线程”与 `requestRichPreview` 的全局线程池任务同时转换（`TaskQueueManager.cpp:33` 的 doc 池为 1 线程，但预览走 `QThreadPool::globalInstance()`，两者可重叠）；③ 上次异常退出残留锁。
- **影响**：常见路径下 LibreOffice 后端转换随机失败；错误信息与真实原因不符，用户难以自行排查。
- **修复建议**：每次调用传唯一 `-env:UserInstallation=file:///<QTemporaryDir>/lo_profile`（与 `tmpDir` 同生命周期）；加 `--norestore --nolockcheck --nofirststartwizard`；对“退出码 0 但无输出”单独报错并提示关闭 LibreOffice。

### D5 [P1] `requestRichPreview` 的全局线程池任务捕获 `this`，析构不等待 → 退出时 use-after-free
- **位置**：`src/services/DocumentService.cpp:2723-2813`（`:2768` 启动、`2769/2778/2796` 读成员、`:2797-2812` 回调 `this`）、`:1661-1676`（析构）
- **触发条件**：对 docx/pptx/wps 等触发富预览（内部会起 LibreOffice/Pandoc，可能持续数秒到 60 秒），此时用户关闭窗口。`~DocumentService` 只置 `m_shuttingDown=true` 并清理临时 PDF，**没有等待 `QThreadPool::globalInstance()` 中该任务结束**；任务随后仍会读 `m_shuttingDown`/`m_previewReqId`（对象已析构），并向已销毁的 `QObject` `invokeMethod`。
- **根因**：以 `this` 裸指针跨线程共享生命周期，且析构与线程池没有同步点。
- **影响**：退出时随机崩溃（UAF/野指针），属于难以复现的“偶发闪退”。
- **修复建议**：用 `QPointer<DocumentService>` 或 `std::shared_ptr` 守卫；析构前用 `QSemaphore`/`QFuture` 等待在飞任务（或改用 `QThreadPool` 专用池并 `waitForDone`）；回调前先检查 `QPointer` 非空。

### D6 [P1] 输出非原子：先截断/先删除再写入，失败会毁掉既有目标文件
- **位置**：
  - `src/services/DocumentService.cpp:2955-2963`（`writeAllText`：`QFile f(outPath); open(WriteOnly)` 立即截断，`f.write()` 返回值被忽略）
  - `src/services/DocumentService.cpp:3318-3322`、`:3725-3730`（`QFile::remove(outPath)` 后再 `QFile::copy`；copy 失败时旧文件已消失）
  - `src/core/ZipMini.h:97-98`（`writeAllEntries` 直接 `QFile` 截断写目标）
  - `src/services/DocumentService.cpp:208-215`（`renderTextDocToPdf` 直接写目标）
  - 调用链：`convertDocument()` 直接以用户目标路径为输出（`DocumentsPage`/任务队列均如此）
- **触发条件**：输出路径已存在（`suggestOutputPath` 生成 `<base>_out.<ext>`，二次转换/重试很常见），转换在中途失败：磁盘满、PDF 字体写入失败、zip 压缩失败、`QFile::copy` 失败、进程被杀。结果：原文件被截断/删除，留下 0 字节或半截文件，而任务以 `ok=false` 结束。
- **根因**：全链路没有 `QSaveFile`/临时文件 + `rename` 的原子提交；`f.write` 结果与字节数未检查。
- **影响**：**用户既有文件被破坏**（数据丢失），失败后仅有一条错误消息。
- **修复建议**：统一“写临时文件 → flush/校验 → `QFile::rename` 原子替换”；`QSaveFile` 或 `QFile::rename` 前不触碰目标；`f.write` 必须校验 `== text.size()`；失败时删除临时文件并保留旧文件。

### D7 [P1] 引擎安装进程启动失败无人处理，`installing` 永久为 true
- **位置**：`src/services/DocumentService.cpp:2199-2222`（`installEngine`）、`:2296-2318`（`installBinaryEngine`）；`DocumentService.h:54`（`installing() == m_installProc != nullptr`）
- **触发条件**：`m_installProc->start(program, args)` 失败（`pkexec`/`winget`/`flatpak` 在检测后被卸载、权限策略拒绝、`/bin/sh` 不存在等）。Qt 此时只发 `errorOccurred(FailedToStart)`，**不会发 `finished`**；而本文件从未连接 `errorOccurred`（全仓 grep 确认）。
- **影响**：`m_installProc` 永远非空 → `installing()` 恒 true、安装按钮永久禁用、`installLog` 无新内容；只能重启应用恢复。
- **修复建议**：连接 `QProcess::errorOccurred`，在 `FailedToStart` 时清理 `m_installProc`、`emit installingChanged()` 与 `installFinished(false, ...)`；或 `waitForStarted()` 失败时走同一清理路径。

### D8 [P1] 动图解码保留最多 240 帧全分辨率 ARGB，内存无上限
- **位置**：`src/services/ImageService.cpp:239-255`（`maxFrames = qMin(reader.imageCount(), 240)`；每帧 `convertToFormat(Format_ARGB32)` 后 append 到 `outAnimFrames`，另存一份 ≤640 预览帧）
- **触发条件**：加载一个高分辨率多帧 GIF/WebP/APNG，例如 4000×4000 × 100 帧 = 100 × 64 MB ≈ 6.4 GB（另加预览帧与后续 `m_sourceImage` 拷贝）。`loadImage` 由 QML 在 GUI 线程同步调用（`PicturesPage.qml`），期间界面冻结，随后进程被 OOM kill。
- **根因**：只限制帧数不限制“总像素/总字节”；每帧总以 ARGB32 全分辨率常驻 `m_animFrames`。
- **修复建议**：按像素预算（如总像素 ≤ 1 亿、总字节 ≤ 512 MB）限制帧数并提示“仅加载前 N 帧”；对全分辨率帧做磁盘/按需解码（导出时逐帧解码），预览链路只保留缩放帧；提供明确的失败提示。

### D9 [P1] PDF 转图片时把全部页面位图同时留在内存（最高 1200 DPI）
- **位置**：`src/services/DocumentService.cpp:2832-2875`（`QList<QImage> pages` 累积所有页；`safeDpi = qBound(72, dpi, 1200)`），`:2882-2917`（再拼长图）
- **触发条件**：导出长 PDF 为 PNG/JPG（默认 `stitchLongImage=true`），例如 300 页 A4 @300 DPI：单页 2480×3508×4 ≈ 35 MB → 约 10 GB；即使 100 页 @150 DPI 也有 1–2 GB。`stitchPagesGrid` 还会再分配一张更大的合成图。
- **根因**：先全量渲染再统一保存，未按页流式处理；无页数/像素预算。
- **修复建议**：改为逐页渲染→立即 `save`（长图场景按行带高度增量拼装或限制最大高度）；对总像素设上限并在超限时提示；导出前用 `QPdfDocument::pagePointSize` 预计算内存占用。

---

## P2

### D10 [P2] RTF 预览/转换对 `\'xx` 单字节直接 `QChar`，中文 RTF 乱码
- **位置**：`src/services/DocumentService.cpp:1496-1500`（`- 'XX'` 分支 `out += QChar(byteVal)`）；使用点 `:2702-2712`（RTF 预览）、`:3095`（RTF→txt）
- **触发条件**：用 Word/WPS 另存为“RTF（ANSI，中文 GBK）”的 `.rtf`（头部 `\ansicpg936`，正文用 `\'d6\'d0` 这类字节序列），预览或转为 txt 得到 `ÖÐ` 之类乱码。
- **根因**：RTF 的 `\'hh` 是当前代码页（`\ansicpg`）的字节，不是 Latin-1 码点；实现未做代码页转换。
- **修复建议**：解析 `\ansicpgN`，把连续 `\'hh` 字节累积后按代码页转码（GBK/GB18030 由 `QStringDecoder`）；无法识别时再退回 Latin-1。

### D11 [P2] xlsx 仅读取第一张工作表，其余工作表静默丢弃
- **位置**：`src/services/DocumentService.cpp:975-986`（优先 `xl/worksheets/sheet1.xml`，否则取第一个 `sheet*.xml`，随后 `:988-1016` 只解析这一张）
- **触发条件**：含多个工作表的 `.xlsx` 转 csv/pdf/html/docx/json，第二个及之后的工作表内容全部丢失，且返回成功、无任何提示。
- **根因**：未读取 `xl/workbook.xml` + `xl/_rels/workbook.xml.rels` 的 sheet 清单来遍历。
- **修复建议**：解析 workbook 关系表，依次导出所有工作表（csv/md/txt 可按 `<sheetname>` 分节，或至少合并），或明确报错“仅支持单工作表”。

### D12 [P2] 所有 XML 解析都没有 `hasError()`/错误分支，畸形文件静默截断却报成功
- **位置**：`src/services/DocumentService.cpp:751-757`（docx）、`:909-949`（pptx）、`:952-1016`（xlsx）、`:1024-1031`（odf）、`:1305-1453`（epub）；ZIP 层 `ZipMini.h:56-62` 只读 method/size/name/offset，中央目录里的 CRC 字段**完全未读取也未校验**
- **触发条件**：文件被截断（下载中断、磁盘错误）或 XML 未闭合：`QXmlStreamReader` 读到错误即停止，循环正常退出，函数仍 `return true`；ZIP 条目 CRC 不匹配也照常返回内容。
- **影响**：转换/预览“成功”但内容缺失（表格少行、正文少段），用户无法感知数据丢失；CRC 不校验还会让损坏的 docx 被当作正常文档处理。
- **修复建议**：每个解析循环结束检查 `xml.hasError()`（并记录 `xml.errorString()`），有错时返回失败并透出明确原因；ZIP 读取时对每个条目计算 CRC32 与中央目录值比对。

### D13 [P2] EPUB→HTML 原样透传正文，仅删 `<script>`，事件属性/iframe 等仍保留
- **位置**：`src/services/DocumentService.cpp:1380-1453`（`scriptRe` 只移除 script 标签，`body` 其余内容直接拼进 `htmlOut`）、`:3156-3161`（`outExt=="html"` 时把该 HTML 原样写出）
- **触发条件**：未安装 Pandoc/LibreOffice 时（这两者会抢先处理 epub→html），把恶意 EPUB 转 HTML，用浏览器打开输出文件；正文可含 `<img src=x onerror=...>`、`<iframe>`、`<meta http-equiv=refresh>` 等主动内容，在 `file://` 源下执行脚本并读取同源本地文件/发起请求。
- **根因**：唯一的清洗是删除 `<script>...</script>`，未做白名单/属性过滤。
- **修复建议**：对导出 HTML 走“标签/属性白名单”清洗（移除 `on*`、`javascript:`、`iframe/object/embed/meta`），或改为像 docx 一样只输出转义后的纯文本/受限标签。

### D14 [P2] 预览临时文件/缓存 PDF 不在使用后清理，长期运行会撑大临时目录
- **位置**：`src/services/DocumentService.cpp:2524-2535`（`ffchan_pdf_preview_<hash>_<idx>.png` 写入后从不删除）、`:2741-2742` / `:2800-2802`（`ffchan_office_prev_*.pdf` 仅在 `m_previewTempPdfs` 中登记，只有正常析构 `:1663-1666` 才删除）
- **触发条件**：长时间使用文档页逐页预览（每页一张 1800 px PNG）、或反复预览不同 Office 文档（每份缓存完整 PDF）。崩溃/强杀后缓存 PDF 永久残留；PDF 可能很大。
- **修复建议**：预览 PNG 用固定单文件覆盖写并复用；缓存 PDF 设 LRU/上限，退出时（含 `aboutToQuit`）清理；命名带进程号便于启动时清扫陈旧文件。

### D15 [P2] 文本/结构化转换整文件 `readAll()`，无大小上限
- **位置**：`src/services/DocumentService.cpp:2946-2953`（`readAllText`：`f.readAll()` 后再 `QString::fromUtf8`）
- **触发条件**：把 1–2 GB 的 `.txt/.csv/.json/.yaml/.md` 转入 docx/pdf/csv：内存中出现 QByteArray + QString（UTF-16 约 2 倍）多份拷贝，易 OOM；CSV 再经 `parseDelimited` 放大数倍。
- **修复建议**：按行/块流式处理，或先按阈值（如 64 MB）分块/拒绝并提示；对 CSV 行数/单元格长度设上限。

### D16 [P2] PDF 生成“成功”仅看文件存在且 >0 字节，写一半失败也判成功且不清理
- **位置**：`src/services/DocumentService.cpp:208-215`
- **触发条件**：`QPdfWriter` 在写盘过程中失败（磁盘满、目标目录被挂载为只读、无写入权限）。`QFileInfo::exists && size>0` 为真 → 返回 true，任务标记完成，输出是不可打开的残缺 PDF；同时部分文件留在目标路径。
- **修复建议**：改用 `QSaveFile`/临时文件，`doc.print` 后检查 writer 状态并成功 `commit()`；失败删除临时文件。

### D17 [P2] 长图拼接未检查 QImage 分配失败/尺寸上限，只返回泛化错误
- **位置**：`src/services/DocumentService.cpp:243-283`（`QImage combined(totalW, totalH, Format_RGB32)` 后直接 `QPainter`），`:2887-2891`
- **触发条件**：页数/DPI 较大时 `totalW`/`totalH` 超出可分配范围（如 500 页拼一列 → 高度数十万像素），`combined.isNull()` 后 `QPainter` 在空设备上作画（仅产生 `QPainter::begin` 警告），最终 `saveImageWithFormat` 失败，用户只看到“图片写入失败”。
- **修复建议**：创建后立即 `if (combined.isNull())` 返回明确错误（含所需尺寸）；限制单张长图最大边长/总像素；或在超限时自动切分。

### D18 [P2] `detectEngines()` 在构造期同步扫描 Wine 前缀（每文件 24 MB）与 3 秒 QProcess，拖慢启动
- **位置**：`src/services/DocumentService.cpp:1629-1633`（构造函数直接调用）、`:1849-1859`（每个前缀读 `system.reg`/`user.reg` 各 24 MB 并 `toLower()` 再拷贝）、`:1959-1968`（每个候选 Python `waitForFinished(3000)`）
- **触发条件**：装有 Bottles/PlayOnLinux 多前缀（常见 10–20 个）的用户：启动时同步读取数百 MB 文件；Linux WPS 场景再叠加最多 6 秒的 Python 探测。
- **影响**：主窗口出现前明显卡顿（数秒），且 `installEngine` 完成后再次调用 `detectEngines()` 会重复。
- **修复建议**：探测异步化（`QtConcurrent`/`QThread`），先返回快速结果再发 `enginesChanged`；只读取 `system.reg` 中 `UserInstallation`/ProgID 相关片段（流式、限长）；Python 探测结果缓存并按 mtime 失效。

### D19 [P2] 安装脚本把可能含单引号的路径直接拼进 `sh -c` 的单引号串
- **位置**：`src/services/DocumentService.cpp:2155-2165`（`VENV='%1'`、`'%2' -m venv "$VENV"`）、`:2240-2252`（`'%1/pandoc.tar.gz'` 等）、`:2265-2286`（LibreOffice AppImage 脚本）
- **触发条件**：`AppPaths::dataDirectory()`（可经 `FFCHAN_CONFIG_DIR` 或 AppImage 所在目录控制）包含单引号，如 `~/ff'chan`：拼出的 shell 命令语法破损，轻则安装失败，重则执行注入片段。
- **修复建议**：不要再拼 shell；用参数化方式（`QProcess` + 分步调用 `python3 -m venv`/`pip`/`curl`）；确实需要 shell 时用 `QProcessEnvironment` + 单引号安全转义函数（`'\''`）。
- **备注**：同一函数把 `pip install%3` 与镜像 URL 拼接（`:2152-2161`），也依赖字符串约定，建议一并改为参数化。

### D20 [P2] 图片导出由 FFmpeg/ICO 直接写目标路径，失败残留残缺文件且错误信息可能为空
- **位置**：`src/services/ImageService.cpp:1391-1400`（临时 PNG）、`:1484-1488`（`proc.start(...); waitForFinished(25000)` 后直接以 `outputPath` 为输出）、`:1352-1356`（动图导出同理）、`:1162-1183`（ICO 直接 `QFile` 写，`file.write` 未检查）
- **触发条件**：FFmpeg 不存在（`start` 失败时 `waitForFinished` 返回 false）、编码参数不被当前 FFmpeg 支持、磁盘满、超时被杀：`outputPath` 可能已被 `-y` 截断并写入半截数据；`finish(false, QString::fromUtf8(proc.readAllStandardError()))` 在 `start` 失败时为空串，用户只能看到空白错误。
- **修复建议**：先写 `QTemporaryFile`，成功后再 `rename` 到目标；`waitForStarted()`/`errorOccurred` 单独处理并给出“未找到 FFmpeg”提示；ICO 写入检查 `write()` 返回与 `QDataStream::status()`。

### D21 [P2] 全分辨率抠图/模糊的算法复杂度与内存分配在导出路径上放大
- **位置**：`src/services/ImageService.cpp:527-536`（`origAlpha`/`mask` 各 `w*h`）、`:571`（`visited` `w*h`）、`:653`（**每条笔画**再分配 `seen` `w*h` + `QImage strokeMask(w,h)`）、`:601-620`（Flood Fill 每像素调用 `img.pixel()`/`pixelColor`，经 `QColor` 构造）、`:775-815`（盒式模糊每像素 O(2r+1)，r≤25，两遍）
- **触发条件**：对大图（如 6000×4000）导出时启用抠图（多笔画）+ 模糊/锐化：单次导出秒级到数十秒，峰值内存为原图多份拷贝 + 每笔画数 MB/数十 MB 掩膜；且这些计算在“文档/图片任务”单线程池中串行执行，阻塞后续任务。
- **修复建议**：笔画掩膜/超像素只按包围盒（stroke bbox）分配与遍历；Flood Fill 用 `constScanLine` 直接取像素，避免 `QColor` 逐像素构造；模糊改用可分离滑动窗口（O(w·h)）；对大图提高预览缩放、导出前提示耗时。

### D22 [P2] `QImageReader::setAllocationLimit(1024)` 是进程级静态副作用，配合多份整图拷贝易 OOM
- **位置**：`src/services/ImageService.cpp:231-234`（提高到 1024 MB，之后从不恢复）、`:322-334`（`m_sourceImage = img.convertToFormat(ARGB32)` 再生成 `m_previewBase`，`applyMatting`/`applyColorAdjust`/`applyFilters` 又各自整图拷贝）、`:1062-1128`
- **触发条件**：加载一个压缩率极高的超大 PNG（如 15000×15000，声明解码后 ≈ 900 MB，低于新上限而被放行）。`QImage` 解码 + 转 ARGB32 + 预览缩放 + 导出时各滤镜拷贝，可在一次操作中申请数 GB → OOM kill；同进程内其他模块（代码截图、QML Image）也继承了这个放宽后的上限。
- **修复建议**：不要改全局限制，改为在 `loadImage` 前用 `QImageReader::size()` 做像素预算校验并给出友好错误；需要大图时用 `scaledSize` 直接向 reader 请求缩小后的图；导出链路合并“转换格式 + 处理”避免重复整图拷贝。

---

## P3

### D23 [P3] `loadImage` 解码失败后状态不一致（旧图残留）
- **位置**：`src/services/ImageService.cpp:299-320`
- **触发条件**：已加载图片 A，再加载损坏/不支持的文件 B：函数开头清空了 `m_animFrames/m_animPreviewFrames/m_lastPreviewOpts`，但 `m_sourceImage/m_previewBase/m_previewProcessed/m_sourcePath` 仍是 A 的；失败时仅在有旧动图帧时发 `sourceChanged`。
- **影响**：QML 的 `sourceWidth/frameCount/isAnimated/previewRevision` 与实际显示不一致，随后导出可能使用旧图或旧路径。
- **修复建议**：失败分支完整回滚/清空全部状态（或先保存快照再恢复），并统一 `emit sourceChanged/currentFrameChanged/previewChanged`。

### D24 [P3] `writeMinimalDocx`/`writeMinimalXlsx` 未过滤 XML 非法控制字符
- **位置**：`src/services/DocumentService.cpp:1036-1061`、`:1166-1207`
- **触发条件**：源文本含 0x00–0x08 等 XML 1.0 不允许的控制字符（CSV/TXT 可能包含），`toHtmlEscaped()` 不会转义它们 → 生成的 `document.xml`/`sheet1.xml` 非法，Word/Excel 打开报错。
- **修复建议**：写 XML 前剔除/替换非法字符（`QXmlStreamWriter` 或统一 sanitize）。

### D25 [P3] CSV/JSON 往返的两个边界缺陷
- **位置**：`src/services/DocumentService.cpp:2987-3001`（仅当 `rows.size()>=2` 才输出对象数组，单行 CSV → `[]`，表头行数据丢失）、`:136-157`（`rowsToMarkdownTable` 以首行列数为准，后续更宽的行被截断）
- **触发条件**：单行 CSV 转 JSON；首行短、后续行长的 CSV 转 md 预览。
- **修复建议**：行数判断改为“有数据行即输出”；Markdown 表格列数取所有行的最大值。

### D26 [P3] `tryNativeConvert` 存在重复且不可达的分支
- **位置**：`src/services/DocumentService.cpp:2977-2981`（`docx` 与 `doc/rtf` 两个 `if` 各写了两遍，后一份永远不可达）
- **影响**：无功能影响，但阅读者会误以为有两种不同路径，后续改动易只改到其中一处。
- **修复建议**：删除重复分支。

### D27 [P3] `ZipMini::writeAllEntries` 不设 UTF-8 名称标志、写失败不检查
- **位置**：`src/core/ZipMini.h:140-157`
- **触发条件**：条目名含非 ASCII（当前 OOXML 包内路径为 ASCII，影响主要在将来复用/自定义条目）；`f.write()`/`QDataStream::status()` 失败（磁盘满）时仍返回 true。
- **修复建议**：通用标志位设 bit 11（0x800）并写 UTF-8 名；每步检查 `write()` 返回值与 `QDataStream::status()`。

### D28 [P3] WebP 回退路径无 `waitForStarted`，失败会残留半写文件
- **位置**：`src/services/DocumentService.cpp:225-241`
- **触发条件**：Qt 缺 WebP 插件且 FFmpeg 执行失败/不存在：`outPath` 可能已被创建为空文件；临时 PNG 写入失败时直接落到 `img.save(outPath)`，可能写出带错误扩展名的 PNG。
- **修复建议**：回退时写临时文件再改名；`QProcess::waitForStarted` 失败明确报错。

### D29 [P3] 手动引擎路径只判断 `exists()`，目录也会被当成可执行文件
- **位置**：`src/services/DocumentService.cpp:1701`、`:1738`、`:1805`、`:1937`
- **触发条件**：用户在设置里把目录路径填进“LibreOffice/Pandoc/Wine/ WPS 路径”：`exists()` 为真，随后 `QProcess::start(<目录>)` 失败，转换报错指向不明确。
- **修复建议**：改为 `QFileInfo(p).isFile() && isExecutable()`，并在设置页即时校验提示。

### D30 [P3] 图片导出接口本身不校验目标尺寸（仅依赖 QML 输入框校验）
- **位置**：`src/services/ImageService.cpp:971-984`（`scaleWithAlgorithm` 对 `targetW/targetH` 无上限）、`:1118-1124`（exact 模式直接透传）
- **触发条件**：QML 的 `IntValidator{top:16384}` 只约束 UI；任何直接调用 `exportImage`/`exportImageWithSnapshot` 的 Q_INVOKABLE 路径（含未来新增调用/测试）传超大值会尝试分配巨图，失败后返回空图与“图片保存失败”，排查困难。
- **修复建议**：在 C++ 侧 `qBound` 目标尺寸（如单边 ≤ 16384、总像素 ≤ 1 亿）并返回明确错误。

---

## 可维护性建议（非缺陷）

1. **`saveImageWithFormat` 与 `ImageService` 的 FFmpeg 参数重复**：`DocumentService.cpp:217-241` 与 `ImageService.cpp` 各自维护一份格式/质量映射；新增格式时容易只改一处（例如 `ImageService` 支持 `qoi/exr/hdr`，文档导图路径不支持）。
2. **巨型单文件**：`DocumentService.cpp` 4162 行，匿名命名空间内约 1580 行是纯解析/序列化工具。建议拆成 `doc/ooxml/`（docx/xlsx/pptx）、`doc/odf/`、`doc/legacy/`、`doc/engines/` 四组独立编译单元，便于单测（当前这些函数都是 `static`/匿名命名空间，无法被单元测试直接覆盖，只能走整文件转换间接测）。
3. **`stripLatex*`/`stripMarkup*` 用正则反复 `replace` 4 轮**：语义脆弱（`DocumentService.cpp:1209-1625`），建议补一组表驱动的转换用例（嵌套 `\frac`、`\text{}`、行内 `$` 与转义 `\$`）作为回归基线。
4. **`tryNativeConvert` 的“引擎选择”是硬编码分支拼图**（`DocumentService.cpp:2941-3267`）：输入/输出扩展名组合以 `if` 链表达，新增格式需要改 4–6 处。建议改为 `QHash<QPair<Ext,Ext>, ConvertFn>` 注册表，`convertDocument` 的引擎优先级也复用同表。
5. **`convertDocument` 的优先级链 6 个分支高度重复**（`:4058-4096`）：建议抽成 `QList<Engine>` 顺序表，按 `m_enginePriority` 排列后循环尝试，减少“某个优先级漏掉某个引擎”的风险。
6. **`ImageService` 的预览/导出共用 `processImage`**（`:1062-1128`）：预览用 640 px、导出用全分辨率，但算法与参数来源相同；建议显式拆 `processForPreview` / `processForExport`，避免“导出忘记关闭 `showPptOverlay`/`editingCropOverlay`”这类隐患（目前靠 `forPreview` 分支手工规避）。
7. **错误信息面向用户但缺少可操作细节**：多处 `errorOut` 只写“图片写入失败/无法解码”，建议附上工具名、退出码、stderr 末 200 字符（部分 FFmpeg 调用已这样做，`DocumentService` 的 native 路径未统一）。
8. **无取消机制**：doc/image 任务在 `m_workerPool`（单线程，`TaskQueueManager.cpp:33`）中执行，`convertDocument` 内部 60/90 秒 `waitForFinished` 均不可中断；建议后续引入 `QProcess` 异步 + 取消标志。
9. **缺少针对不可信输入的测试**：`tests/unit/tst_core_utils.cpp` 只测正常 ZIP 往返；建议新增：超长单元格引用、伪造 `uncompSize`、多工作簿、损坏 XML、`.ofd`、ANSI RTF 等用例（可在无 Office 环境下跑）。

---

## 附录 A：文档转换引擎选择流程（`convertDocument`）

**前置分支**（`:3894-3937`）：目标扩展名为 png/jpg/webp → “文档转图片”管线：PDF 直接 `tryRenderPdfToImages`；其它格式先递归 `convertDocument(input, <临时 PDF>)` 再渲染；不进入引擎优先级链。

**优先级链**（`:4058-4096`，`m_enginePriority` 来自设置 `doc/engine-priority`）：

| 优先级 | 尝试顺序 |
| --- | --- |
| `native`（默认 `auto` 时不同） | Native → Office 全家桶 → Pandoc → LibreOffice |
| `libreoffice` | LibreOffice → Office 全家桶 → Pandoc → Native |
| `pandoc` | Pandoc(强制全友好组合) → Office → LibreOffice → Native |
| `linux-wps` | Linux WPS → Wine Office → LibreOffice → Pandoc → Native |
| `wine-office` | Wine Office → Linux WPS → LibreOffice → Pandoc → Native |
| `office` | Office 全家桶 → LibreOffice → Pandoc → Native |
| `auto`（默认） | Office 全家桶(Windows COM → Linux WPS → Wine Office) → Pandoc(富文本组合) → LibreOffice → Native |

**兜底链**（`:4098-4147`）：PDF 目标且 Pandoc 可用 → Pandoc→HTML→Qt `QTextDocument` 打印；LibreOffice 强制兜底；XPS 目标 → `writePdfToXps` 或“任意格式→临时 PDF→XPS”；最后返回带 `log` 的失败。

**原生解析按输入分派**（`:3149-3206`）：docx/docm/dotx → `extractDocxToHtmlAndText`；pptx 家族 → `extractPptxToHtmlAndText`；odt/odp → `extractOdfToHtmlAndText`；epub → `extractEpubToHtmlAndText`；`isLegacyOffice`（doc/xls/ppt/wps/et/ofd…）→ `extractLegacyOfficeText`；xlsx 家族 → `extractXlsxToRows`；PDF 文本 → `pdftotext` 或 `QPdfDocument::getAllText`。所有 ZIP 解析统一走 `ZipMini::readAllEntries`（D1/D2 的风险面），所有写包统一走 `ZipMini::writeAllEntries`（D6/D27）。

## 附录 B：图片导出流程（`ImageService`）

1. QML `PicturesPage.buildOptions()`（`PicturesPage.qml:314-357`）收集参数 → `taskQueue.enqueueImageTask(...)`（`:2233/2241`）。
2. `TaskQueueManager::dispatchTask`（`src/core/TaskQueueManager.cpp:571-592`）在**单线程 worker pool** 中调用 `captureExportSnapshot()`（在主线程抓快照，QImage 隐式共享）→ `exportImageWithSnapshot()`。
3. `exportImageWithSnapshot`（`ImageService.cpp:1205-1489`）：
   - 若 `inputPath` 与当前源不同 → `decodeImageFile` 重新解码（外部输入时 `ignoreStrokes=true`）；
   - `processImage`（`:1062-1128`）顺序：裁剪 → 抠图（区域框/颜色键/Flood/笔画）→ 亮度/对比度/饱和度/色相 → 滤镜（预设/模糊/锐化/着色/暗角）→ 圆角 → 旋转/翻转 →（仅导出）缩放；
   - 格式分派：ICO → `writeIcoFile`（多尺寸 PNG 打包）；动图 GIF/WebP → 逐帧渲染 PNG 到 `QTemporaryDir` + concat 清单 + FFmpeg（palettegen/paletteuse 或 libwebp_anim）；BMP/PPM → Qt `save`；PNG → `QImageWriter`（非 indexed8）或 FFmpeg 调色板；JPG 渐进式 → 有 `jpegtran` 时 FFmpeg+mjpeg 再转渐进，否则 Qt writer；其余格式 → 先写临时 PNG 再由 FFmpeg 编码到目标路径。
4. 返回 `{ok, message}`；`TaskQueueManager` 通过 `finishJob` 更新任务状态。失败路径的清理/原子性问题见 D6/D20。
