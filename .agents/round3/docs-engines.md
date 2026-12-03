# FFChan Round-3 专项：办公文档多引擎与保真度（DOCE3）

- 测试员：docs-engine-tester（只读专项；仓库未改动，未运行 cmake/ninja/ctest/测试二进制）
- 时间：2026-12-03 17:38 – 19:10（Asia/Shanghai）
- 二进制快照：`/tmp/ffchan-r3/FFChan`，sha256 `fa4074b6710befdde3caf426cb6a8ae47e32fed533668c54238fee4e495d988e`（MinSizeRel）
- 环境：Xvfb `:105`（1180×730 窗口）、隔离 `HOME=/tmp/ffchan-r3-doceng/home`、`FFCHAN_CONFIG_DIR` 每场景独立、`TMPDIR=/media/Coding/.ffchan-tmp`、`source tests/support/quiet-audio.env`、未弹真实桌面/音频
- 工具：LibreOffice 26.8.3.1、Pandoc 3.11、pdftotext/pdfimages/pdftoppm 26.11、qpdf、Python3+PIL、zip/7z
- 方法：① 读 `DocumentService.cpp/.h`、`ZipMini.h`、`DocumentsPage.qml`、`DocEngineWizardDialog.qml`、`SettingsPage.qml`；② 临时探针直接链接 `build-tests/src/libffchan_core.a`（未重建仓库）调用 `DocumentService::detectEngines/previewDocument/convertDocument`，用 PATH 影子目录（`shim/{full,lo,pd,none}`）构造 4 套引擎环境跑 170 次真实转换；③ 手工构造复杂素材（raw OOXML docx/xlsx、GBK RTF、EPUB、pandoc pptx、LibreOffice 派生 odt/ods/odp/pdf）；④ GUI 侧 20 张截图抽查。
- 中间产物：`/tmp/ffchan-r3-doceng/{fixtures,out,results_*.json,jobs_*.json,probe,shim,comp,shots}`（临时目录，非仓库）

---

## 0. 结论摘要

1. **引擎检测与优先级基本正确，但默认 auto 的排序规则对富文本对过高估计了 Pandoc**：`rtf→docx/html`、`docx→html`、`odt/docx 互转` 在 auto 下走 Pandoc。GBK 中文 RTF 经 Pandoc 变成 Latin-1 乱码（关键词 0/5），而本机可用的 LibreOffice 同一任务 5/5 —— **中文 RTF 用户的默认路径必然是乱码文档且提示“转换完成”**。
2. **保真度呈两级**：LibreOffice 是唯一“高保真”引擎（docx→pdf 2 页/4 图/页眉页码脚注齐全）；native 是“文本可用、版面全丢”（1 页/0 图/无页眉页脚/列表编号丢失）；**且 native 的 OOXML 读取器对所有带前缀属性（`w:val`/`r:embed`）取值恒为空**，导致标题、颜色、字号、对齐、图片在 native 路径上结构性丢失（DOCE3-18，P1）；Pandoc 文本结构好但**图片与外部资源从不落地**（docx/epub→html 的 `<img src="media/...">` 无文件；md/html→docx 图片静默丢失）。
3. **成功判据过弱（新增 P1）**：`tryPandocConvert` 只判断 `QFileInfo::exists(outPath)`，`tryLibreOfficeConvert` 只判断临时目录出现预期文件。实测：Pandoc 退出码 0 且不写文件 → 返回**旧文件内容**并报成功；Pandoc 写 0 字节/23 字节垃圾 → 报成功；手工伪造的 soffice 写 21 字节 `GARBAGE-PDF` 或 16 字节残缺 PDF → 报成功并复制到目标。
4. **LibreOffice 无 profile 隔离的后果已实测**（D4）：2 个并发 `docx→pdf` 中 1 个静默降级为 native（同输入：1 页/0 图 vs 2 页/4 图，log 为空）；用户已开 LibreOffice 时同理。这也比 Lead 提出的 `w:tblHeader` 假设更能解释挂起现象——**tblHeader 挂起在本机未复现**（见 §5.6）。
5. **矩阵通过率 165/170 = 97.1%**（`ok=true`），但“通过”≠“保真”：`docx→pdf` 在仅 native 环境下 ok=true 却丢 7/12 关键词。失败集中在损坏/加密/扫描 PDF 与无引擎的 Office 目标。
6. 新增问题：**P1×6、P2×9、P3×3**（DOCE3-01…18）；D1（ZipMini 越界/内存炸弹）**已按 Lead 结论用受限复现确认**：伪造 1.5 GB uncompressed size 的 docx 在 2 GB 地址空间限制下 `std::bad_alloc` → SIGABRT（rc=134，core dumped）。

---

## 1. 引擎检测逻辑（代码 + 实测）

### 1.1 检测方式与候选顺序

| 引擎 | 检测位置 | 实测结果（本机） |
|---|---|---|
| LibreOffice | ① `doc/libreoffice-path`（仅 `exists()`，见 DOCE3-15）② 便携包 `<dataDir|appDir>/{libreoffice/App/libreoffice/program/soffice, libreoffice/program/soffice, libreoffice/soffice, libreoffice/libreoffice.AppImage}`（要求 `isFile`）③ `PATH` 的 `soffice` ④ `PATH` 的 `libreoffice` ⑤ Win `C:/Program Files{,(x86)}/LibreOffice/program/soffice.exe` / mac `/Applications/LibreOffice.app/...` | `/usr/bin/soffice`（已就绪），GUI 向导显示一致 |
| Pandoc | ① `doc/pandoc-path`（仅 `exists()`）② 便携包 `pandoc/bin/pandoc`、`pandoc/pandoc` ③ `PATH` 的 `pandoc` ④ Win `%LOCALAPPDATA%/Pandoc/pandoc.exe`、`C:/Program Files/Pandoc/pandoc.exe` | `/usr/bin/pandoc`（已就绪） |
| PDF 渲染 | 编译期 `FFCHAN_HAS_QT_PDF=1` → 恒 true；否则 `PATH` 的 `pdftoppm` | true（Qt6::Pdf），同时本机有 pdftoppm |
| Linux WPS | ① `doc/linux-wps-path` ② `PATH` 的 `wps` ③ `/opt/kingsoft/wps-office/office6/wps`、`/usr/bin/wps`、flatpak；且必须 `python3 -c "import pywpsrpc"` 成功（3 s 超时） | `hasLinuxWpsBinary=true`（/usr/bin/wps，系统确装 WPS：/usr/lib/office6），`hasLinuxWps=false`（缺 pywpsrpc）；GUI 状态显示 `○ Linux WPS (pywpsrpc)` 正确 |
| Wine Office | ① `doc/wine-bin` ② `PATH` 的 `wine/wine64`；随后扫描 `WINEPREFIX/~/.wine/`、bottles、PlayOnLinux 前缀的 `system.reg`/`user.reg`（每文件前 24 MB，D18），或 Program Files 下的 office6/WINWORD.EXE 等 | wine 存在（/usr/bin/wine）但无前缀 → `hasWineOffice=false` |
| Windows COM | 仅 `Q_OS_WIN`：注册表 `HKEY_CLASSES_ROOT\{Word,Excel,PowerPoint,KWPS,KET,KWPP}.Application\CLSID` | 非 Windows，不适用 |

> 注：`findFirstExisting` 对手动路径**不校验可执行性**，对便携包才用 `isFile`；Windows COM 只查 CLSID 存在性，不实际启动验证。

### 1.2 优先级链（`convertDocument`，代码 `DocumentService.cpp:4055-4147`）

