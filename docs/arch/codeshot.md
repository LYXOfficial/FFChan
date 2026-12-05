# 代码截图（codeshot）

> **职责**：把代码文本渲染成可分享的图片：语法高亮、配色、边框、画布缩放、分页长图，纯 Qt 绘制，不依赖浏览器。
> **什么时候读**：改高亮引擎、字体回落、画布/分页几何、导出与拖入路由时。
> **代码入口**：`qml/pages/CodeShotPage.qml` → `qml/pages/codeshot/`（编辑器、预览、页脚）；实现在 `src/services/codeshot/`，门面 `src/services/CodeShotService.cpp` 只做转发。
> **权威说明**：用户行为见 [MANUAL.md](../../MANUAL.md)。

## 1. 它在整体里的位置

- 调用方：`qml/MainWindow.qml` 的代码截图标签页；拖入/外部打开由 `qml/components/MainWindowDropRouter.qml` 路由；「打开代码文件」走 `codeShotPage.openCodeFile()`。
- 输入：编辑器里的文本，或一个 ≤512 KB 的本地代码文件。输出：一张或多张 PNG，由 `exportImages()` 直接写盘（**不经过任务队列**，导出在 UI 线程同步完成）。
- 相邻模块：预览位图通过 `image://codeshot` 图像提供器交给 QML；分页文件名复用 `src/core/sysfetch/` 的序号命名；语法高亮 token 来自 vendored `third_party/qsourcehighlite` 与自研词法器。

最小数据流：

1. 输入文本 → `prepareText()` 归一化（Tab 展开）→ 词法器产出 token。
2. `buildPlan()` 量出自然尺寸（行宽、行数、字体度量）→ `logicalCanvasSize()` 定画布 → `computePagePlan()` 切页。
3. 绘制：非分页走 `paintPlan()`；分页为每页调 `renderCodePage()`（内部仍是 `paintNatural()`）。
4. 预览 → `updatePreview()` → `image://codeshot`（最长边 ≤1600 px）；导出 → `exportImages()` 按目标尺寸完整渲染。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| QML 页面与状态 | `qml/pages/CodeShotPage.qml`、`qml/pages/codeshot/` |
| 语言表与词法 | `src/services/codeshot/CodeLanguage.cpp`、`CodeLexer.cpp`、`CodeLexerGeneric.cpp` |
| 扩展名 → 语言 / 读文件 | `src/services/codeshot/CodeFileTypes.cpp` |
| 配色（10 套） | `src/services/codeshot/CodeTheme.cpp` |
| 布局度量、换行、画布 | `src/services/codeshot/CodeLayout.cpp` |
| 分页 | `src/services/codeshot/CodePaging.cpp` |
| 绘制（边框、标题栏、行号） | `src/services/codeshot/CodeRender.cpp` |
| 字体与 CJK 回落 | `src/services/codeshot/CodeFonts.cpp` |
| 高亮库桥接 | `src/services/codeshot/CodeHighlightLibrary.cpp` |
| 编辑器逐 token HTML | `CodeShotService::highlightHtml()` |

## 3. 关键设计

### 3.1 渲染与高亮：只产 token，绘制自己来

- 纯 `QPainter` 渲染，不引入 WebEngine：图片尺寸、字体、边框都由我们控制，打包也不背 Chromium。
- 高亮数据源两套：vendored `QSourceHighlite`（MIT，`QSyntaxHighlighter`）为主，自研零依赖词法器兜底；两者都只产出 token，不参与绘制，颜色始终由 FFChan 的 10 套主题决定。
- QSourceHighlite 负责这些语言的 token（离屏 `QTextDocument` + `QTextLayout` format range → role）：
  - C/C++/C#/CSS/CMake/Go/HTML/XML/INI/Java/JS/TS/JSON/Make/PHP/Python/Rust/SQL/Shell/YAML。
- 自研词法器负责 Markdown/TOML/Dockerfile/PowerShell/Kotlin/Swift/Ruby/Plain Text。
- 内置 28 种语言、10 套配色、3 种边框（`plain` 纯色 / `rounded` 圆角卡片 / `window` 窗口标题栏）；行号、字体、字号、内边距、Tab 宽度、窗口标题都可调。
- 编辑器实时高亮是「透明 `TextArea` + 富文本 `Text` 叠加层」：`TextArea` 负责输入、选区与光标，`highlightHtml()` 生成逐 token 的 `<span>`。
- 高亮刷新有阈值：小文件随输入刷新（`requestHighlight()` 防抖）；超过 30 万字符直接返回空 HTML、回落纯文本，避免每敲一个字就重跑整篇词法分析。
- 「语法高亮」开关（`highlight`）同时作用于编辑器叠加层与导出/预览：关掉后仍做语言解析与其它样式，但所有 token 统一用前景色。

