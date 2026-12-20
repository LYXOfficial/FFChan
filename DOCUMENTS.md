# FFChan 办公文档格式与转换引擎说明

> 这份文档用尽量通俗的语言说明 FFChan 的「办公文档」工作台支持哪些文件格式、内置与外部转换引擎如何配合、OFD / PDF / 导出图片功能怎么工作，以及遇到超大文档、扫描件或老旧格式时软件会自动帮你做什么处理。
>
> 如果你想了解软件整体怎么用，请看使用手册 [MANUAL.md](./MANUAL.md)；音视频格式与编码支持请看 [CODECS.md](./CODECS.md)。

---

## 一、一分钟看懂：内置引擎和外部引擎有什么区别？

办公文档不像音视频那样只有“解码再编码”一条路。同样是把 `.docx` 转成 `.pdf` 或 `.txt`，不同的需求适合完全不同的工具：

- **内置零依赖引擎（Native）**：FFChan 自带的纯 C++ 解析与生成引擎，**不装任何第三方办公软件也能直接用**。它擅长：
  - 纯文本、Markdown、HTML、CSV/TSV、JSON、YAML 的互转与表格转换；
  - 从 `.docx` / `.pptx` / `.xlsx` / `.odt` / `.odp` / `.epub` / `.mobi` / `.azw` / `.azw3` / `.pdf` / `.xps` 快速提取文字或数据；
  - **国标 OFD（GB/T 33190）的原生解析、版式渲染与导出**（无需外挂阅读器）。
- **外部版式引擎（Office / WPS / LibreOffice）**：负责**高保真还原排版、字体、页眉页脚、图表与复杂公式**。当你把 Word / PPT / Excel 转成 PDF，或者在 `.doc` / `.xls` / `.ppt` / `.wps` 等老旧二进制格式之间互转时，FFChan 会自动调用本机已安装的 Microsoft Office、WPS Office 或 LibreOffice。
- **标记语言引擎（Pandoc）**：专精富文本与学术/技术标记语言互转（如 Markdown ↔ DOCX / EPUB / LaTeX / reStructuredText / Org / AsciiDoc）。

> **小提示**：FFChan 启动时会自动扫描本机可用的外部引擎，并在「设置」里常显所有引擎的就绪状态。**即使一个外部引擎都没装，内置引擎依然可用**；只有当目标组合确实需要外部引擎才能保真时，界面才会提示你缺少哪个组件。

---

## 二、不知道怎么配？常见场景直接抄作业