| `doc/engine-priority` | 顺序 |
|---|---|
| `native` | Native → Office 全家桶 → Pandoc（仅富文本对）→ LO（仅 loFriendlyIn） |
| `libreoffice` | LO（仅 loFriendlyIn）→ Office → Pandoc → Native |
| `pandoc` | Pandoc（**强制**所有 pandocFriendly 对，含 md/docx/odt/rtf/epub/html/txt 等）→ Office → LO（仅 loFriendlyIn）→ Native |
| `linux-wps` / `wine-office` / `office` | 对应 Office 引擎优先 → 其余 |
| `auto`（默认） | Office 全家桶 → **Pandoc（富文本对）** → LO（仅 loFriendlyIn）→ Native |
| 纯数据对（csv/tsv/json/yaml 两两） | 先 Native，失败才进入上面的链 |

补充事实（读码）：
- `pandocRichPair = hasPandoc && inExt≠outExt && 两者∈pandocFriendly && outExt≠txt && 非 md→html`；
- `loPreferredPair = hasLibreOffice && inExt∈loFriendlyIn && outExt∉{md,json,yaml}`；
- 因此 **`md→pdf`、`epub→pdf` 在任何优先级下都到不了 Pandoc/LO**（两者都不满足），只能 native（DOCE3-06）；`docx→odt` 在 native 优先级下也会落到 Pandoc（native 无 odt 输出）。
- PDF 目标还有两级兜底：Pandoc→HTML→QTextDocument 打印（仅在所有引擎失败后）；以及最终 `runLibre(true)` 任意格式兜底。

### 1.3 优先级实验（同一输入、同一二进制，仅改 `enginePriority`）

| 任务 | auto | native | libreoffice | pandoc |
|---|---|---|---|---|
| docx→pdf | **LO** 11/12, 2p | Native 5/12, 1p | LO 11/12, 2p | **LO** 11/12, 2p |
| docx→html | **Pandoc** 10/12, 299 字 | Native 9/12, 531 字 | LO 11/12, 1397 字 | Pandoc 10/12 |
| docx→odt | Pandoc 10/12, img3 | Pandoc 10/12（native 无 odt 输出） | LO 10/12, img3 | Pandoc 10/12 |
| odt→docx | Pandoc 7/7, img3 | Native 7/7, 无图无表 | LO 7/7, img3 | Pandoc 7/7 |
| rtf→docx | **Pandoc 0/5（乱码）** | **Native 0/5（乱码）** | **LO 5/5** | **Pandoc 0/5（乱码）** |
| xlsx→csv | LO 4/8（日期 2025/1/21） | Native 5/8（日期 45678） | LO 4/8 | LO 4/8 |
| epub→html | Pandoc 5/5（图片断链） | Native 5/5（data URI 内嵌） | **Pandoc**（LO 不支持 epub 输入） | Pandoc 5/5 |
| md→pdf | Native 2/5, 1p | Native 2/5 | Native 2/5 | Native 2/5 |

结论：**`rtf→docx` 是默认 auto 的明确错误选择**；`docx→html` 在 auto/ pandoc 下走 Pandoc 丢图片，LO 只有在“仅 LO”或手动 libreoffice 优先级下才会被用到。其余优先级行为与代码一致。

### 1.4 UI 展示（`DocumentsPage` / `SettingsPage` / `DocEngineWizardDialog`）

- **DocumentsPage 没有任何“当前引擎”指示**，只有“上下文缺失引擎提示”条：仅当 `missingEngineFor()` 返回 `office/pandoc/pdfrender` 时显示。该函数只在 **Office 专属输出**（docm/dotx/odt/ods/odp/ppt/xls…）、**legacy 输入**、**PDF→可编辑 Office** 时返回 `office`；**`docx→pdf`（最常见的降级路径）不提示**（DOCE3-05，截图 09 为 native-only 下 docx→pdf 无提示；截图 11 为选 OTT 时出现提示）。
- **目标格式列表**是静态能力表，与引擎可用性无关：native-only 下仍展示 DOCX/ODT/PPTX/…（截图 10/11），点击转换后才以“暂不支持从 .docx 直接转换到 .ott”失败（截图 12）。
- **Settings → 文档转换引擎** 状态行：`● 内置库 · OOXML/ODF/PDF/EPUB/CSV/MD   ○ Linux WPS (pywpsrpc)   ● PDF 导图   ● Pandoc   ● LibreOffice`；含“重新检测/安装向导”和“转换引擎优先级”下拉（截图 07/08）。实测切换优先级会立即写入 `ffchan_config.yaml`（`engine-priority: linux-wps` → 又改回 `auto`），见 §5.7。
- **DocEngineWizardDialog**（Home 首屏“安装向导”进入）：显示 Wine Office/WPS（未安装、Wine 路径 /usr/bin/wine）、Linux 原生 WPS（缺少 pywpsrpc，可一键安装）、LibreOffice（已就绪 /usr/bin/soffice）、Pandoc（已就绪 /usr/bin/pandoc），与 `detectEngines()` 实测一致（截图 05/06）。
- **手动引擎路径**：向导/输入框失焦即 `setManualEnginePath()` → `setSetting` 持久化 → 重新 `detectEngines()`。校验仅 `exists()`，按代码逻辑**指向目录或普通文本文件也会显示“已就绪”**（DOCE3-15）。说明：本机 Xvfb 下 `xdotool` 的点击无法命中 Qt Popup 独立窗口内的输入框/“选择路径”（可命中主窗口与该 Popup 的滚轮），因此该条以探针 + 代码验证，未取得向导内改路径的截图；已实测的是优先级下拉的持久化（§1.4 上一条）。

---

## 2. 引擎 × 格式矩阵（4 套真实环境）

环境构造：`PATH` 只指向 `shim/<variant>`（`/usr/bin`、`/bin`、`/usr/local/bin` 的可执行文件符号链接，按需剔除）。`full`=soffice+pandoc；`lo`=仅 LibreOffice；`pd`=仅 Pandoc；`none`=两者皆无（仍可用 pdftotext/pdftoppm；`FFCHAN_HAS_QT_PDF` 恒真）。每个变体独立 `FFCHAN_CONFIG_DIR`，58/40/40/40 个任务串行执行（真实文件）。

**通过率**：full 52/56（92.9%）、lo 38/38、pd 38/38、none 37/38；合计 **165/170 = 97.1%**。引擎使用分布：full `{LO:17, Pandoc:16, Native:19, 失败:4}`；lo `{LO:20, Native:18}`；pd `{Native:26, Pandoc:12}`；none `{Native:37, 失败:1}`。

