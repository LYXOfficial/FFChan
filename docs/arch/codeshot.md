# 代码截图（codeshot）

范围：`qml/pages/codeshot/`、`src/services/codeshot/`。

## 代码截图

- 纯 Qt/QPainter 渲染，不引入 WebEngine；语法高亮以 vendored QSourceHighlite 为主、自研零依赖词法器兜底（两者都只产出 token，不参与绘制）。
- 内置 28 种语言、10 套配色和 3 种边框（纯色 / 圆角卡片 / 窗口标题栏）；行号、字体、字号、内边距、Tab 宽度、窗口标题都可调。
- 画布输入框留空或填 0 表示自动；填写后作为最终画布尺寸，代码内容按比例缩放（可放大/缩小）并保持画布宽高比；锁定比例时宽高联动，解锁后可指定任意画布。单边与面积均有上限（5120 px），并提供常用宽度快捷按钮。
- 编辑器实时高亮采用「透明 TextArea + 富文本 Text 叠加层」：TextArea 负责输入、选区与光标，`CodeShotService::highlightHtml()` 生成逐 token 的 `<span>`；普通文件同步刷新，超大文本回落为纯文本。图片的「语法高亮」开关同时作用于编辑器和导出/预览。
- 「打开代码文件」读取本地 UTF-8 文本（≤512 KB，拒绝二进制），按扩展名自动切换语言并同步窗口标题；`CodeShotService::readCodeFile()` 返回 `ok/errorKey/text/language/fileName`。
- 预览通过 `image://codeshot` 图像提供器返回最长边 ≤1600 px 的位图，点击预览可打开全窗口灯箱（Esc / 点击背景 / 关闭按钮退出），导出/复制时才按目标尺寸完整渲染；`codeShot.previewWidth/previewHeight` 始终报告逻辑导出尺寸。
- **拖入文件路由**：**当前页面优先**——在代码截图页拖代码文件留在代码截图页，在文档页拖 Markdown/HTML/XML/JSON/YAML 留在文档页；其余页面按「图片 > 代码截图 > 文档 > 媒体」的全局顺序。`CodeShotService::isCodeFile()` 判定代码文件，`codeShotPage.openCodePath(path)` 是对话框与拖入共用的加载入口。
- **高亮引擎**：`third_party/qsourcehighlite`（MIT，QSyntaxHighlighter）为 C/C++/C#/CSS/CMake/Go/HTML/XML/INI/Java/JS/TS/JSON/Make/PHP/Python/Rust/SQL/Shell/YAML 提供 token（离屏 `QTextDocument` + `QTextLayout` format range → role，颜色仍由 FFChan 的 10 套主题决定）；自研词法器负责 Markdown/TOML/Dockerfile/PowerShell/Kotlin/Swift/Ruby/Plain Text。**`.qml` 与 `.lua` 目前不在语言表**（回落 Plain Text，`isCodeFile()` 返回 false，拖入会被当成媒体/文档）；要支持它们，先补 `CodeLanguage.cpp` 语言表与 `CodeFileTypes.cpp` 后缀映射。
- **长图/分页**：`pageMode` = off/height/lines（`pageHeight` 200–5120、`pageLines` 默认 100），按逻辑源码行切页；导出多张时用 `sysfetch.formatIndexedStem()` 生成文件名（默认 `name_1.png`，遵循「序号命名规则」），`exportImages()` 返回全部路径；预览只显示第一页 + 页数徽标。
  - **每页是独立卡片，不要切片整张大图**：`computePagePlan()` 产出 `PageSlice`（逻辑行范围），`renderCodePage()` 为每页单独调用 `paintNatural()`，再按统一的 `pageWidth` 缩放；只有第一页保留窗口标题栏（`ParsedOptions::showTitleBar=false` 用于后续页），后续页仍有外留白、圆角卡片、背景、边框、内边距、行号与行号分隔线。
  - **统一页宽/行号槽**：`PagePlan::forcedContentWidth` 与 `forcedLineNumberCount` 让每页使用完整文档的最大行宽和最大行号位数，避免各页卡片宽度、行号槽跳动；`lines` 模式在末页只剩少量行时会按页数均分，避免孤行页。
  - 分页时 `logicalCanvasSize()` 只用宽度决定缩放（完整文档高度不再把每页字体压小）；`renderImage()` 仍返回整张长图（复制用），`updatePreview()` 返回第一页。
- **中文字体回落**：`FontSet` 保存主字体 + CJK 回落字体（`pickFallbackFontFamily()`，优先 Sarasa/Noto CJK 等宽，其次系统 CJK 字体），按码点判断主字体缺字时用回落字体绘制；**测量与绘制必须共用同一个 `FontSet`**（`advanceText()` / `drawTextRuns()`），否则换行、行号与绘制位置会错位。回落字体**可选**：`fallbackFontFamily` 选项 = 空（自动挑系统 CJK 字体）/ `"none"`（关闭，主字体设 `NoFontMerging`，缺字显示方框）/ 具体字体名；CodeShot 页有开关 + 选择按钮（`FontPicker`），显示自动解析结果。`fallbackFontFor()` / `resolvedFallbackFont()` 暴露给 QML/测试查询。
- **窗口标题栏**：标题在 card 上水平居中（长标题从红绿灯后截断 + 省略号），颜色 = `foreground` 向背景混合 15%，字号约 0.78 em + DemiBold；不要再用低对比度的 `theme.comment`，也不要 `Qt::AlignCenter` 画在红绿灯右侧的不对称矩形里（会看起来偏右）。

- **横向溢出**：`wrapMode` = wrap（默认软换行）/ nowrap（按 `maxLineWidthPx` 200–5120 截断并加省略号）；缩放下限与预览/导出一致。
- 新增语言/配色只需扩展静态表；新增界面文案必须经 `tools/i18n_add.py` 写入两份翻译。回归用例：`tests/unit/tst_codeshot.cpp`、`tests/gui/tst_codeshot_ui.cpp` 与 `tst_qml_smoke.cpp` 的 CodeShot 用例。
