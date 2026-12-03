# Round-3 办公文档全链路只读测试报告（docs）

- 测试者：docs-tester（只读）
- 时间：2026-12-03 17:28–18:50
- 快照：`/tmp/ffchan-r3/FFChan`，sha256 `fa4074b6710befdde3caf426cb6a8ae47e32fed533668c54238fee4e495d988e`（17:26:09 MinSizeRel）
- 仓库：`/media/Coding/FFChan` @ `04c7da3`，工作树未提交改动冻结；**未修改任何产品代码/QML/翻译/测试/构建产物，未运行 cmake/ninja/ctest**
- 隔离：`DISPLAY=:102`（Xvfb 1600x1000x24），`HOME=/tmp/ffchan-r3-docs/home`，`FFCHAN_CONFIG_DIR=/tmp/ffchan-r3-docs/config`，`XDG_RUNTIME_DIR=/tmp/ffchan-r3-docs/runtime`，`source tests/support/quiet-audio.env`，无 DBUS/WAYLAND/XDG_CURRENT_DESKTOP
- 素材与中间产物：`/tmp/ffchan-r3-docs/{fixtures,in,out,shots,evidence}`
- 交互方式：xdotool 真实点击 + 文件对话框输入绝对路径 + `import -window` 截图；输出用 unzip/pdftotext/pdfinfo/python 校验

> 注：轮次期间 `:102` 的 Xvfb 一度无响应（18:25 前后），已重启该 Xvfb 后继续；这只影响 D3 复测，不影响产物校验。

---

## 1. 素材清单（`/tmp/ffchan-r3-docs/fixtures/in/`）

| 素材 | 说明 |
| --- | --- |
| `rich.md` | 标题/有序+无序列表/表格/代码块/引用/相对路径图片/中文 |
| `rich.docx` / `rich.odt` / `rich.pdf` / `slides.pptx` / `rich.epub` / `rich_pandoc.html` | 由 pandoc / LibreOffice(隔离 profile) 生成，含中文、表格、图片 |
| `sample.md/.csv/.txt/.html` | `build-tests/test-fixtures/` 复制 |
| `multisheet.xlsx` | 手工 OOXML，2 张表：`销售数据`(3×4)、`库存清单`(2×3) |
| `single.xlsx` | 同内容单表 |
| `测试 文档 01.xlsx` | 中文+空格+长文件名，内容同 multisheet |
| `gbk.rtf` | `\ansicpg936` + GBK 字节中文（`\'c4\'e3...`） |
| `badsize.docx` / `badsize.epub` | 中央目录 declared uncompressed size 改为 `0xFFFFFFFF`（P0 D1） |
| `truncated.docx` / `truncated.xlsx` | 截断到 50%/60% |
| `malformed_xml.docx` | 合法 ZIP + `word/document.xml` 被截断 2000 字节 |
| `badcol.xlsx` / `badcol2.xlsx` | 单元格 `r="ZZZZZ1"` / `r="ZZZZZZZZZZ1"` |
| `bomb.docx` | 1 个条目解压后 300MB 全 `A`（291KB 压缩） |
| `evil.epub` | 正文含 `<script>`/`onerror`/`<iframe>`/`javascript:`/`<svg onload>` |
| `big.txt`(8MB/12 万行) / `big.csv`(6.7MB/20 万行) | 大文本 |
| `big60.pdf` | 60 页 A4 @300DPI 位图 PDF（17MB） |

---

## 2. 转换矩阵结果（GUI DocumentsPage 真实点击 + 产物校验）

汇总：**69 个产物**，分三轮归档在 `/tmp/ffchan-r3-docs/out/{round1,round2,round3}/`。
“引擎”取自队列卡片文案（内置引擎 / Pandoc / LibreOffice）。

### 2.1 富文档批（round1，7 输入，`rich.pdf→pdf` 被正确标记“跳过”）