| 输入→输出 | 全引擎 | 仅 LO | 仅 Pandoc | 仅 native | 关键词（全引擎/LO） |
|---|---|---|---|---|---|
| docx→pdf | LibreOffice 11/12 2p | LibreOffice 11/12 2p | Native 5/12 1p | Native 5/12 1p | 11/12 · 11/12 |
| docx→html | Pandoc 10/12 | LibreOffice 11/12 | Pandoc 10/12 | Native 9/12 | 10/12 · 11/12 |
| docx→txt | LibreOffice 9/12 | LibreOffice 9/12 | Native 9/12 | Native 9/12 | 9/12 · 9/12 |
| docx→md | Pandoc 10/12 | Native 9/12 | Pandoc 10/12 | Native 9/12 | 10/12 · 9/12 |
| docx→odt | Pandoc 10/12 tbl1 img3 | LibreOffice 10/12 tbl1 img3 | Pandoc 10/12 tbl1 img3 | **✗ 暂不支持** | 10/12 · 10/12 |
| xlsx→csv | LibreOffice 4/8 | LibreOffice 4/8 | Native 5/8 | Native 5/8 | 4/8 · 4/8 |
| xlsx→html | LibreOffice 6/8（2 表） | LibreOffice 6/8 | Native 5/8（1 表） | Native 5/8 | 6/8 · 6/8 |
| xlsx→pdf | LibreOffice 5/8 3p | LibreOffice 5/8 3p | Native 4/8 1p | Native 4/8 1p | 5/8 · 5/8 |
| xlsx→md | Native 3/8（仅首表） | Native 3/8 | Native 3/8 | Native 3/8 | 3/8 · 3/8 |
| pptx→pdf | LibreOffice 6/7 4p | LibreOffice 6/7 4p | Native 6/7 5p | Native 6/7 5p | 6/7 · 6/7 |
| pptx→txt | Native 6/7 | Native 6/7 | Native 6/7 | Native 6/7 | 6/7 · 6/7 |
| pptx→html | LibreOffice 7/7（含图 32 KB） | LibreOffice 7/7 | Native 6/7（843 B 无图） | Native 6/7 | 7/7 · 7/7 |
| odt→docx | Pandoc 7/7 tbl1 img3 | LibreOffice 7/7 tbl1 img3 | Pandoc 7/7 | Native 7/7（无图/表/标题样式） | 7/7 · 7/7 |
| odt→pdf | LibreOffice 7/7 2p | LibreOffice 7/7 2p | Native 7/7 1p | Native 7/7 1p | 7/7 · 7/7 |
| odt→html | Pandoc 7/7 | LibreOffice 6/7 | Pandoc 7/7 | Native 7/7 | 7/7 · 6/7 |
| rtf→docx | **Pandoc 0/5 乱码** | LibreOffice 5/5 | **Pandoc 0/5 乱码** | Native 0/5 乱码 | 0/5 · 5/5 |
| rtf→pdf | LibreOffice 5/5 1p | LibreOffice 5/5 | Native 0/5 1p | Native 0/5 | 5/5 · 5/5 |
| rtf→txt | LibreOffice 5/5 | LibreOffice 5/5 | Native 0/5 | Native 0/5 | 5/5 · 5/5 |
| rtf→html | **Pandoc 0/5 乱码** | LibreOffice 4/5 | Pandoc 0/5 | Native 0/5 | 0/5 · 4/5 |
| epub→html | Pandoc 5/5（图断链） | Native 5/5（data URI） | Pandoc 5/5 | Native 5/5 | 5/5 · 5/5 |
| epub→pdf | Native 5/5 1p（2 章压 1 页） | Native 5/5 | Native 5/5 | Native 5/5 | 5/5 · 5/5 |
| epub→docx | Pandoc 5/5 tbl1 img1 | Native 5/5 | Pandoc 5/5 | Native 5/5 | 5/5 · 5/5 |
| md→html | Native 5/5 | Native 5/5 | Native 5/5 | Native 5/5 | 5/5 · 5/5 |
| md→docx | Pandoc 5/5 tbl2 | Native 5/5（无表/图） | Pandoc 5/5 tbl2 | Native 5/5 | 5/5 · 5/5 |
| md→pdf | Native 2/5 1p | Native 2/5 | Native 2/5 | Native 2/5 | 2/5 · 2/5 |
| html→docx | Pandoc 5/5 tbl1（图丢） | Native 4/5 | Pandoc 5/5 | Native 4/5 | 5/5 · 4/5 |
| html→pdf | LibreOffice 4/5 2p | LibreOffice 4/5 | Native 1/5 1p | Native 1/5 | 4/5 · 4/5 |
| csv→xlsx | Native 4/4 1sh | Native 4/4 | Native 4/4 | Native 4/4 | 4/4 · 4/4 |
| csv→html/md/json | Native 4/4 | Native 4/4 | Native 4/4 | Native 4/4 | 4/4 · 4/4 |
| txt→docx | Pandoc 2/2 | Native 2/2 | Pandoc 2/2 | Native 2/2 | 2/2 · 2/2 |
| txt→pdf | Native 2/2 1p | Native 2/2 | Native 2/2 | Native 2/2 | 2/2 · 2/2 |
| pdf→docx（rich，2 页/图/页眉页脚） | LibreOffice 4/4 img3（93 个绝对定位 drawing） | LibreOffice 4/4 | Native 4/4（纯文本 1.5 KB，无图） | Native 4/4 | 4/4 · 4/4 |
| pdf→txt | Native 4/4 | Native 4/4 | Native 4/4 | Native 4/4 | 4/4 · 4/4 |
| pdf→html（rich） | LibreOffice 4/4 | LibreOffice 4/4 | Native 4/4 | Native 4/4 | 4/4 · 4/4 |
| 多表 pdf→txt/docx | Native 2/2；LO 2/2 | 同 | 同 | 同 | 2/2 · 2/2 |

**失败清单（全部 5 条 / 170）**
| 任务 | 环境 | 结果 | 说明 |
|---|---|---|---|
| empty-docx→html | full | ✗ | zip 里只有 hello.txt；LO 报 `Error: source file could not be loaded`，最终提示原样透传英文 |
| scanned-pdf→txt | full | ✗ | 图片页无文本层；LO 报 `Error: no export filter for .../scanned.txt`，native 也提取不到文字 |
| encrypted-pdf→txt | full | ✗ | `Error: source file could not be loaded`（无“PDF 已加密/需要密码”提示） |
| encrypted-pdf→docx | full | ✗ | 同上 |
| docx→odt | none | ✗ | native 无 odt 输出（预期），提示“暂不支持从 .docx 直接转换到 .odt” |

---

## 3. 保真度深测（重点）

素材：`rich.docx`（标题层级/中英混排/加粗斜体颜色/无序+有序列表/表格含合并单元格+底色+边框/3 张图（PNG/JPEG/透明 PNG）/页眉/页脚 PAGE 域/分页/脚注/超链接/等宽代码段，共 12 个校验关键词）；`multi.xlsx`（3 表：中文表名“销售数据”+“第二表”+隐藏表“隐藏表”，合并标题行、公式、日期序列号、长文本、空行、负数/小数）；`slides.pptx`（pandoc 生成 3 页+标题页，含图/表格/代码/备注）；`rich.odt/ods/odp`（LO 由上述派生）；`gbk.rtf`（`\ansicpg936`、`\'xx` GBK 字节、表格、PNG 图片）；`book.epub`（2 章+CSS+图片+脚注+表格）；`rich_lo.pdf`（2 页中文）/`multi_lo.pdf`（3 页表格）/`scanned.pdf`（纯图）/`encrypted.pdf`（qpdf AES-256）；`rich.md/html/utf8.csv/gbk_crlf.csv/txt/big.txt(6 MB)`。

### 3.1 docx
| 指标 | LO（auto/pdf） | Pandoc（html/md/odt） | Native（html/pdf） |
|---|---|---|---|
| 关键词命中 | 11/12（pdf）、11/12（html） | 10/12 | 9/12（html）、5/12（pdf） |
| 页数（→pdf） | **2**（尊重分页） | —（不产 pdf） | **1**（忽略分页） |
| 图片 | 4 个 image（含 smask，120×60/160×90/100×100） | odt 内含 3 图；html `<img src="media/...">` **无文件** | **html 0 个 `<img>`、pdf 0 图**（`r:embed` 前缀属性取值恒空，DOCE3-18） |
| 页眉/页脚/页码 | 有（“FFChan 页眉…”、“第 1 页 / 共 2 页”） | 丢失 | 丢失 |
| 脚注 | 有（脚注 1 文本） | 有 | 丢失（正文引用标记残留） |
| 表格结构 | 合并单元格/底色/边框保留 | odt 保留（pandoc 合并单元格 rowspan/colspan） | 拍平成 `<td>` 序列，无 colspan/border/shading |
| 列表 | 圆点/编号保留（导 txt 有缩进） | 保留 | 圆点/编号丢失（纯段落） |
| 标题层级 | 保留 | 保留（`#`/`##`） | **html 无 h1/h2（全为 `<p><b>`）**；颜色/字号/居中/右对齐同样丢失（DOCE3-18） |
| 中文字体 | 宋体/思源可变字体正常 | 正常 | 正常（但不嵌入样式） |

