# 代码截图工坊实现报告（2026-12-03）

> 基线：`04c7da3` + 工作区并行改动  
> 关联文档：根目录 [`AGENTS.md`](../AGENTS.md)「代码截图」章节  
> 环境：Linux x86_64、Qt 6.12.1、C++23、MinSizeRel / Debug 双构建

## 1. 需求与交付

新增一个**独立的「代码截图」页面**（侧边栏第 4 项，索引 3），把任意代码片段渲染成可分享的 PNG/JPG/WebP 图片。要求不引入重型依赖，并支持：

- 指定字体与字号；
- 指定画布宽高；
- 多种美化边框；
- 行号开关；
- 多套配色方案；
- 多种主流代码格式；
- 后续反馈补充：窗口顶栏比例、预览灯箱、宽高比例锁定/自动缩放、编辑器实时高亮、图片高亮开关、打开本地代码文件。

当前交付包含 22 种语言、10 套配色、3 种边框、实时高亮编辑器和全窗口灯箱，全部基于现有 Qt 6 / QPainter，没有新增第三方依赖。

## 2. 功能与交互

### 2.1 页面与编辑器

- 左侧为代码编辑器，右侧为预览 + 导出设置。
- 顶部按钮：**打开代码文件**、**重置示例**。
- 语言下拉（22 种）、Tab 宽度（2/4/8）、行数/字符数统计。
- 编辑器实时高亮：透明 `TextArea` 负责输入/选区/光标，底层富文本 `Text` 绘制 token 颜色；切换语言、主题、Tab 宽度会同步刷新。
- 支持 `Tab` 插入当前 Tab 宽度的空格，右键菜单复用项目现有的 `AppContextMenu`。
- 打开本地文件：UTF-8、≤512 KB、拒绝二进制；按扩展名自动选择语言并同步窗口标题。

### 2.2 渲染选项

- **配色**：One Dark、Dracula、Monokai、GitHub Dark/Light、Nord、Solarized Dark/Light、Tokyo Night、Catppuccin Mocha。
- **边框**：纯色（plain）、圆角卡片（rounded）、窗口（window，含红黄绿交通灯和标题栏）。
- **行号**：输出图行号开关。
- **语法高亮**：图片/预览/编辑器共用开关；关闭后 token 统一使用前景色，行号仍保持弱化色。
- **字体**：读取系统字体列表，默认优先 JetBrains Mono / Fira Code / Source Code Pro / Consolas 等，找不到时回退固定宽字体。
- **字号 / 内边距 / Tab 宽度**：字号 10–40 px（服务层最终钳制到 8–64），内边距 8–72 px。
- **画布**：宽高输入框留空或 0 表示自动；默认 **锁定比例**，改宽自动算高、改高自动算宽；解锁后可指定任意画布。提供 1280 / 1920 / 2560 px 快捷宽度。
- **顶栏比例**：标题栏高度 = `max(32, fontSize × 2.25)`，交通灯半径 = `titleHeight × 0.17`，标题字号 = `fontSize × 0.78`，随画布缩放整体等比变化。
- **预览灯箱**：点击预览图或右上角放大图标打开全窗口灯箱；`Esc`、点击背景或关闭按钮退出，底部显示逻辑输出尺寸。

### 2.3 导出

- PNG / JPG / WebP，默认保存到系统图片目录，文件名为 `code-screenshot.png`。
- 导出/复制按**目标画布尺寸**完整渲染；预览仅在最长边 ≤1600 px 的位图上显示。
- 导出成功/失败有中英文状态提示；失败时附带服务层诊断信息。

## 3. 架构与实现

### 3.1 渲染服务（新增）

`src/services/CodeShotService.{h,cpp}`：

- **零依赖词法分析器**：按行扫描注释、字符串、数字、关键字、函数/类型、预处理指令；支持跨行块注释、Python 三引号、Markdown 代码围栏、HTML/XML 标签与属性、JSON key、YAML key、CSS 属性、Shell/PHP 变量。
- **QPainter 绘制**：背景渐变、圆角卡片、窗口标题栏、行号槽、token 文本；所有尺寸（字体、内边距、顶栏、圆点、圆角）随 `contentScale` 等比缩放。
- **画布逻辑**：
  - `naturalWidth/naturalHeight` 暴露自然渲染尺寸（不含目标画布约束）。
  - 宽度/高度为 0 时自动；指定后作为画布尺寸。
  - 内容缩放允许 **>1.0**（画布改大会真正放大代码），不再固定为原始大小。
  - 单边上限 5120 px、面积上限 32 MP；超出时等比收敛。
  - 锁定时宽高联动在 QML 层完成，服务层始终按内容比例 `contain` 绘制，绝不拉伸变形。
- **高亮 HTML**：`highlightHtml(code, language, theme, highlight, tabSize)` 生成逐 token `<span style="color:#...">`，空格转 `&nbsp;`、尖括号转义；>300k 字符时返回空串，编辑器回退纯文本。
- **文件读取**：`languageForPath()` 按扩展名映射；`readCodeFile()` 返回 `{ok, errorKey, text, language, fileName, size}`，校验存在性/大小/二进制。
- **预览提供器**：`CodeShotPreviewProvider` 注册为 `image://codeshot`，返回服务缓存的预览位图。