| 输入 → 目标 | 产物 | 引擎 | 校验结果 |
| --- | --- | --- | --- |
| rich.md → pdf | 59.6KB | 内置 | 2 页 A4；中文/列表/表格完整（pdftotext 440 字符） |
| rich.md → html | 7.8KB | 内置 | Qt `qrichtext` HTML；表格/代码块保留（含 `&lt;&lt;`） |
| rich.md → txt | 528B | 内置 | ❌ **内容丢失**，见 DOC3-01 |
| rich.md → docx/odt/rtf/epub | ✓ | Pandoc/内置 | docx 414 字符中文完整；epub 结构合法 |
| rich.docx → pdf | 183.9KB | LibreOffice | 2 页 Letter；中文/表格/图片完整 |
| rich.docx → html | 1.9KB | Pandoc | 标题/表格/代码完整 |
| rich.docx → txt | 813B | LibreOffice | 中文完整，含引用、图片占位 |
| rich.docx → docx/odt/rtf/epub | ✓ | Pandoc | zip 自检通过；docx textchars=414、含中文 |
| rich.odt → pdf/html/txt/docx/odt | ✓ | LO/Pandoc | 全部有效，中文完整 |
| slides.pptx(1 页) → pdf | 156KB | LibreOffice | 1 页（与源幻灯片数一致） |
| slides.pptx → html | 41KB | LibreOffice | XHTML，中文完整 |
| rich.epub → pdf/html/txt/docx/odt/epub | ✓ | LO/Pandoc | 全部有效；`epub→epub` 失败并给出可读错误（见 DOC3-05） |
| rich.pdf → html/txt/docx | ✓ | LibreOffice | 有效；`pdf→pdf` 未入队 |
| gbk.rtf → pdf | 14.5KB | LibreOffice | ✅ 中文正确（`你好，世界`） |
| gbk.rtf → txt | 37B | LibreOffice | ✅ 中文正确 |
| **gbk.rtf → html/docx/odt** | 57B/10.4KB/7.4KB | **Pandoc** | ❌ **乱码** `ÄãºÃ£¬ÊÀ½çÖÐÎÄ RTF ²âÊÔ`，见 DOC3-03 |
| sample.md/.txt/.html → docx/odt/rtf/epub | ✓ | Pandoc/内置 | 全部可打开；`sample_out_2.docx` 为原生最小 docx（3 entries） |

### 2.2 表格批（round2，multisheet / single / 中文名）

| 输入 → 目标 | 产物 | 引擎 | 校验结果 |
| --- | --- | --- | --- |
| 三份 xlsx → csv | 75B×3 | 内置 | 仅第一张表 `销售数据`；**`库存清单` 全丢**（D11） |
| 三份 xlsx → tsv | 75B×3 | 内置 | 同上，仅第一张表 |
| 三份 xlsx → json | 288B×3 | 内置 | 正确对象数组（3 行）；同样仅第一张表 |
| 三份 xlsx → html | 2.3–4.0KB | LibreOffice | ❌ **仍只有第一张表**（`库存/SKU/北京` 零命中） |
| 三份 xlsx → pdf | 20–26KB | LibreOffice | ✅ 2 页 = 两张表都在（`SKU/库存/仓库` 出现在第 2 页） |
| 三份 xlsx → xlsx | 5.7–6.9KB | LibreOffice | ✅ `sheets=['销售数据','库存清单']` 保留 |
| `测试 文档 01.xlsx` 全链路 | ✓ | — | 中文+空格文件名输入/输出均正常 |

### 2.3 结构文档批（round3，10 输入、11 目标）

产出 docx 9 / odt 8 / rtf 8 / epub 6，全部 `zipfile.testzip()==None`；`rich_out.docx` 中文 414 字符、`rich_out.odt` content.xml 含中文。
- **docx→docx / md→docx**：`sample_out_2.docx` 只有 3 个 entry（原生最小包），Word 可开。
- **原生 RTF 输出**：`rich_out.rtf`、`sample_out.rtf` 均**以 `{\pard` 开头，缺少 `{\rtf1\ansi ...}` 文件头**（DOC3-07）；LibreOffice 容忍并能转出正确中文。