- docx→txt：LO 与 native 均 9/12；LO 保留列表缩进与表格制表符，native 每格一行、无缩进。
- docx→md：Pandoc 输出标准 Markdown（grid table、脚注、链接、列表），但图片是 `media/...` 悬空引用；native 输出**纯文本**（无 `#`、无表格语法），在“仅 LO”环境（无 Pandoc）即发生。
- 截图对比 `17-fidelity-docx-pdf-native-vs-lo.png`：左 native（1 页、无图、无页眉页脚、标题字号偏小、列表无圆点），右 LO（2 页、4 图、页眉、页脚页码、脚注、圆点/编号、合并单元格底色）。

### 3.2 xlsx（D11 重点）
- **多工作表**：native 与 LibreOffice 的 **CSV 导出都只输出第一张表**（“销售数据”）；LO 的 HTML 导出包含 2 张可见表（2 个 `<table>`、含“第二表内容/跨表数据”），**隐藏表“隐藏表”不导出**；预览只读 sheet1（`extractXlsxToRows` 固定 `sheet1.xml`），无切换 UI。
- **日期格式**：LO 正确应用 `numFmt`（CSV 输出 `2025/1/21`），**native 输出原始序列号 `45678`**；预览同样显示 `45678`（截图 15）——因为 `extractXlsxToRows` 只取 `<v>`，完全不看样式/numFmt。
- **合并单元格**：LO CSV 用 `季度销售汇总,,,` 保留列位；native 只输出 `季度销售汇总`（丢掉空列），列结构错位。
- **公式**：两者都读缓存值（270/570 正确），公式本身在 CSV/预览中不可见（预期）。
- xlsx→pdf：LO 3 页（逐表分页），native 1 页（仅首表）；LO 的窄列数字渲染为 `###`（fixture 列宽所致，非缺陷）。
- 截图：`18-fidelity-xlsx-pdf-native-vs-lo.png`、`15-xlsx-preview-first-sheet-only.png`。

### 3.3 pptx
- pptx→pdf：LO 4 页（标题页 + 3 内容页，含图片/表格/代码，备注不打印）；native 5 页（把 `--- Slide N ---` 文本按 QTextDocument 分页，无图片/表格样式）。
- pptx→html：LO 32 KB，含 2 个 `<img>`（其中 data URI），版式近似；native 843 B，4 个 `<div class="slide">`，纯文本、无图无表无备注。
- pptx→txt：native 6/7（备注文字未被 `extractPptxToHtmlAndText` 读取；“备注”关键词未命中；slides.xml 中 notes 单独在 notesSlides）。

### 3.4 odt/ods/odp
- `odt→docx`：Pandoc 与 LO 都保留 3 图、1 表、标题样式（pStyle 25/27）；native 仅 2.9 KB 纯文本，无图/表/标题样式。
- `odt→html`：Pandoc 7/7（图片 `media/...` 悬空）；LO 6/7（图片引用为同级 PNG 但文件未复制，见 DOCE3-07）。
- `ods/odp`：与 xlsx/pptx 同源（LO 派生），未单独跑矩阵；ods→csv 与 xlsx 行为一致（首表）。

### 3.5 rtf（D10 重点）
| 引擎 | 输出 | 关键词 |
|---|---|---|
| LibreOffice | docx 6.6 KB，中文正常、表格/图片保留 | **5/5** |
| Pandoc（auto 默认选中） | docx 11.8 KB，文本为 `ÖÐÎÄ RTF ±êÌâ …`（GBK 字节按 Latin-1 解码） | **0/5** |
| Native | docx 1.1 KB / txt，同样 Latin-1 乱码（`QChar` 直转单字节，D10） | **0/5** |

- 截图 `19-fidelity-rtf-gbk-pandoc-vs-lo.png`。
- **默认 auto 的 `rtf→docx/html` 都选 Pandoc**，即本机“已安装 LibreOffice”的用户永远得到乱码；只有手动把优先级切到“优先 LibreOffice”才正常。这是本次最严重的默认路径缺陷（DOCE3-02）。

### 3.6 epub
- `epub→html`：Pandoc 输出结构正确（两章、表格、figure、脚注 ref），但图片 `src="images/pic.png"` **无文件**；native 输出完整 HTML 且图片内嵌 `data:image/png;base64,...`（5/5）。
- `epub→pdf`：**永远 native**（pandoc 不能直出 pdf；LO 不读 epub）→ 2 章压成 1 页，图片/分章丢失。
- `epub→docx`：Pandoc img1/tbl1；native 仅文本 1.2 KB。

### 3.7 md / html / csv / txt
- `md→html`：native 5/5（Qt `setMarkdown` 渲染，代码块/表格/图片 `![]()` 均正确，图片依赖同目录相对路径）；`md→docx`：Pandoc 5/5 tbl2（图片因缺 `--resource-path` 丢失，media=0），native 5/5 但**无表格/无图**（1.3 KB）。
- `md→pdf`：**只有 native**（2/5）：表格被拍平成多行、图片丢失、脚注标记“2”跑到文末、代码缩进丢失。
- `html→docx`：Pandoc 表格保留、图片丢失（相对路径），native 表格/列表/图片全丢。
- `html→pdf`：LO 4/5、2 页（样式较好）；native 1/5、1 页（纯文本流）。
- `csv→xlsx/html/md/json`：native 全对（含引号、逗号、换行、UTF-8 中文）。
- **GBK 文本**：`gbk_crlf.txt→md`（Pandoc）48 字拉丁乱码；`gbk_crlf.csv→md/xlsx`（native）U+FFFD 替换字符；两者 `ok=true`（DOCE3-13）。
- `big.txt` 6.4 MB→docx（Pandoc）1.36 MB 成功、→md 6.42 MB 成功；未见超时。

### 3.8 pdf
- `pdf→txt`：native 用 `pdftotext` 优先，4/4（含页眉页脚/脚注文本，因为 PDF 里都有）；中文正常。
- `pdf→docx`：LO（`--infilter=writer_pdf_import`）把每个文本 run 变成绝对定位文本框（93 个 `<w:drawing>`，`mc:AlternateContent` Choice/Fallback 各一份文本），视觉近似但**不可编辑流**；native 只输出纯文本 1.5 KB，无图、无版面。
- `pdf→html`：LO 2 KB 纯文本式 `<pre>`；native 同样 `<pre>`。
- `scanned.pdf`（纯图）：→txt ✗（无文本层，报 `no export filter`）；→docx 经 LO 成功（图片嵌入，1 个 media）。
- `encrypted.pdf`：预览空白（截图 16，无“加密”提示）；→txt/docx ✗，报英文 LO 错误。
- 预览大 PDF：本机 rich_lo.pdf（2 页）渲染 <300 ms；未构造超大 PDF（见未覆盖）。

---

## 4. 错误与边界（强制故障注入）