### 3.2 画布：自动或显式，两边都有上限

- 宽/高输入框留空或填 0 = 自动；填写后作为最终画布尺寸，代码内容按比例缩放（可放大或缩小）并保持画布宽高比。
- 锁定比例时宽高联动，解锁后可指定任意画布；旁边有常用宽度快捷按钮（自动 / 1280 / 1920 / 2560 px）。
- 硬上限：单边 ≤5120 px（`kMaxCanvasDimension`），画布面积 ≤3200 万 px（`kMaxCanvasPixels`，超了等比缩小并给提示）。自动画布另有一个 65535 px 长边保护（`kMaxAutoCanvasLongEdge`），保证文件还能被常见看图器打开。
- 自动画布不会为了塞进 5120 px 把字压到不可读：字号最小 9 px（`kMinReadableFontPx`），宁可变高并提示「画布已保持可读字号」。

### 3.3 预览与导出

- 预览通过 `image://codeshot` 图像提供器返回最长边 ≤1600 px 的位图（`kMaxPreviewDimension`）。点击预览打开全窗口灯箱，Esc / 点击背景 / 关闭按钮退出。
- 导出/复制时才按目标尺寸完整渲染；`codeShot.previewWidth/previewHeight` 始终报告逻辑导出尺寸，而不是预览位图尺寸，否则页脚和灯箱会显示错数字。
- 分页时 `updatePreview()` 只返回第一页（预览额外显示页数徽标）；`renderImage()`（复制用）仍返回整张长图；逐页卡片渲染只发生在 `exportImages()`。

### 3.4 分页：每页是独立卡片

- `pageMode` = `off` / `height` / `lines`：
  - `height` 按 `pageHeight`（200–5120）切；`lines` 按逻辑源码行切（`pageLines` 默认 100）。
  - 多页产物默认 `name_1.png` 这类序号命名，来自 `sysfetch.formatIndexedStem()`；`exportImages()` 返回全部路径。
- **不要切片整张大图**：`computePagePlan()` 产出 `PageSlice`（逻辑行范围），`renderCodePage()` 为每页单独调用 `paintNatural()`，再按统一的 `pageWidth` 缩放。
- 只有第一页保留窗口标题栏（后续页用 `ParsedOptions::showTitleBar=false`）；但后续页仍有外留白、圆角卡片、背景、边框、内边距、行号与行号分隔线。
- **统一页宽/行号槽**：`PagePlan::forcedContentWidth` / `forcedLineNumberCount` 让每页使用完整文档的最大行宽和最大行号位数，避免各页卡片宽度、行号槽跳动。`lines` 模式末页只剩少量行时会按页数均分，避免出现一页只有两三行的孤行页。
- **分页缩放只看宽度**：`logicalCanvasSize()` 在分页时只用请求宽度决定 `contentScale`，完整文档高度不再把每页字体压小。

### 3.5 中文字体回落

- `FontSet` 保存主字体 + CJK 回落字体，`pickFallbackFontFamily()` 优先 Sarasa/Noto CJK 等宽，其次系统 CJK 字体；按码点判断主字体缺字时用回落字体绘制。
- **测量与绘制必须共用同一个 `FontSet`**（`advanceText()` / `drawTextRuns()`），否则换行位置、行号槽与绘制位置会错位。
- 回落字体可选：`fallbackFontFamily` = 空（自动挑系统 CJK 字体）/ `"none"`（关闭，主字体设 `NoFontMerging`，缺字显示方框）/ 具体字体名。
- 页面有开关 + 选择按钮（`FontPicker`），并显示自动解析结果；`fallbackFontFor()` / `resolvedFallbackFont()` 暴露给 QML 和测试查询。

### 3.6 窗口标题栏与横向溢出

- 标题在卡片上水平居中（长标题从红绿灯后截断 + 省略号），颜色 = `foreground` 向背景混合 15%，字号约 0.78 em + DemiBold。不要用低对比度的 `theme.comment`，也不要用 `Qt::AlignCenter` 画在红绿灯右侧的不对称矩形里——那会看起来整体偏右。
- 横向溢出：`wrapMode` = `wrap`（默认软换行）/ `nowrap`（按 `maxLineWidthPx` 200–5120 截断并加省略号）；缩放下限与预览/导出一致，避免预览与导出两种折行方式。

### 3.7 文件打开与拖入路由