### 2.4 未覆盖的转换目标

`png` / `jpg` / `webp`（文档转图片）**未完成**：一次误触发只把 `truncated.docx→PNG` 入队（失败）；`big60.pdf→PNG`（D9 关键场景）因编辑窗口被队列浮层遮挡 + Xvfb 重启未执行。
`doc/docm/xls/ods/wps/ofd` 等 legacy 目标、`yaml`、`tex/rst/org/adoc` 未测。

---

## 3. 新问题（DOC3-xx）

| ID | 级别 | 位置 | 现象 / 期望 vs 实际 | 复现 | 证据 |
| --- | --- | --- | --- | --- | --- |
| DOC3-01 | **P1** | `src/services/DocumentService.cpp:1209-1625`（stripMarkup* 正则族）、`:2946` readAllText、`:3050+` md→txt | 原生 Markdown→TXT 把 `<...>` 当 HTML 标签剥离：`for (int i < 10; ++i) { … std::cout << …}` 之后的“引用/图片/结尾”整段被吞。**期望**：代码块原样输出；**实际**：528B 输出在 `for (int i` 处断裂，尾部变成 `" ' 以及 emoji。` | 加载 `rich.md`，选 TXT，转换 | `screenshots/docs/evidence/md2txt_rich_out.txt`、`doc3_01_md_txt_loss.txt`、`out/round1/rich_out.txt` |
| DOC3-02 | P2 | `qml/pages/DocumentsPage.qml:1014`（富文本预览 TextEdit）、`DocumentService` 预览图片目录 | 富文本预览里图片一律加载失败：markdown 相对路径被解析成 `qrc:/qml/pages/logo.png`，docx 内嵌图片被解析成 `qrc:/qml/media/file0.png`。**期望**：解析到文档同目录/临时解包目录；**实际**：QML 报 `Cannot read resource`（一次预览刷屏 19 行），预览中图片为空白 | 加载 `rich.md`（`![](logo.png)`）或 `rich.docx`（内嵌图） | `screenshots/docs/06_richmd.png`、`/tmp/ffchan-r3-docs/app.log`（`file0.png` ×19） |
| DOC3-03 | P2 | `DocumentService.cpp:4058-4096` 引擎优先级 + RTF 解析（D10） | 同一 `gbk.rtf` 引擎不同结果：LibreOffice 路径（pdf/txt）中文正确，Pandoc 路径（html/docx/odt）输出 `ÄãºÃ£¬ÊÀ½çÖÐÎÄ RTF ²âÊÔ`。**期望**：ANSI RTF 按 `\ansicpg` 解码，全引擎一致；**实际**：无提示的乱码产物 | `gbk.rtf` → HTML / DOCX / ODT | `evidence/doc3_03_gbk_mojibake.txt`、`evidence/gbk_rtf2html_mojibake.html`、`out/round3/gbk_out.docx` |
| DOC3-04 | P2 | `DocumentService.cpp:975-986`（只取 sheet1）+ LibreOffice xlsx→html | 多工作表 xlsx 转 html 也只保留第一张表（csv/tsv/json 同类），无任何提示；只有 pdf/xlsx 目标保住了两张表。**期望**：全部工作表或明确告知 | `multisheet.xlsx` → html/csv | `out/round2/multisheet_out.html`（`库存` 0 命中）、`out/round2/multisheet_out.pdf`（2 页含两表） |
| DOC3-05 | P3 | `qml/components/QueueFlyout.qml` 失败卡片 | 失败原因被省略号截断为 `Error: source file could not b...`，点展开箭头后仍无可读全文/无引擎与退出码，用户无法定位 | `truncated.docx`→HTML/PNG；`rich.epub`→EPUB | `screenshots/docs/26_truncated_convert.png`、`27_error_detail.png` |
| DOC3-06 | P3 | `DocumentsPage.qml` 批处理入队 | 目标文件已存在时**每个任务**弹一张“替换/重命名/重新选择/继续”卡片，没有“全部替换/全部跳过”；未处理完时整条文档队列停摆 | 同一批文件连续两次转同一格式 | `screenshots/docs/10_batch_after.png`、`12c.png` |
| DOC3-07 | P3 | `DocumentService.cpp:1118+`（writeTableRtfDoc / rtfEscape 路径） | 原生写出的 `.rtf` 缺 `{\rtf1\ansi …}` 文件头，直接从 `{\pard` 开始（不符合 RTF 规范；LibreOffice 容错可开，Word 可能拒绝）。用 `\uN ?` 转义，中文本身正确 | `rich.md`→RTF | `out/round3/rich_out.rtf`、`sample_out.rtf` |
| DOC3-08 | P3 | `DocumentsPage.qml` 预览空态 | 选中损坏文档（`truncated.docx`）时预览区只显示“文件图标 + DOCX”，**没有任何“无法预览”错误文案**，与“加载中”无法区分；转换到 HTML/PNG 才报错 | 加载 `truncated.docx` | `screenshots/docs/25_truncated_preview.png` |
| DOC3-09 | P3 | `DocumentService.cpp:951-1016` 预览表格列裁剪 | `badcol.xlsx`（`ZZZZZ1`）预览耗时约 3s、RSS 上升；`badcol2.xlsx`（`ZZZZZZZZZZ1`）`int` 溢出后该单元格被塞进 **A1**，覆盖了原来的 `正常列` → 静默数据错位（无提示、无崩溃） | 加载两份 badcol | `screenshots/docs/33_badcol_start.png`、`34_badcol2.png` |