用假可执行文件（`/tmp/ffchan-r3-doceng/fakes/*`）通过 `setManualEnginePath()` 注入，全部走真实 `convertDocument()`：

| 场景 | 结果 | 证据 |
|---|---|---|
| Pandoc 退出码 0、不写文件、**目标已存在旧文件** | `ok=true, engine=Pandoc`，目标仍是旧内容 `SENTINEL-OLD-CONTENT`（20 B） | **DOCE3-01** |
| Pandoc 退出码 0、写 0 字节 | `ok=true, engine=Pandoc, size=0`（“转换完成 · Pandoc”） | DOCE3-01 |
| Pandoc 写 23 字节垃圾文本到 .docx | `ok=true, engine=Pandoc, size=23` | DOCE3-01 |
| Pandoc SEGV 崩溃 | 静默回退 native，`ok=true`，`log` 为空（无任何崩溃记录） | DOCE3-10 |
| Pandoc `sleep 300` | 阻塞 **30 031 ms** 后回退 native，`ok=true`；期间子进程未 kill（QProcess 析构才 kill） | DOCE3-09 |
| LibreOffice 退出 0、无输出（目标已存在） | `ok=true`（回退 native 覆盖为 34 489 B PDF），`log="[LibreOffice] LibreOffice 未生成预期输出文件"` | 行为正确（有 trace） |
| LibreOffice 写 21 字节 `GARBAGE-PDF-NOT-REAL` | `ok=true, engine=LibreOffice`，目标 21 B | **DOCE3-01** |
| LibreOffice 写 16 字节 `%PDF-1.4\npartial` | `ok=true, engine=LibreOffice` | **DOCE3-01** |
| LibreOffice `sleep 300` | 阻塞 **60 076 ms** 后回退 native，`ok=true` | DOCE3-09 |
| 手动引擎路径 = 目录 | `hasPandoc/hasLibreOffice=true`（检测“已就绪”），转换静默回退 native | **DOCE3-15** |
| 输出目录不存在（md→docx，无 pandoc） | `ok=false`，提示“暂不支持从 .md 直接转换到 .docx”（误报） | **DOCE3-11** |
| 输出目录不存在（md→pdf，有 LO） | `ok=false`，“无法移动到目标输出路径”（LO 已成功但复制失败） | 可接受，但暴露内部阶段 |
| 输出路径含空格/中文/emoji/超长（>200 字）/不存在子目录 | 均成功（Pandoc 会自动创建父目录） | 无缺陷 |
| 输出 == 输入（.docx→.docx，LO） | `ok=true`，源文件被替换为 LO 重排版（9 113→16 429 B），无备份/警告 | **DOCE3-16** |
| 输出 == 输入（.md→.md） | native no-op，`ok=true`（文件不变） | 与上同族 |
| 损坏 docx（`document.xml` 截断一半） | →txt/html/pdf `ok=true`，仅 3/12 关键词，**静默截断** | **DOCE3-12**（D12） |
| 非法 XML（裸 `&`、`\x01` 控制字符） | →html `ok=true` 275 字；→txt `ok=true` 但 **0 字节** | DOCE3-12 |
| 伪造 ZIP uncompressed size = 1.5 GB（D1） | 2 GB 地址空间限制下 `std::bad_alloc` → **SIGABRT（rc=134，core dumped）** | P0 已复现（受限） |
| 纯文本冒充 .docx（`fake.docx`） | LO 当纯文本导入，`ok=true` 产出 html/pdf | 无输入校验（与 DOCE3-01 同族） |
| 空/损坏 docx 预览 | 预览区空白（仅文件徽标），无错误提示 | DOCE3-17 |
| 加密 PDF 预览 | 同上（空白，无“加密”提示） | DOCE3-17 |

### 4.1 LibreOffice 并发 / profile（D4 实测）

| 轮次 | 场景 | 结果 |
|---|---|---|
| 1 | 3 进程并发（docx→pdf / docx→txt / docx→html），共享 `HOME`（同一 LO profile） | 全部 ok；LO 分别 1 019 / 1 852 ms，HTML 走 Pandoc |
| 2 | 2 进程并发 docx→pdf，同一 profile | q1 `LibreOffice`（2 页/4 图）；**q2 `Native`（1 页/0 图），log 为空** —— 同输入不同产物，静默保真降级 |
| 3 | 先起驻留 soffice 再转换（profile 路径参数写错，实际未同 profile） | 均 ok，358/596 ms（不作为结论） |

结论：**`tryLibreOfficeConvert` 未加 `-env:UserInstallation`，也没有串行化/重试**。并发或用户已开 LO 时，失败以“空 stderr + QProcess 非 0/超时”形式出现，`errorOut` 为空 → `traceLog` 不记录 → 用户只看到 native 结果。建议按任务分配临时 profile（`-env:UserInstallation=file://<tmp>/lo_<id>`）并对“LO 无输出”做一次重试。

### 4.2 Lead 提出的 `w:tblHeader` 挂起交叉验证（未复现）

- 构造：`tblheader.docx` = rich.docx 首行加 `<w:trPr><w:tblHeader/></w:trPr>`；`pandoc_table.docx` = pandoc 3.11 由 rich.md 生成（首行确实含 `<w:tblHeader w:val="on" />`）。
- 直接 LO：`soffice --headless -env:UserInstallation=file:///tmp/.../lo_profile_cli --convert-to txt` → `tblheader.docx` **594 ms 成功**；`pandoc_table.docx` **521 ms 成功**（输出 445 B，中文正常）。
- FFChan 探针：`tblheader.docx → txt`（auto）→ `engine=LibreOffice, elapsed=594 ms, ok=true`。
- **结论：本机（LO 26.8.3.1）未复现 tblHeader 导致 txt 导出挂起。** 现场观察到的“LO 99.7% CPU + 60 s”更符合 **profile 冲突/锁竞争**（ctest 与其它 LO 实例共享默认 HOME profile）——与 §4.1 的 q2 静默降级同源。建议 Lead 把该条改为“LO 无隔离导致偶发挂起（并发/已开实例）”，并附本次 q2 证据。
- 另：现场 `ps` 可见 `soffice.bin <defunct>`（父进程已退出，27 分钟僵尸），说明历史挂起进程确实未被 kill/回收。

### 4.3 临时文件与预览（D14 实测）

- 仅预览操作（docx 富预览、xlsx、PDF）后：`/tmp/ffchan_pdf_preview_*.png` **7 个**、`TMPDIR` 下 **4 个**，合计约 1.3 MB，**应用退出后仍残留**（`previewDocument` 只负责写，无清理；`m_previewTempPdfs` 只清 PDF 不清理 PNG）。
- `.ffchan-tmp` 总占用 31 MB（含其它测试的 codec matrix 产物，未细分）。
- 富预览的 xlsx 只能看到首表（截图 15）；pdf 预览按页渲染 PNG（`ffchan_pdf_preview_<hash>_<idx>.png`，32 位 qHash 有碰撞风险）。

---

## 5. 新增问题表（DOCE3）

> 级别沿用本轮 P0-P3。复现命令模板：`cd /tmp/ffchan-r3-doceng && ./run_cfg.sh {full|lo|pd|none}` / `./run_adv2.sh` / 探针单任务见 §7。