| 你想干什么 | 推荐输出格式 | 实际主力引擎 | 说明 |
|---|---|---|---|
| **Word / PPT / Excel 高保真转 PDF** | `.pdf` | Office / WPS / LibreOffice | 保留原始排版、页码与图表；若未装任何外部办公套件，界面会提示安装。 |
| **文档导出为图片或长图发微信** | `.png` / `.jpg` / `.webp` | PDF / OFD 渲染器 | PDF 与 OFD 直接渲染页面；其他办公文档会自动先转临时 PDF 再渲染出图，支持按页导出或网格拼长图。 |
| **电子发票 / 公文 OFD 转 PDF 或图片** | `.pdf` / `.png` / `.jpg` | 内置 OFD 引擎 | 全程原生解析渲染，**无需安装 WPS 或第三方 OFD 阅读器**；也可提取文字到 `.txt` / `.docx`。 |
| **有文字层的 PDF 提取文本或转 Word** | `.txt` / `.md` / `.docx` | 内置 PDF 引擎 / Office / LibreOffice | 转纯文本/Markdown 时优先走内置快速提取；转可编辑 `.docx` 建议配合 Office/WPS 或 LibreOffice。 |
| **扫描件 / 纯图片 PDF 转换** | `.png` / `.jpg` / `.docx` / `.html` 等 | PDF 渲染器（图像嵌入 / OFD·XPS 封包） | FFChan 会提前探测 PDF 是否含文本层：转 `.txt` / `.md` 等纯文本格式会直接拦截并提示先导图再 OCR；转 `docx` / `docm` / `dotx` / `dotm` / `doc` / `odt` / `ott` / `rtf` / `html` / `htm` 时，直接逐页渲染并以图片嵌入生成目标文档（不含可编辑文字）；转 `ofd` / `xps` 时走引擎链末端的整页图片封包（固定 200 DPI）。 |
| **Excel 多工作表提取为表格或数据** | `.csv` / `.json` / `.yaml` / `.md` | 内置表格引擎 | 内置引擎会**合并所有工作表**导出，避免部分外部引擎只导出第一个工作表导致丢数据。 |
| **Kindle 电子书转文档或图片** | `.docx` / `.epub` / `.pdf` / `.png` | 内置 Kindle 引擎（转 EPUB/LaTeX 等标记格式时再用 Pandoc） | 直接读取 `.mobi` / `.azw` / `.azw3` 的文字与插图，不需要装 Calibre；转可编辑 Word 时借用本机 LibreOffice/Office/WPS 保留版式。受 DRM 保护的文件会明确提示无法读取。 |
| **Markdown / LaTeX / EPUB 等互转** | `.docx` / `.epub` / `.tex` / `.html` | Pandoc（兜底内置 + Word 桥） | 装有 Pandoc 时保留标题、列表、代码块、引用等富文本结构；没装 Pandoc 时，会把内置解析出的 HTML 直接交给 LibreOffice / Word / WPS 导入（保留标题、列表、表格结构），不会只剩纯文字；Wine 下的 Word 导入不保留图片。 |

---

## 三、支持哪些文件格式？

### 3.1 支持识别的输入格式

| 类别 | 支持的扩展名 | 说明 |
|---|---|---|
| **现代 Word（OOXML）** | `docx` `docm` `dotx` `dotm` | 支持内置文本/结构提取与外部引擎高保真转换。 |
| **现代演示文稿（OOXML）** | `pptx` `pptm` `ppsx` `ppsm` `potx` `potm` `ppam` `sldx` `sldm` | 支持幻灯片文本与备注提取；转版式格式（PDF/图片）走外部办公引擎。 |
| **现代表格（OOXML）** | `xlsx` `xlsm` `xltx` `xltm` `xlam` | 支持多工作表读取与数据格式转换；转版式 PDF 走外部办公引擎。 |
| **老旧二进制与 WPS 格式** | `doc` `dot` `xls` `xlt` `xlsb` `ppt` `pps` `pot` `wps` `wpt` `et` `ett` `dps` `dpt` | 97-2003 二进制与金山 WPS 专用格式；除纯文本提取外，通常需外部办公引擎或 `xls2csv`。 |
| **开放文档格式（ODF）** | `odt` `ott` `fodt` `odp` `otp` `fodp` `ods` `ots` `fods` | LibreOffice / OpenOffice 标准格式（含扁平 XML 变体）。 |
| **固定版式与电子书** | `pdf` `ofd` `xps` `oxps` `epub` | PDF、国标 OFD、微软 XPS、EPUB 电子书。 |
| **Kindle 电子书** | `mobi` `azw` `azw3` | PalmDB 容器（MOBI6 / KF8）。内置解析，无需安装 Kindle 软件或 Calibre；受 DRM 保护的文件不支持。 |
| **标记语言与富文本** | `md` `markdown` `html` `htm` `rtf` `txt` `rst` `tex` `org` `adoc` `xml` | Markdown、网页、RTF、纯文本、reStructuredText、LaTeX、Org-mode、AsciiDoc、XML。 |
| **结构化数据** | `csv` `tsv` `json` `yaml` `yml` | 逗号/制表符分隔表、JSON、YAML。 |

### 3.2 不同输入可转出的目标格式速查

界面会根据你当前导入的文件类型自动过滤出**有意义且可转换的目标格式**，避免出现无效组合：