### 3.2 页面（新增）

`qml/pages/CodeShotPage.qml`：

- 透明 `TextArea` + 富文本 `Text` 叠加层；普通文件同步刷新高亮，>60k 字符时 120 ms 防抖。
- 自绘光标代理，`tabStopDistance` 与 Tab 宽度一致。
- 宽高比例锁定：`canvasDriver` 记录最后编辑维度，`naturalWidth/naturalHeight` 变化时自动重算另一个维度；`syncCanvasFrom()` 在触达 5120 上限时反向收敛。
- 预览灯箱为全窗口 `Popup`，通过 `Overlay.overlay` 覆盖整个应用。

### 3.3 集成

- `src/CMakeLists.txt`：加入 `CodeShotService.cpp/.h`。
- `src/app/Loader.cpp`：注册 `codeShot` 上下文属性与 `image://codeshot`。
- `src/qml.qrc`：加入 `CodeShotPage.qml`。
- `qml/MainWindow.qml`：侧边栏插入第 4 项；页面顺序调整为 Home(0) / Media(1) / Pictures(2) / **CodeShot(3)** / Documents(4) / Settings(5)；同步所有 `selectTab()`、拖放路由与文档/设置引用。
- `src/core/Sysfetch.{h,cpp}`：新增 `picturesDir()`，用于导出对话框默认目录。
- `translations/en.json` / `zh_CN.json`：新增 `app.tab.codeShot` 与 `codeShot.*`（约 40 个键），键集合保持一致。
- `AGENTS.md`：补充目录结构、架构说明、浏览器/编辑器限制与回归用例索引。

## 4. 测试与验证

### 4.1 新增/更新的测试

- `tests/unit/tst_codeshot.cpp`（14 个功能用例；QtTest 计 16 PASS，含 init/cleanup）：
  - 语言/主题/边框/字体元数据完整；
  - 自动尺寸、行号槽宽、显式画布；
  - **放大保持比例**（宽高锁定/自动高度）；
  - 极端参数钳制；
  - 22 种语言逐一渲染；
  - Unicode、Tab、空输入、Windows 换行；
  - PNG 导出与错误路径；
  - 预览逻辑尺寸/自然尺寸；
  - `highlightHtml` 转义/颜色/大文档回退；
  - 高亮开关改变输出图；
  - 本地文件读取、二进制拒绝、语言后缀映射。
- `tests/gui/tst_qml_smoke.cpp`：
  - `codeShotPage_rendersPreview`：页面加载、行号切换、宽度锁定自动配高、解锁任意画布、高亮开关、灯箱开合、尺寸断言。
  - `codeShotPage_narrowLayout`：960×620 最小窗口无 QML 警告。
  - 测试辅助 `invokeQmlFunction` 改为按 `QMetaMethod` 参数个数精确调用，兼容页面函数新增的可选参数；同时修复了并发改动导致的多项 GUI 用例失败。

### 4.2 结果

| 项目 | 结果 |
|---|---|
| `tst_codeshot` | **16/16 PASS** |
| `tst_qml_smoke` | **全量 PASS**（含新增 3 个代码截图相关断言/用例） |
| lint：QML / i18n / qrc / shell | **PASS**（520 keys，26 QML 文件） |
| lint：C++ 编译告警 / clang-tidy | **PASS**（15 个翻译单元） |
| `build/src/FFChan` 离屏冒烟 | `EXIT=124`，无 QML 警告 |
| 全量 `ctest -j2` | 17/19；剩余 2 项与代码截图无关：`tst_document_service`（LibreOffice 超时）、`tst_round2_features`（`AGENTS.md` 记录的基线缺陷） |

## 5. 截图

- `.agents/screenshots/smoke-01-tab3-codeshot.png` — 自动尺寸下的完整页面。
- `.agents/screenshots/smoke-01d-codeshot-scaled.png` — 800 px 宽锁定比例自动配高，内容整体放大。
- `.agents/screenshots/smoke-01b-codeshot-lightbox.png` — 全窗口预览灯箱。
- `.agents/screenshots/smoke-01c-codeshot-narrow.png` — 960×620 最小窗口布局。

## 6. 已知限制与后续

- 仅按 UTF-8 读取；未做 GBK/UTF-16 编码探测（非 UTF-8 会显示替换字符）。
- 单文件上限 512 KB；编辑器高亮叠加层上限 300k 字符，超过后回退纯文本（导出仍可用）。
- 编辑区默认 `NoWrap`（代码截图通常不换行）；超长行依赖横向滚动。
- 关闭“锁定比例”后可以输出任意画布，内容会等比居中并可能留边；默认锁定可避免该情况。
- 未持久化上次使用的语言/主题/字体/画布设置；每次启动回到 One Dark + C++ + 自动尺寸。
- IME 预编辑文本在透明 `TextArea` 上的对比度未单独做主题化，后续如需可增加自定义预编辑层。
- 全量 `ctest` 的两个失败与本次功能无关，需由对应并行改动单独收口。