> 另：队列浮层展开时会覆盖右侧“目标格式”区（`更多格式` 列表所在），连续操作需先点空白处收起，否则格式点击落空——属 UI 交互摩擦，已在 UI 报告范畴，此处仅记录（未单列编号）。

---

## 4. `.agents/review/docs.md` D1–D30 状态

代码层面：`DocumentService.cpp` 仍为 **4162 行**，逐条抽查的引用行（78/82-83/87-89、297-303、999-1010、1496-1500、1629-1633、2768、2955-2963、3318、4058-4096 等）与审阅时**内容一致**，即这些缺陷的代码前提全部未变。

| ID | 级别 | 状态 | 证据 / 说明 |
| --- | --- | --- | --- |
| D1 | P0 | **仍存在（实机复现）** | 打开 `badsize.docx`（中央目录 uncompressed size=0xFFFFFFFF）→ 进程 SIGSEGV：`journalctl -k`: `FFChan[913779]: segfault at 7f478637d99e ... error 7 in libz.so.1.4 ... likely on CPU 4`，窗口消失、`app.log` 无任何错误输出。见 `evidence/d1_segv_kernel.log` |
| D2 | P1 | 仍存在（代码） | `ZipMini.h:19-23` `readAll()` + 无总量/压缩比上限；`bomb.docx`（291KB→300MB）已备好但未跑，避免 OOM 影响 Lead 的 ctest |
| D3 | P1 | **部分复现** | 未出现“主线程卡死”：5 字母列号约 3s 完成；10 字母列号 `int` 溢出后内容被静默放进 A1（数据错位），无崩溃/无提示。见 DOC3-09；源码 `:297-303`/`:999-1010` 无 `qBound` |
| D4 | P1 | 仍存在（代码） | `:3292-3305` 仍无 `-env:UserInstallation`、无 `--norestore/--nolockcheck`。本机未与其它 LO 实例并发，故转换全部成功；另观察到一台并发测试机的 `soffice.bin` 成为 **defunct 僵尸**（`oosplash --headless --convert-to txt`，PPID 1），说明“退出码 0 但无输出/进程不收尸”的路径确实可达 |
| D5 | P1 | 仍存在（代码） | `:2768` 用 `QThreadPool::globalInstance()->start([this,...])`，`:1661` 析构只置 `m_shuttingDown` 并清临时 PDF，无等待；未构造出退出崩溃（时间原因） |
| D6 | P1 | 仍存在（代码，影响被缓解） | `:2955` `writeAllText` 先 `open(WriteOnly)` 截断且不校验 `write()`；任务入队前有“目标已存在”确认，但**确认替换后失败仍会毁掉旧文件**；未构造磁盘满场景 |
| D7 | P1 | 仍存在（代码） | 全文件仍无 `errorOccurred` 连接（grep 0 命中），`installing()` 依赖 `m_installProc!=nullptr` |
| D8 | P1 | 仍存在（代码） | `ImageService.cpp:239-255` 仍 `qMin(imageCount,240)` 全分辨率 ARGB；未测大动图（时间） |
| D9 | P1 | 仍存在（代码，未实测） | `:2832-2917` 仍先累积 `QList<QImage> pages` 再拼图；`big60.pdf`(60 页@300DPI) 已备，转 PNG 未执行 |
| D10 | P2 | **仍存在（实机复现）** | 见 DOC3-03：Pandoc 路径乱码、LO 路径正确；源码 `:1496-1500` 仍 `QChar(byteVal)`、无 `\ansicpg` 解析 |
| D11 | P2 | **仍存在（实机复现）** | 多工作表 → csv/tsv/json/html 全部只剩第一张表且返回成功；pdf/xlsx 目标经 LO 保住两张表。见 DOC3-04 |
| D12 | P2 | **部分复现** | `truncated.docx`：预览静默空白（DOC3-08），转换失败并给出错误（说明 LO 侧能报错，未静默成功）；`malformed_xml.docx` 未测；源码仍无 `hasError()`、ZIP 不校验 CRC |
| D13 | P2 | 仍存在（代码，未触发） | `:1380-1453` 仍只删 `<script>`；本机 Pandoc/LO 可用（队列显示 `rich.epub→HTML: Pandoc`），原生路径未被执行，故安全问题未实机触发；`evil.epub` 已备 |
| D14 | P2 | **仍存在（实测残留）** | `/tmp/ffchan_pdf_preview_3400332736570973013_0.png`（16:31，上一个实例）在进程退出后仍在；本次多份 pdf 预览期间未见清理 |
| D15 | P2 | 仍存在（代码） | `:2946-2953` 仍 `readAll()`；`big.txt` 8MB 可正常转换，未做大文件压力测试 |
| D16 | P2 | 仍存在（代码） | `:208-215` 仍以 `exists && size>0` 判成功 |
| D17 | P2 | 仍存在（代码） | `:243-283` 仍无 `isNull()` 检查 |
| D18 | P2 | 仍存在（代码） | 构造函数 `:1629-1633` 同步 `detectEngines()`；本机启动约 1.5–2s（无 Wine 前缀） |
| D19 | P2 | 仍存在（代码） | `:2155/2240/2265` 仍拼 `sh -c` 单引号串 |
| D20 | P2 | 仍存在（代码） | 图片导出未测（属图片链路） |
| D21 | P2 | 仍存在（代码） | 同上 |
| D22 | P2 | 仍存在（代码） | `ImageService.cpp:231` 仍设 `setAllocationLimit(1024)` |
| D23 | P3 | 仍存在（代码） | 未测 |
| D24 | P3 | 仍存在（代码） | `:1036-1061`/`:1166-1207` 无非法控制字符过滤 |
| D25 | P3 | 仍存在（代码） | 单行 CSV→JSON 未测 |
| D26 | P3 | 仍存在（代码） | `:2977-2981` 重复分支仍在 |
| D27 | P3 | 仍存在（代码） | `ZipMini.h:140-157` 无 UTF-8 名 flag、不检查写入 |
| D28 | P3 | 仍存在（代码） | `:225-241` WebP 回退 |
| D29 | P3 | 仍存在（代码） | `:1701/1738/1805/1937` 仍只 `exists()` |
| D30 | P3 | 仍存在（代码） | `ImageService.cpp:971-984` 无上限 |