| 输入文件类型 | 可选输出目标格式 |
|---|---|
| **Word 类**（`.docx` / `.doc` / `.odt` / `.rtf` / `.wps` 等） | `pdf` `xps` `png` `jpg` `webp` `docx` `docm` `dotx` `dotm` `doc` `dot` `odt` `ott` `fodt` `wps` `wpt` `ofd` `rtf` `html` `md` `txt` `epub` `rst` `tex` |
| **演示文稿类**（`.pptx` / `.ppt` / `.odp` / `.dps` 等） | `pdf` `ofd` `xps` `png` `jpg` `webp` `pptx` `pptm` `ppsx` `ppsm` `potx` `potm` `ppt` `pps` `pot` `odp` `otp` `fodp` `dps` `dpt` `html` `txt` |
| **表格类**（`.xlsx` / `.xls` / `.xlsb` / `.ods` / `.et` 等） | `pdf` `ofd` `xps` `png` `jpg` `webp` `docx` `doc` `xlsx` `xlsm` `xltx` `xltm` `xlsb` `xls` `xlt` `ods` `ots` `fods` `et` `ett` `csv` `tsv` `html` `md` `txt` `json` `yaml` |
| **PDF** | `png` `jpg` `webp` `ofd` `xps` `docx` `docm` `dotx` `doc` `odt` `rtf` `html` `md` `txt`（不提供无意义的 PDF → PDF 原地转换） |
| **OFD** | `pdf` `png` `jpg` `webp` `docx` `doc` `rtf` `txt` `md` `html` `xps` |
| **XPS / OXPS** | `pdf` `ofd` `png` `jpg` `webp` `docx` `doc` `odt` `rtf` `html` `md` `txt` |
| **标记语言 / EPUB / XML** | `pdf` `ofd` `png` `jpg` `webp` `html` `md` `txt` `docx` `docm` `dotx` `doc` `odt` `rtf` `epub` `rst` `tex` `org` `adoc` |
| **Kindle 电子书**（`.mobi` / `.azw` / `.azw3`） | `pdf` `ofd` `png` `jpg` `webp` `html` `md` `txt` `docx` `docm` `dotx` `doc` `odt` `rtf` `epub` `rst` `tex` `org` `adoc` |
| **CSV / TSV** | `csv` `tsv` `json` `yaml` `md` `html` `docx` `doc` `pdf` `ofd` `png` `jpg` `webp` `txt` `xlsx` `xlsm` `xltx` `xlsb` `xls` `ods` |
| **JSON / YAML** | `json` `yaml` `csv` `md` `html` `pdf` `ofd` `png` `jpg` `webp` `txt` |

---

## 四、转换引擎有哪些？优先级与适用范围

### 4.1 六类文档转换引擎

| 引擎 | 运行平台 | 探测方式与说明 |
|---|---|---|
| **Windows Office / WPS COM** | Windows | 通过注册表探测 `Word` / `Excel` / `PowerPoint.Application`（Microsoft Office）或 `KWPS` / `KET` / `KWPP.Application`（WPS Office）。调用本机真实办公软件做高保真转换。 |
| **Linux 原生 WPS** | Linux | 调用 Linux 版 WPS Office 配合 `pywpsrpc` 自动化接口转换。设置页会明确区分「缺少 WPS」还是「缺 `pywpsrpc`」。 |
| **Wine Office / WPS** | Linux | 扫描 `~/.wine`、`$WINEPREFIX`、Bottles、PlayOnLinux 等前缀中的 Office/WPS。不仅检查程序与键名，还会**校验 `CLSID` 是否真正完成 COM 注册**，避免半残前缀触发 `CreateObject` 424 报错。 |
| **LibreOffice** | 全平台 | 按「设置手动路径 → 便携目录 → 系统 `PATH` / 默认安装路径」探测 `soffice` / `libreoffice`（支持 AppImage）。 |
| **Pandoc** | 全平台 | 按「设置手动路径 → 便携目录 → 系统 `PATH` / 默认安装路径」探测 `pandoc`。擅长富文本、电子书与学术标记语言互转。 |
| **内置引擎（Native）** | 全平台 | 随程序编译内置，零外部依赖。负责结构化数据、OFD 原生解析与渲染、XML/ZIP 文本与表格提取、Qt PDF 文本与页面渲染、XPS 写入等。 |