- 「打开代码文件」读取本地 UTF-8 文本，上限 512 KB，含 `\0` 视为二进制直接拒绝；按扩展名自动切换语言并同步窗口标题。`CodeShotService::readCodeFile()` 返回 `ok/errorKey/text/language/fileName`。
- **拖入文件路由：当前页面优先**——在代码截图页拖代码文件留在代码截图页，在文档页拖 Markdown/HTML/XML/JSON/YAML 留在文档页。
- 其余页面按「图片 > 代码截图 > 文档 > 媒体」的全局顺序。`CodeShotService::isCodeFile()` 判定代码文件，`codeShotPage.openCodePath(path)` 是对话框与拖入共用的唯一加载入口。
- **`.qml` 与 `.lua` 目前不在语言表**：回落 Plain Text，`isCodeFile()` 返回 false，拖入会被当成媒体/文档。
- 要支持它们：先补 `CodeLanguage.cpp` 的语言表与 `CodeFileTypes.cpp` 的后缀映射，再考虑是否进 QSourceHighlite。

## 4. 硬性规则（违反会坏）

- **测量与绘制共用一个 `FontSet`**：两套字体度量算出来的行宽不同。违反症状：换行位置、行号对不齐，中文行直接错位。
- **分页必须逐页渲染，不能切整张长图**：切片会切掉圆角、边框与内边距，页与页之间还会缺标题栏逻辑。违反症状：第 2 页起没有卡片边框，或页高忽高忽低。
- **分页时统一页宽与行号槽**：不统一时每页按自己的最大行宽排版。违反症状：翻页时卡片宽度和行号列左右跳。
- **预览尺寸 ≠ 导出尺寸时，`previewWidth/previewHeight` 必须报告逻辑尺寸**：QML 直接拿它显示和计算。违反症状：页脚显示 1600×900，实际导出 2560×1440。
- **`renderWithPreviewLimit(..., maxDimension <= 0)` 必须返回整张长图**：`copyToClipboard()` 依赖它；只有预览（`maxDimension > 0`）才裁第一页。违反症状：分页后点「复制图片」只得到第一页。
- **`.qml`/`.lua` 不在表内时不要只加后缀映射**：`isCodeFile()` 依赖语言表返回值。违反症状：拖入仍被当成媒体，或高亮显示为纯文本还以为映射没生效。
- **新增界面文案必须走 `tools/i18n_add.py` 同时写两份翻译**：`i18n` lint 要求键集合一致。违反症状：`make lint` 的 i18n 检查失败或英文界面出现中文键名。
- **标题栏不要用 `theme.comment` 或右侧不对称矩形**：对比度与几何都会露馅。违反症状：深色主题下标题几乎看不见，或标题整体偏右。

## 5. 常见改动怎么做

1. 加一种语言：`CodeLanguage.cpp` 加 `LangDef` → `CodeFileTypes.cpp` 加后缀/文件名映射 → 若是 QSourceHighlite 覆盖的语言，在 `CodeHighlightLibrary.cpp` 里接上。两边都加才完整，只加一边会「能识别但不高亮」。
2. 加一套配色：只在 `CodeTheme.cpp` 的 `themeDefs()` 追加一项（含深/浅标记），其余由 `makeTheme()` 派生。
3. 加一种边框：`ParsedOptions::frameId` 白名单 + `CodeRender.cpp` 的绘制分支 + QML 选择器。
4. 改分页行为：`CodePaging.cpp` 的 `computePagePlan()`；注意 `forcedContentWidth` / `forcedLineNumberCount` 与末页均分逻辑要一起测。
5. 改画布上限：`CodeShotInternal.h` 里的 `kMaxCanvasDimension` / `kMaxCanvasPixels` / `kMinReadableFontPx` 是唯一真源，QML 不要另写一份数字。

## 6. 验证

```bash
cmake --build build -j4
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"   # 期望 124
```

手工验证（没有自动化用例）：

1. 贴一段同时含中文和超长行的代码：确认高亮、行号、软换行都正常。
2. 把 `fallbackFontFamily` 切到「关闭」：中文应显示方框而不是错位；再切回自动确认恢复。
3. 打开 `pageMode = lines`、`pageLines = 10`：导出一组图，逐页检查宽度、行号槽、标题栏只在第一页；再点「复制图片」粘贴，确认得到整张长图而不是只有第一页。
4. 画布填 1920 宽、高度留空：确认代码等比缩放、页面显示 1920×N。
5. 拖一个 `.qml` 文件进来：当前会被当作媒体/文档，这是已知行为，不是回归。