**统计**：实机复现 4 条（D1/D10/D11/D14，另 D12 部分、D3 部分、D4 间接）；其余按源码逐行确认为**未修复**（代码前提与审阅一致）。

---

## 5. 截图与产物索引

### 截图（`/media/Coding/FFChan/.agents/round3/screenshots/docs/`，30 张）
- 初始/路由：`00_start.png`、`01_docs_empty.png`、`32_restart_docs.png`
- 文件对话框：`02_dialog.png`
- 预览矩阵：`prev_docx.png`、`prev_pptx.png`、`prev_odt.png`、`prev_rtf.png`、`prev_epub.png`、`prev_pdf.png`、`prev_csv.png`、`prev_txt.png`、`prev_html.png`、`prev_00_empty.png`
- Markdown 富预览（图片缺失可见）：`06_richmd.png`、`03_md_loaded.png`
- 多工作表预览（仅第一张表、无 sheet 切换）：`18_multisheet_preview.png`
- 批处理与队列：`08_batch7.png`、`10_batch_after.png`、`12c.png`、`24_bigbatch2.png`、`15_queue_engines.png`
- 格式选择/展开：`14_html_selected.png`、`19_more_formats.png`
- 损坏文件：`25_truncated_preview.png`、`26_truncated_convert.png`、`27_error_detail.png`
- 非法列号：`33_badcol_start.png`、`34_badcol2.png`
- 误操作留档：`30_bigpdf_state.png`