macOS 没有 Office / WPS 的自动化路径：LibreOffice 与 Pandoc 通过首次向导 / 设置里的 **「macOS 环境准备」** 卡片安装（Homebrew、LibreOffice 官方 DMG，或 Mac App Store 的付费版）。FFChan 会自动探测 Homebrew、`/Applications` 与 `PATH` 中的引擎。

### 4.2 页面渲染与辅助工具

- **PDF 页面渲染（导出图片 / 预览）**：
  - 若当前构建已链接 **`Qt6::Pdf`（PDFium）**，则**内置开箱即用，不需要安装任何外部工具**。
  - 未内置 Qt PDF 的构建（如部分系统发行版打包）会自动调用 **`pdftoppm`**（来自 `poppler` / `poppler-utils`），并在向导与设置中提供一键安装或命令复制；macOS 可用 `brew install poppler`。
- **PDF 文本提取**：优先使用 `pdftotext`（如果系统有装，可避免部分 PDF 生成器产生逐字断行问题），否则使用内置 `Qt6::Pdf` 提取。
- **XPS / OXPS 转换**：优先探测并使用 `xpstopdf` / `mutool` / `gxps` 将版式高保真转为 PDF（进而可导出图片、OFD 或 Word）；转 Word 类（`docx` / `doc` / `rtf`）时会先转 PDF 再交给 Word/WPS/LibreOffice 重排，没有这些引擎时才退回提取文字。若系统无这些工具，内置引擎仍可解析 `.fpage` 提取文本与 HTML。

### 4.3 引擎优先级怎么决定？

在「设置 → 文档引擎」中，你可以保持默认的 **`自动（auto）`**，也可以手动指定优先引擎（`office` / `linux-wps` / `wine-office` / `libreoffice` / `pandoc` / `native`）。无论选哪一种，前序引擎失败时都会按完整回退链继续尝试，并在任务日志里记录每一步失败原因。

在默认的 **`auto`** 模式下，FFChan 会做以下智能调度：

1. **纯结构化数据直通**：`csv` / `tsv` / `json` / `yaml` 之间互转，直接走内置引擎秒出结果。
2. **OFD 输入直通**：Office COM 和 LibreOffice 都打不开 OFD，因此 OFD 输入**直接走内置 OFD 引擎**，不会白等外部引擎超时；只有目标是 Word 类（`docx` / `doc` / `rtf`）且本机有重排引擎时，才「先原生转 PDF，再交给该引擎重排」。
3. **表格/文本提取优先走内置**：把 Excel/ODF 表格导出为 `csv` / `tsv` / `json` / `yaml` / `md` / `html` / `txt`，或把 Word/PPT/PDF 导出为纯文本类目标时，优先用内置引擎提取（速度更快，且多工作表 Excel 不会只导出一页）。
4. **其他常规转换顺序**：本机 Office/WPS（含 Linux WPS、Wine Office） → Pandoc（富文本对） → LibreOffice → 内置引擎兜底 → `Pandoc + HTML → PDF` 兜底 → 目标为 `ofd` / `xps` 时自动「先转临时 PDF 再封包」。

---

## 五、PDF、OFD 与导出图片功能

### 5.1 PDF 文本层探测（扫描件拦截与图片直出）

当你把 **PDF** 转为 `.txt` / `.md` / `.html` / `.htm` / `.docx` / `.docm` / `.dotx` / `.dotm` / `.doc` / `.odt` / `.ott` / `.rtf` 时，FFChan 会先探测 PDF 是否真的包含文本层（500 页以内全页检查，超长文档抽样覆盖）：