### DOCE3-01 [P1] 引擎输出“存在即成功”，不校验大小/格式，陈旧输出会被当成新结果
- 位置：`DocumentService.cpp:3269-3280`（Pandoc：`QFileInfo::exists(outPath)`）、`:3311-3323`（LO：临时目录里出现同名文件后 `QFile::remove(outPath); QFile::copy(...)`）。
- 复现（真实转换）：
  1. 预置 `stale.docx` 内容 `SENTINEL-OLD-CONTENT`；把 `doc/libreoffice-path` 清空、`doc/pandoc-path` 指向“exit 0 且不写文件”的脚本；`rich.md→stale.docx` → `ok=true, engine=Pandoc`，文件仍是 20 B 旧内容。
  2. 假 pandoc 写 0 字节 / 23 字节垃圾 → 均 `ok=true`。
  3. 假 soffice 写 21 字节 `GARBAGE-PDF-NOT-REAL` / 16 字节 `%PDF-1.4 partial` → `ok=true, engine=LibreOffice`，并被复制到目标。
- 影响：用户/下游拿到损坏文件却看到“转换完成”；Pandoc 场景下旧文件还被误当成新产物（比 D6 的“覆盖”更隐蔽）。
- 建议：写入前删除目标（或写临时文件 + rename），转换后校验魔数/最小体积/可解析性（zip 头、`%PDF`、`<html`），失败时删除并报错。

### DOCE3-02 [P1] 默认 auto 把富文本对交给 Pandoc，GBK 中文 RTF 必乱码；LO 可用却不被尝试
- 位置：`convertDocument` auto 链 `:4090-4096`、`pandocRichPair` `:3941-3947`。
- 证据：`rtf→docx` auto/pandoc 优先级 = Pandoc，关键词 **0/5**（`ÖÐÎÄ RTF ±êÌâ`），`rtf→html` 0/5；同一文件 `--prio libreoffice` = **5/5**（截图 19）。rtf→pdf/txt 因 outExt 不在 pandocFriendly 而幸运走 LO。
- 影响：所有中文 RTF 用户在默认设置下得到乱码 docx/html，且提示“转换完成 · Pandoc”。
- 建议：把 `rtf` 从 `pandocFriendly` 移除（Pandoc RTF reader 不认 `\ansicpg936`）；或在 auto 中把 `docx/odt/rtf` 目标优先交给 LO。

### DOCE3-03 [P1] Pandoc 不落地外部资源：docx/epub→html 图片断链、md/html→docx 图片静默丢失
- 位置：`tryPandocConvert` `:3269-3280` 仅 `pandoc in -o out`，无 `--extract-media`/`--resource-path`/`--embed-resources`。
- 证据：`docx→html`（auto=Pandoc）输出 `<img src="media/img_red.png">`，目录内无 `media/`；`epub→html` 输出 `<img src="images/pic.png">` 无文件；`md→docx`/`html→docx` 的 `word/media` 为空（media=0），LO 同任务 media=3。
- 影响：默认 `docx→html` 就是 Pandoc，用户拿到的 HTML 图片全部破图；`md→docx` 丢图。
- 建议：`--extract-media=<outdir>/<base>_files` 或 `--embed-resources --standalone`；对 docx 目标使用 `--resource-path=<input dir>`。

### DOCE3-04 [P1] LibreOffice 无 user profile 隔离/无串行化，并发或已开实例时静默降级 native
- 位置：`tryLibreOfficeConvert` `:3282-3324`（参数无 `-env:UserInstallation`）。
- 证据：2 并发 `docx→pdf`（同一 `HOME`）：q1 = LO（2 页/4 图/154 KB），q2 = Native（1 页/0 图/34 KB），`log` 为空；3 并发时 LO 任务耗时 1.0–1.9 s 全部成功（竞争时好时坏）。
- 影响：同一文件同一设置，产出保真度随机；用户已开 LibreOffice 时同样触发（D4）。
- 建议：每次转换分配独立临时 profile 目录（结束后清理），并对“未生成预期文件”重试一次；失败原因写入 `log`。

### DOCE3-05 [P1] docx→pdf 无外部引擎时静默降级 native，且 DocumentsPage 不给缺失引擎提示
- 位置：`missingEngineFor` `:2456-2470` 只在 `officeOutOnly / pdfToEditableOffice / legacyNeedsOffice` 时返回 `office`；`docx→pdf` 不满足。
- 证据：native-only 实例载入 rich.docx 选 PDF，页面无提示条（截图 09）；同页选 OTT 才出现提示（截图 11）。native 结果丢页眉/页脚/页码/脚注/图片/分页/列表编号（kw 5/12、1 页、0 图），LO 11/12、2 页、4 图。
- 影响：最常见转换路径在无引擎机器上“看起来成功”，实际文档严重走样。
- 建议：对 pdf 目标也返回“office”提示（并可选“安装 LibreOffice / 使用内置引擎（会丢失页眉页脚与图片）”）。

### DOCE3-18 [P1] native OOXML 读取器用 `attributes().value("val")` 读带前缀属性，标题/颜色/字号/对齐/图片全部丢失
- 位置：`DocumentService.cpp:815`（`pStyle w:val`）、`:825`（`jc w:val`）、`:839`（`b/i/u/strike/color/sz w:val`）、`:869`（`a:blip r:embed`）。
- 根因：Qt 的 `QXmlStreamAttributes::value(QString)` 按**限定名**匹配，`value("val")` 对 `<w:pStyle w:val="Heading1"/>` 返回空、`value("w:val")` 才返回 `Heading1`。已用 20 行独立 Qt 程序验证（`/tmp/ffchan-r3-doceng/probe/attr_test.cpp`）：
  ```
  start pStyle | value(val)='' value(w:val)='Heading1'
  start color  | value(val)='' value(w:val)='C00000'
  start blip   | value(embed)='' value(r:embed)='rId5'
  ```
- 证据（`rich.docx` 内含 3 张 `word/media/*`、`<w:pStyle w:val="Heading1">`、`<w:color w:val="C00000">`、`<w:jc w:val="center">`）：
  - native docx→html：输出 `<p><b>中文标题一</b></p>`（**无 h1/h2**）、`<img>` 数量 **0**（`includeImages=true` 形同虚设）、红色文字无 `color:`、居中/右对齐无 `text-align`；
  - native docx→pdf：0 图、无标题层级、页面 1 页；
  - 关键词命中 9/12（html）、5/12（pdf），丢的正是“标题层级/图片/页眉页脚/脚注/分页”这类依赖属性或部件的项。
- **A/B 因果证明**：把同一 `rich.docx` 的 `w:val=`/`r:embed=` 全部改成无前缀 `val=`/`embed=`（已不符合 OOXML，但正好匹配 `value("val")`/`value("embed")`）后，native `docx→html` 从 **0 个 `<h1>` / 0 个 `<img>`** 变为 **1 个 `<h1>` / 3 个 `<img>`（3 个 data URI）**；其余逻辑不变。
- 影响：设置页宣称的“内置库 · OOXML/ODF/PDF/EPUB/CSV/MD”在 docx 上只能拿到纯文本+粗斜体；所有 Word 文档走 native（无 LO 或 LO 失败回退）都会静默丢掉图片与样式。
- 建议：统一改为 `value("w:val")`（或遍历 `attributes()` 比较 `name()`），并对 `r:embed`/`r:id` 用限定名；加一个“带图片/标题的 docx→html”单测断言 `<h1>` 与 `<img>` 存在。

### DOCE3-06 [P2] `md→pdf`/`epub→pdf` 永远走 native，装了 LO/Pandoc 也不改善
- 证据：4 种环境 + 4 种优先级全部 `Native`；md→pdf 关键词 2/5（表格拍平、图片丢失、脚注错位）；epub→pdf 两章压 1 页。
- 建议：有 Pandoc 时允许 `md→html→LO→pdf`（或 `--pdf-engine` 不可用时用 LO 打印 HTML）；epub 同理。