### 关键证据（`screenshots/docs/evidence/`）
`d1_segv_kernel.log`、`md2txt_rich_out.txt`、`doc3_01_md_txt_loss.txt`、`gbk_rtf2html_mojibake.html`、`doc3_03_gbk_mojibake.txt`

### 产物（`/tmp/ffchan-r3-docs/out/`，69 个）
- `round1/` 20 个：pdf/html/txt（7 输入）
- `round2/` 18 个：csv/tsv/json/html/pdf/xlsx（3 输入）
- `round3/` 31 个：docx/odt/rtf/epub（10 输入）
- 校验脚本：`/tmp/ffchan-r3-docs/verify_outputs.sh`、清单见本文件第 2 节

---

## 6. 未覆盖项 / 建议下一轮

1. **文档转图片全链路**（png/jpg/webp，含 D9 60 页长 PDF、300DPI、长图拼接、`stitchLongImage/cols/rows`）——完全未跑。
2. `big60.pdf→PNG` 内存曲线、`big.txt`/`big.csv` 大文件 RSS（D15）、`bomb.docx`（D2）、`evil.epub→HTML` 强制原生（D13）、大动图（D8）。
3. LibreOffice 并发/已打开场景（D4）与退出中断（D5）——需在隔离 profile 与并发控制下专门构造。
4. 引擎优先级矩阵（`doc/engine-priority` = native/libreoffice/pandoc/linux-wps/wine-office/office/auto）系统性对比，尤其「html 目标」与「pdf 目标」在不同优先级下的实际引擎与超时行为（Lead 关注的 “engine=Native 但耗时 60s / LO 60s 超时不 kill” 本轮未构造出）。
5. 输出覆盖原子性（D6）失败注入、临时文件清理（D14）量化统计。
6. `.doc/.xls/.ppt/.wps/.ofd/.ods` legacy 输入与 `doc/docm/xls/ods/wps/ofd` 目标、`yaml/tex/rst/org/adoc`。