- **加密或受权限保护的 PDF**：直接提示先用阅读器解除密码后另存再转，不浪费时间空转。
- **扫描件 / 纯图片 PDF**：
  - 输出为 `.txt` / `.md` 等纯文本格式时：直接提示「该 PDF 没有文本层」，建议先导出为 PNG/JPG 再用 OCR 工具识别，或改用支持图片的格式导出。
  - 输出为 `.html` / `.htm` / `.docx` / `.docm` / `.dotx` / `.dotm` / `.doc` / `.odt` / `.ott` / `.rtf` 等支持图片的文档格式时：跳过外部 Office/LibreOffice 等待，直接逐页渲染扫描页并以图片形式嵌入生成目标文档（不含可编辑文字；若触发单页 16 MP 像素上限降采样会在完成提示中说明）。
  - 输出为 `.ofd` / `.xps` 时：不走上述嵌图直出器，而是走引擎链末端的内置 `OFD` / `XPS` 整页封包器（固定 200 DPI 页面图）。

### 5.2 OFD（GB/T 33190）原生支持

FFChan 内置了完整的 OFD 包解析器与页面渲染器（`OFD.xml → DocRoot → Document.xml → Pages`）：

- **版式还原**：可直接将 OFD 矢量/栅格渲染为 **PDF**，或直接导出为 **PNG / JPG / WebP**，也可经临时 PDF 转为 **XPS**。
- **转 Word（`.docx` / `.doc` / `.rtf`）**：先原生渲染成无损 PDF，再交给本机 Word（PDF 重排）、WPS 或 LibreOffice 重建为可编辑文档，**保留原版式**；没有这些引擎时自动退回纯文字提取（提示「仅提取文字，版式不保留」）。纯图片 OFD 会直接提示无法提取文字，不会白跑一次渲染。
- **文字提取**：支持合并基线文字行（含模板页），导出为 `.txt` / `.md` / `.html`。
- **转成 OFD**：Office / EPUB 等带版式的文档会先转临时 PDF，再整页封包成 OFD（**图片与版式完整保留**）；纯文本、Markdown、表格类输入仍生成文字版 OFD（可选中、体积小）。
- **已知报错区分**：能明确区分「容器损坏/非 OFD」「加密 OFD（含 `encryptions.xml` 等）」「纯字形索引不含 Unicode 文本」「纯图无文字」等情况并给出对应提示。

### 5.3 导出图片（PNG / JPG / WebP）选项

选择图片作为目标格式时，右侧会出现图片导出设置卡：

- **导出模式**：
  - **长图 / 网格拼接**：将多页文档拼成图或分页讲义。支持 **`1×N`**（竖向长图）、**`2×N`**、**`3×N`**、**`2×2`**、**`3×3`** 预设，也可自定义 **1–10 列 × 0–50 行**（行数为 0 表示自动按页数排列）以及 **0–400 px** 外边距与内间距（默认 0 / 16 px）。
  - **纸张对齐与方向自适应**：支持保留 **`原尺寸`** 或对齐到 **`A4 / A3 / A5 / B5 / Letter`** 纸张像素宽高（按当前 DPI 换算），并将每页内容等比自适应缩放对齐到格子内；支持 **`自适应 / 竖向 / 横向`** 方向（`自适应` 会按最大画面利用率自动选择横竖版式）。在固定纸张下若行数为 `0`（如 `1×N`、`2×N`），会自动按纸张高度排布并分页。
  - **逐页导出**：每页单独保存一张图片（同样支持对齐到选定纸张尺寸与外边距），支持自定义页码命名规则（`{n}` 或 `{n:03d}` 等占位符，留空时默认生成 `<文件名>_p01` 格式）。
- **渲染清晰度（DPI）**：支持 **36–1200 DPI**（默认 **150 DPI**，提供 `100 / 150 / 200 / 300 / 450 / 600` 快捷档位）。
- **拼接像素安全上限**：为防止超大文档或超高 DPI 拼接出几十 GB 内存的图片导致崩溃，单张拼接图总像素上限为 **2 亿像素（200M px）**。

---

## 六、大文档判定、预览跳过与超时保护

### 6.1 三个“大小”不要混淆