### DOCE3-07 [P2] xlsx 多工作表在 CSV/预览路径必丢；预览/ native 不应用日期格式
- 证据：`multi.xlsx`（3 表）→CSV：LO 与 native 均只有“销售数据”；LO HTML 有 2 表但隐藏表不导出；预览只首表且日期显示 `45678`（截图 15）；LO CSV 日期 `2025/1/21`，native `45678`。
- 建议：CSV 导出按 sheet 拆文件（或在文件名加 sheet 名）；预览增加 sheet 切换；至少把 numFmt 日期/百分比做出来。

### DOCE3-08 [P2] 引擎错误原样透传英文 stderr 到中文 UI，且无本地化/建议
- 证据：空 docx/加密 PDF → `Error: source file could not be loaded`（截图 14）；扫描版 PDF→txt → `Error: no export filter for .../scanned.txt`。均为 LibreOffice 原始 stderr。
- 建议：映射常见错误（无法打开/加密/无导出过滤器/未生成输出）到 i18n 文案，并附“文件可能损坏/已加密/该 PDF 无文本层”。

### DOCE3-09 [P2] 引擎 hang 无 kill、无进度、无回退提示，主线程冻结 30–60 s
- 证据：假 pandoc `sleep 300` → 阻塞 30 031 ms；假 soffice → 60 076 ms；两者最终 `ok=true`（换引擎），期间 UI 无任何提示（`waitForFinished` 在 GUI 线程同步执行）。
- 另外：超时后并未主动 kill（探针退出才由 QProcess 析构回收；GUI 中若线程继续，孤儿进程会驻留，现场已见 `soffice.bin <defunct>`）。
- 建议：`waitForFinished` 超时后 `kill()+waitForFinished(1s)`，并把“引擎超时，已切换内置引擎”写进 message/log；长任务移出 GUI 线程。

### DOCE3-10 [P2] 引擎崩溃静默：pandoc SEGV 无 log、无提示
- 证据：假 pandoc `kill -SEGV $$` → 回退 native，`ok=true`，`log` 为空（`errorOut` 为空字符串时不写 traceLog）。
- 建议：记录退出状态（`CrashExit`/exitCode/signal）到 log 与任务详情。

### DOCE3-11 [P2] 输出路径写失败被误报为“格式不支持”
- 复现：输出目录不存在且无 Pandoc 时 `md→docx` / `md→pdf` → `ok=false`，message = “暂不支持从 .md 直接转换到 .docx/.pdf”；真实原因是 `writeAllText`/`writeMinimalDocx` 打开失败（errorOut 为空）。
- 建议：native 写失败时返回明确错误（无法写入目标路径/权限/目录不存在）。

### DOCE3-12 [P2] 畸形 XML 静默截断并报成功（D12 实证）
- 证据：`trunc_docx.docx`（document.xml 截半）→txt/html/pdf 均 `ok=true`，关键词 3/12；`badxml_docx.docx`（裸 `&`+控制字符）→html ok 275 字，→txt `ok=true` 但 **0 字节**。
- 建议：`QXmlStreamReader::hasError()` 检查 + 失败即报错；0 字节输出统一判失败（与 DOCE3-01 合并修）。

### DOCE3-13 [P2] 源文本/CSV 无编码探测，GBK 全部乱码且报成功
- 证据：`gbk_crlf.txt→md`（Pandoc）48 字拉丁乱码；`gbk_crlf.csv→md/xlsx`（native）U+FFFD；对比同内容 UTF-8 正常。RTF 的 D10 在 native 同样复现（0/5）。
- 建议：检测 BOM/UTF-8 有效性，失败时用 `QTextCodec`/`QStringDecoder("GB18030")` 回退；CSV/TXT 至少给出“编码可能不是 UTF-8”的警告。

### DOCE3-14 [P2] PDF→DOCX 结构必然破坏（LO 逐 run 绝对定位；native 仅纯文本）
- 证据：`rich_lo.pdf→docx` 17.7 KB、93 个 `<w:drawing>`、每个文本 run 一个文本框（`mc:AlternateContent` 双份），段落/表格/标题层级全丢；native 1.5 KB 纯文本、无图。视觉近似但不可编辑。
- 建议：在 UI 明确“PDF→Word 仅还原版面/文本，不还原可编辑结构”；优先提供“PDF→文本/Markdown”。

### DOCE3-15 [P3] 手动引擎路径只 `exists()`，目录/普通文件也显示“已就绪”（D29）
- 证据（探针）：`setManualEnginePath("pandoc", <dir>)` 后 `hasPandoc=true, pandocPath=<dir>`，转换静默回退 native；`setManualEnginePath("libreoffice", <dir>)` 同理（GUI：`hasLibreOffice` 只由该路径是否非空决定，状态行会显示 `● LibreOffice`）。
- 建议：`isFile() && isExecutable()`（Windows 用扩展名/MZ 头），GUI 显示“路径无效”。

### DOCE3-16 [P3] `output == input` 无拒绝：docx→docx 会替换源文件
- 证据：`out/adv2/same.docx` 源 9 113 B → 转换后 16 429 B（LO 重排），`ok=true`，无备份/提示；native `.md→.md` no-op 但同样报成功。
- 建议：与 TaskQueueManager 一致，拒绝 `output == input`（或先写临时文件再原子替换并保留 `.bak`）。

### DOCE3-17 [P3] 预览临时 PNG 不清理；空/加密 PDF 预览无提示
- 证据：11 个 `ffchan_pdf_preview_*.png` 残留（/tmp 7 + TMPDIR 4，~1.3 MB）；加密 PDF/空 docx 预览空白（截图 13/16）无“无法预览/已加密”文案；富预览 xlsx 仅首表。
- 建议：预览图写到 `QTemporaryDir` 或用 `image://` provider 内存返回；空白预览时展示明确原因。

---

## 6. D1–D30 中与引擎相关项的状态

| 编号 | 状态 | 本轮证据 |
|---|---|---|
| D1 P0 ZipMini 越界/内存炸弹 | **仍存在并已受限复现** | 伪造 1.5 GB uncompSize 的 docx 在 2 GB 限制下 `std::bad_alloc`→SIGABRT（rc=134）；代码 `ZipMini.h:75-90` 用 header 值分配且接受 `Z_OK`（非 `Z_STREAM_END`） |
| D2 zip bomb 总量无上限 | 仍存在（静态） | `readAllEntries` 整包 `readAll()` + 每 entry 按 header 分配；未构造真 bomb（避免 OOM） |
| D3 xlsx 列号无上限 | 未复现 | fixture 列数小；`colLettersToZeroBased` 无上限（静态） |
| D4 LO profile 未隔离 | **实测成立（升级为 P1 级证据）** | §4.1 q2 并发静默降级 native、log 为空 |
| D5 富预览线程池裸 `this` | 未触发 | 退出时机难稳定复现（静态仍成立） |
| D6 输出非原子 | 仍存在 | LO 路径 `QFile::remove(outPath)` 再 copy（`:3318-3322`）；`writeAllText` 直接截断写；另见 DOCE3-01 陈旧输出 |
| D7 安装进程失败无处理 | 未触发 | 未实际点击“一键安装”（避免联网/改系统） |
| D8/D9 图片/长 PDF 内存预算 | 未测 | 本轮不涉及大图导出 |
| D10 RTF GBK 乱码 | **native 与 Pandoc 双重复现** | native 0/5、Pandoc 0/5、LO 5/5（§3.5） |
| D11 xlsx 仅首表 | **复现（native + LO CSV）** | §3.2；预览也仅首表 |
| D12 XML 无 hasError | **复现** | §5 DOCE3-12（截断/非法 XML 均 ok） |
| D13 EPUB→HTML 原样透传 | native 仍透传（data URI 图片），未做净化 | 本轮确认 native HTML 含原始 style/内容；未构造 `<script>` 用例 |
| D14 预览临时文件不清理 | **复现并量化** | 11 个 PNG 残留（§4.3） |
| D15 文本整文件 readAll | 未测 | big.txt 6.4 MB 成功，未做超大（GB 级） |
| D16 PDF 生成仅看存在/非空 | 与 DOCE3-01 同族 | 假引擎 16 字节 PDF 被当成功 |
| D17 长图拼接分配失败 | 未测 | 未做文档→长图 |
| D18 detectEngines 启动扫描 | 静态成立 | Wine 前缀扫描 24 MB×2 文件；本机无前缀，未量化启动耗时 |
| D19 安装脚本单引号拼接 | 未触发 | 未走安装 |
| D20/D21/D22/D23 图片导出相关 | 不属本轮 | — |
| D24 控制字符 | **复现** | `badxml_docx.docx` 控制字符 → 0 字节输出仍 ok（DOCE3-12） |
| D25 CSV/JSON 边界 | 部分验证 | CSV 引号/逗号/换行往返正确；JSON 4/4 |
| D26 native 重复分支 | 静态 | 未进一步 |
| D27 ZipMini 写无 UTF-8 标志 | 静态 | 生成 docx 用 ASCII 路径，未触发 |
| D29 手动路径仅 exists() | **复现** | §1.4 / DOCE3-15 |
| D30 图片尺寸校验 | 不属本轮 | — |

---

## 7. 复现方法与脚本索引（均在 /tmp，可重跑）

1. 探针：`/tmp/ffchan-r3-doceng/probe/probe.cpp`，`probe/compile.sh`（从 `build-tests` 的 `ninja -t commands tst_document_service` 提取编译参数改造，去 `-MD/-MT/-MF`）、`probe/link.sh`（链接 `build-tests/src/libffchan_core.a`，不重建仓库）。
2. 引擎环境：`/tmp/ffchan-r3-doceng/shim/{full,lo,pd,none}`，`run_cfg.sh <variant>`、`run_prio.sh jobs_prio.json results_prio.json logs_prio.txt`、`run_adv2.sh`。
3. 素材：`/tmp/ffchan-r3-doceng/gen_fixtures.py`（raw OOXML docx/xlsx、GBK RTF、EPUB、pandoc pptx、LO 派生 odt/ods/odp/pdf、qpdf 加密、截断/非法 XML/伪造 ZIP）。
4. 任务集：`gen_jobs.py` → `jobs_{full,lo,pd,none,prio,adv,adv2}.json`；结果 `results_*.json`（含 `engine/ok/message/log/elapsedMs/metrics` 与每任务 `engines` 快照）。
5. 单任务示例：
   ```
   env -u DBUS_SESSION_BUS_ADDRESS HOME=/tmp/ffchan-r3-doceng/home QT_QPA_PLATFORM=offscreen \
     FFCHAN_CONFIG_DIR=/tmp/ffchan-r3-doceng/cfg_x TMPDIR=/media/Coding/.ffchan-tmp \
     PATH=/tmp/ffchan-r3-doceng/shim/full \
     ./probe/probe --in fixtures/rich.docx --target out/x.pdf --prio auto
   ```
6. 并发：`conc_test.sh`（3 并发、2 并发、驻留 soffice 三组）。

## 8. 截图与产物索引（`.agents/round3/screenshots/docs-engines/`，20 张）

| 文件 | 内容 |
|---|---|
| `00-home-dashboard.png` | 首屏（Xvfb :105，1180×730） |
| `01-documents-page.png` | 办公文档页（未载入文件） |
| `02-docx-rich-preview-libreoffice.png` | rich.docx 富预览（LO→PDF→页面位图，1/2 页） |
| `03-converting-state.png` | 转换中状态 |
| `04-queue-docx-pdf-completed-libreoffice.png` | 队列：`rich.docx → PDF · 已完成 · 转换完成 · LibreOffice`（引擎可见） |
| `05-doc-engine-wizard-top.png` | 文档引擎安装向导（Wine/WPS 段） |
| `06-wizard-libreoffice-pandoc-ready.png` | 向导：LibreOffice `/usr/bin/soffice`、Pandoc `/usr/bin/pandoc` 均“已就绪” |
| `07-settings-engine-status-card.png` | 设置→文档转换引擎状态行 + 优先级下拉 + 重新检测/安装向导 |
| `08-engine-priority-changed-linux-wps.png` | 优先级改为“优先 Linux 原生 WPS”并持久化（随后改回 auto） |
| `09-native-only-docx-preview.png` | native-only 环境：docx 预览为纯文本（无图/页眉/脚注），docx→PDF 无缺失引擎提示 |
| `10-more-target-formats.png` | “更多格式 (+16)”全部展开（DOCM/DOTX/ODT/ODP/WPS/OFD/RTF/EPUB/RST/TEX…） |
| `11-missing-engine-hint.png` | 选 OTT 时出现“当前格式需要 LibreOffice 或 Office / WPS 引擎支持” |
| `12-native-only-convert-fail.png` | native-only 转 OTT：失败行“暂不支持从 .docx 直接转换到 .ott” |
| `13-corrupt-docx-loaded-blank-preview.png` | 空 docx 载入：预览空白（无提示） |
| `14-corrupt-docx-convert-error.png` | 失败行透传英文 `Error: source file could not be loaded` |
| `15-xlsx-preview-first-sheet-only.png` | 多表 xlsx 预览：仅“销售数据”首表，日期显示 `45678` |
| `16-encrypted-pdf-preview-blank.png` | 加密 PDF 预览空白（无“已加密”提示） |
| `17-fidelity-docx-pdf-native-vs-lo.png` | 左 native（1 页/0 图/无页眉页脚）vs 右 LO（2 页/4 图/页码/脚注） |
| `18-fidelity-xlsx-pdf-native-vs-lo.png` | 左 native 1 页仅首表 vs 右 LO 3 页分表 |
| `19-fidelity-rtf-gbk-pandoc-vs-lo.png` | Pandoc 乱码（0/5）vs LibreOffice 正常（5/5） |

## 9. 未覆盖 / 局限

- 未测真实 WPS/Wine/COM 转换（Linux WPS 缺 pywpsrpc；无 Wine 前缀；非 Windows），仅验证检测与优先级分支；未点击“一键安装”（避免联网/改系统）。
- 未构造超大 PDF（>1000 页）测预览冻结/内存；未测文档→长图（D9/D17）。
- 未做像素级 diff（只用 PDF 页面并排 + 关键词/页数/图片数/表格结构等客观指标）。
- 未测 zip bomb 真爆炸（仅 D1 受限复现、D2 静态）；未测 GB 级文本（D15）。
- 未复核 DOCE3-09 在 GUI 线程中是否真的冻结 UI（探针为同步调用，GUI 走同一 `convertDocument`，推断成立但未录屏计时）。
- 未提交任何代码/测试；所有产物在 `/tmp/ffchan-r3-doceng`，仓库仅新增本报告与截图。
- GUI 向导/ComboBox 的弹出层在 Xvfb 下为独立 Qt Popup 窗口，`xdotool` 点击命不中其中控件（滚轮可命中）；涉及“弹窗内点击”的用例（改引擎路径、选择路径按钮）未做 GUI 实证，改用探针验证。