文档转换的耗时取决于**需要解析的正文 XML 有多大**，而不是压缩包本身有多大。例如一个 100 MB 的 `.pptx` 可能 99 MB 都是图片，转换几秒就完；而一个 26 MB 的 `.docx` 压缩后里面可能藏着 304 MB 的 `word/document.xml`（上千页文字），需要数分钟才能排版完成。

因此 FFChan 对 ZIP 类文档（OOXML / ODF）会只读 ZIP 目录而不解压地统计**正文部件大小**（如 `word/document.xml`、幻灯片 XML、工作表 XML、`content.xml`）：

| 机制 | ZIP 类文档判断依据（正文大小） | 老旧二进制 `.doc/.ppt/.xls` 判断依据（文件大小） |
|---|---|---|
| **大文档提示**（底栏与队列提示） | 正文 **≥ 16 MiB** | 文件 **≥ 128 MiB** |
| **自动跳过版式预览**（先看文本预览，可点「仍要预览」强制加载） | 正文 **≥ 64 MiB** | 文件 **≥ 128 MiB** |
| **内置解析器硬上限**（超出时直接报准确原因，建议改用外部引擎） | 正文 **> 128 MiB** | 同样受 `128 MiB` 文本上限约束 |

> **小提示**：如果该文件之前已经生成过缓存的预览 PDF，即使超过预览跳过阈值也会直接秒开缓存。

### 6.2 智能超时与防卡死进程清理

- **自动超时估算**：默认基础超时为 **60 秒**（Windows Office COM 处理 PDF 输入时最低放宽到 **180 秒**，Wine Office 最低 **90 秒**）。当正文超过 **32 MiB** 时，每多 1 MiB 增加 **2 秒**；非正文的媒体部分超过 **64 MiB** 时，每多 1 MiB 增加 **0.5 秒**；自动模式总上限为 **10 分钟（600 秒）**。
- **手动覆盖超时**：如果你有极复杂的超长文档，可在「设置 → 文档引擎 → 转换超时」设为 **30–3600 秒**（设为 0 表示恢复自动估算）。
- **整棵进程树清理**：LibreOffice 的 `oosplash` 会派生 `soffice.bin`，WPS 服务也会多次 fork。一旦转换超时或你在队列中点击取消，FFChan 会通过专属环境变量标记 `FFCHAN_ENGINE_TOKEN` 清理整棵子进程树（Windows 使用 `taskkill /T`），不会在后台留下吃满 CPU 的僵尸进程。

---

## 七、特殊格式的自动保护与已知限制

| 场景 / 格式 | FFChan 的自动处理或限制说明 |
|---|---|
| **原子暂存与格式校验（防毁原文件）** | 所有引擎都先写入同目录临时暂存文件，通过文件头魔数/最小结构校验（如 ZIP/PDF/RTF 特征）后再原子覆盖目标路径；转换失败**绝不会破坏或清空已有文件**。 |
| **禁止覆盖输入文件自身** | 如果输出路径与输入文件规范路径相同，会直接拦截并提示改名，防止原地读写冲突。 |
| **遗留表格（`.xls` / `.xlt` / `.et` / `.ett` / `.xlsb`）** | 这类老二进制表格没有内置 BIFF 读取器，内置路径会先通过 `xls2csv`（或 LibreOffice）转为临时 CSV 再继续转换，**绝不**按老 Word OLE 文本方式硬读（否则会产生乱码）。如果两者都没有，会明确提示安装 `catdoc` / LibreOffice 或先另存为 `.xlsx`。 |
| **ZIP 容器安全预算** | 内置 `ZipMini`（基于 miniz）对归档设有硬预算：单包条目 ≤ 10,000、归档 ≤ 1 GiB、单条目解压 ≤ 128 MiB、总解压 ≤ 512 MiB、压缩比 ≤ 1000:1（防压缩炸弹），越界即安全中止。 |
| **Excel 表格行/列上限** | 内置表格解析最高支持 **200,000 行**数据收集与 **16,384 列**（`XFD`）。 |
| **Windows PowerShell / COM 错误清洗** | 外部 Office COM 报错常输出大段 CLIXML XML 文本，FFChan 会自动提取真实中文/英文错误摘要并解码转义符后再写入任务日志，不把原始 XML 糊到界面上。 |

---

## 八、图片转 PDF 与矩阵讲义（特殊标签页）

「办公文档」页顶部有三个标签：**格式转换**（默认）、**图片转 PDF**、**矩阵讲义**。后两个是多文件合成流水线，全部在本机完成，不依赖任何外部引擎。

### 8.1 图片转 PDF

把多张图片合成一个 PDF，**每张图片占一页**，页面顺序就是左侧列表顺序（可上下调整、单张旋转）。

| 选项 | 说明 |
|---|---|
| 纸张 | A3 / A4 / A5 / B5 / Letter / Legal / 自定义（毫米），以及 **跟随图片**（每页大小 = 图片原始尺寸 + 页边距，完全不缩放） |
| 方向 | 自动（横图用横向页、竖图用纵向页，可逐页变化）/ 纵向 / 横向 |
| 页边距 | 0–120 mm，页面四周的白边 |
| 适应方式 | 等比适应（完整显示）/ 铺满裁切（填满并裁掉超出部分）/ 拉伸（会变形）/ 原始大小（按图片 DPI 1:1，超出页面部分被裁掉） |
| 统一比例 | 混排不同尺寸的图片时用同一个缩放系数，保持各图相对大小 |
| 允许放大 | 关闭后，小于页面的图片保持原始尺寸居中 |
| 旋转 | EXIF 方向自动识别；可再叠加整体 0/90/180/270，列表里还能单张旋转 |
| 自动旋转以贴合页面 | 图片横竖与页面不一致时自动转 90° |
| 裁掉图片白边 | 扫描件 / 截图四周的空白自动裁掉（白边判定阈值可调） |
| 图片 DPI | 像素 → 物理尺寸的换算基准（默认 300） |
| 排版分辨率上限 | 限制落入页面的像素密度（默认 300，0 = 不限制），防止大照片把 PDF 撑到几百 MB |
| 页眉 / 页码 | 可选，显示在每页顶部 / 底部 |

支持格式：PNG / JPG / JPEG / JFIF / WebP / BMP / GIF（首帧）/ TIFF / ICO / TGA / PPM / AVIF / HEIC / JXL / JP2 / QOI / EXR / HDR / SVG 等；Qt 无法直接解码的格式自动回退到 FFmpeg。

### 8.2 矩阵讲义

把图片、PDF、PPT / Word 等文档的**每一页**排进同一张纸的固定网格（列 × 行），生成适合打印的讲义。

- 输入既可以是图片，也可以是任何可转换的文档：PDF 直接读取，其它文档先走正常转换链转成临时 PDF，再逐页渲染。
- 网格预设 `1×1` / `2×1` / `2×2` / `3×2` / `3×3` / `4×4`，也可自定义 1–12 列 × 0–12 行（行填 0 时按纸张比例自动取行数）。
- 排列顺序：横向（先左右后换行）或纵向（先上下后换列）。
- 格子间距、格子边框、格子标注（序号 / 文件名）、页眉、页码、渲染 DPI 均可设置。
- 文档页面会被渲染成位图，因此生成的讲义**文字不可选中**；需要可编辑文字请使用「格式转换」标签。

### 8.3 限制与保护

- 单次最多 **2000 个输入文件**、**5000 页**；单张图片解码上限 **1.6 亿像素**，落入页面的位图上限 **2400 万像素**（超出自动降采样）。
- 输出路径不能与**任一**输入文件相同，否则直接拒绝，避免合成结果覆盖源文件。
- 合成任务在队列中执行，可取消，但执行中不可暂停（与文档转换一致）。
- 输出同样是「同目录暂存 → 校验 → 原子覆盖」：失败或取消不会破坏已有文件。
