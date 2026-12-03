# FFChan Round-5 功能与修复报告（2026-12-04）

> 基线：Round-4 之后的 `main`（`ed7328e`）+ 本轮未提交改动。
> 结论：`build/src/FFChan` 构建成功（MinSizeRel + LTO，2.92 MiB）；**ctest 22/22**、**lint 7/7、0 findings**、离屏冒烟 `EXIT=124`。

---

## 0. 用户拍板的决策（本轮已按此实现）

| 决策项 | 结论 |
|---|---|
| 字幕 sidecar「仅外挂」 | **移除**，只保留 不烧录 / 软字幕 / 烧录 |
| 软字幕轨道 | **任意多条**：外挂文件 + 源内嵌轨，每条可设语言（ISO 639-2）/标题/default/forced |
| 双语烧录 | **主 + 副两条**，副轨位置/字号可配 |
| 烧录样式 | **全量**：主/副独立 字体/字号/颜色/描边/阴影/背景框/边距/对齐 |
| 字幕预览 | **播放画面 QML 实时近似叠加**（非逐帧 ffmpeg） |
| 字体选择 | 共用 `FontPicker`：搜索 + 常用 + 最近使用 |
| 数值控件 | 离散/小范围 → `AppSpinBox`；码率/CRF/时间/分辨率/帧率等连续大范围保持原输入框（不动） |
| CodeShot 长图 | 自动加高 + 警告 **并且** 支持分页；分页可按高度**或**行数 |
| 横向超长代码 | 默认软换行；可切「不换行 + 自动省略」，省略最大宽度可设置 |
| 高亮库 | 引入 **QSourceHighlite**（vendored，MIT） |
| 命名 | 单文件默认 `_out`；批量/多页/冲突用可配置「序号规则」（正则 + `{n}`），CodeShot 与文档多页共用 |
| 多文件冲突 | 全部替换 / 全部重命名 / 全部跳过（+ 逐个处理） |
| 队列失败原因 | 全文可展开，含 FFmpeg stderr / 文档引擎名 / 退出码 |
| 引擎优先级 | **保持现状**（不改 auto 顺序） |
| PDF→Word | 保持现状（保留入口） |
| RV10/20 | 接受码率联动：≤2000k 1280×720，>2000k 960×544 |
| APV | 修探测并开放输出 |
| 其余 UX 5 项 | **全部做**（固定规格控件限幅/提示、不可用组合入队前拦截、失败原因全文、文档批量全部替换、切语言刷新下拉） |

---

## 1. 字幕：多轨 + 双语烧录 + 实时预览

**后端（`FFmpegService`）**
- 新选项 `subtitleTracks`（列表）：`{source: external|embedded, path, streamIndex, language, title, default, forced, mode: soft|burnMain|burnSub|none, style{font,fontSize,color,outlineColor,outlineWidth,shadow,backColor,marginH,marginV,alignment,bold,italic}}`。
- 软字幕：外挂 → 额外 `-i` + map；内嵌 → `-map 0:s:N`；逐轨写 `-metadata language/title` 与 default/forced disposition；容器编码 mp4/mov/m4v=mov_text、mkv/nut=srt、webm/hls=webvtt。无软字幕轨时输出 `-sn`（不再静默复制内嵌字幕）。
- 双语烧录：`burnMain` + `burnSub` 两层 `subtitles=` 叠加，每轨独立全量 `force_style`；副轨未给 MarginV 时自动叠在主轨上方；内嵌轨用 `si=N`；trim 用 `setpts` 偏移；burn+copy 自动选容器兼容编码器（M-05）。
- `probeSubtitleStreams()`、`subtitleCues()`（SRT/VTT 直解，ASS/内嵌经 ffmpeg 有界提取）、`resolveSubtitlePlan()`（返回 `{tracks, reasons}`，UI 显示降级原因）、`codecSpecConstraints()`、`validateCombination()`。
- **sidecar 模式与 `writeSubtitleSidecar()` 删除**；旧 `subtitlePath/subtitleMode/...` 仍映射为单轨，保证历史/重试可用。
- APV：`apvOutputAvailable` 在本机 FFmpeg n9.1 + Vulkan 真实编码通过（apv/yuv422p10le），UI 已开放。

**UI（`ConvertPage` + `AppSpinBox` + `FontPicker`）**
- 模式：不烧录 / 软字幕 / 烧录；多轨编辑器（外挂/内嵌、语言、标题、default/forced、模式、删除，移除主烧录轨自动提升副轨）。
- 每轨样式编辑；`videoStage` 内实时字幕叠加（`subtitleCues` 缓存 48 条、二分查找、200 ms 防抖，播放位置变化零进程）。
- `AppSpinBox`（±/可编辑/clamp/步进）：线程数、HLS 时长/数量、字幕字号/描边/阴影/边距。
- `FontPicker`：搜索、常用、最近使用（`font/recent` 持久化，Settings 白名单已登记）。
- `codecSpecConstraints` 驱动控件限幅；`validateCombination` 作为响应式错误禁用入队；批量只应用外挂字幕轨并提示。
- 语言切换即时重建 codec/容器标签。

---

## 2. CodeShot：高亮库 + 分页 + 换行/省略

- 新 vendored `third_party/qsourcehighlite`（MIT，commit d78f0d4，编译进 `ffchan_core`，-w）：为 C/C++/C#/CSS/CMake/Go/HTML/XML/INI/Java/JS/TS/JSON/Lua/Make/PHP/Python/QML/Rust/SQL/Shell/YAML 提供 token（离屏 `QTextDocument` + `QTextLayout` format range → role；颜色仍用 FFChan 10 套主题）。自研词法器保留为缺口填充（Markdown/TOML/Dockerfile/PowerShell/Kotlin/Swift/Ruby/Plain）。
- 分页：`pageMode` off/height/lines、`pageHeight`（200–5120，默认 5120）、`pageLines`（默认 100）、`pageCount`；`exportImages()` 返回全部路径；预览显示第一页 + 页数徽标；文件名走 `sysfetch.formatIndexedStem()`。
- 横向：`wrapMode` wrap（默认）/ nowrap，`maxLineWidthPx`（200–5120，默认 1600）截断加省略号；软换行只给首行行号，预览/导出一致。
- UI：AppSpinBox 分页控件、页数徽标、`FontPicker` 替换普通下拉。

---

## 3. 命名、队列与文档多页

- 新增 `Sysfetch::formatIndexedStem(stem, index)` / `previewIndexedStem()`：settings `output/index-regex`（默认 `(.+)`）+ `output/index-replace`（默认 `\1_{n}`），支持 `{n:02d}`；非法正则回退 `<stem>_<n>`。
- SettingsPage 新增「序号命名规则」卡片（正则 + 替换 + 实时预览 + 重置）；键已进 Settings 白名单。
- 应用于：批量媒体（`sample_out_1.mp4`）、CodeShot 分页、文档批量、文档多页（`DocumentService` 新选项 `pageIndexRegex/pageIndexReplace`，默认仍 `_pNN`，多工作表拼接同规则）。
- 批量冲突：`resolveAllConflicts("replace"|"rename"|"skip")`、`conflictCount()`；QueueFlyout 冲突 ≥2 时显示 全部替换 / 全部重命名 / 全部跳过。
- 失败原因：`taskErrorMessage(id)` 全文（媒体含退出码 + 最后 6 行 stderr；文档保留引擎文本），QueueFlyout「详情」可滚动查看。
- 语言切换：SettingsPage 硬件 API 模型、DocumentsPage 批量/引擎提示显式依赖 `i18n.locale`。
- FFmpeg 扫描：`getFFmpegPath()` 只返回真实 `ffmpeg`/`ffmpeg.exe` 文件、canonical 去重（目录不再出现）。

---

## 4. 首次向导与 Windows FFmpeg 下载

- 向导改为 **6 步**：欢迎/主题/FFmpeg/文档引擎/硬件/完成；步骤条重做（编号圆点 + 进度线 + 完成打勾 + 当前标题 + n/6），窄窗口不溢出、长路径行内滚动/省略。
- FFmpeg 步骤：Windows 新增「下载 FFmpeg」→ `FFmpegDownloadDialog.qml`（国内镜像开关、进度、日志、取消、结果/安装路径）；Linux 保留原一键向导。
- 设置页 FFmpeg 卡片增加 Windows 下载入口（Linux 保留原入口）。
- 后端 `LinuxFFmpegSetup`（保留类名）新增 Windows：BtbN `ffmpeg-master-latest-win64|winarm64-gpl.zip`，镜像前缀 `gh-proxy.com`，curl.exe→PowerShell、tar.exe→Expand-Archive 回退，安装到 `<app-dir>/ffmpeg`（可写）或配置目录并写 `ffmpeg-path`，装后 `ffmpeg.exe -version` 校验，临时文件清理，取消/状态/日志信号不变；Linux 行为不变。
- 文档转换引擎向导从 FFmpeg 步骤拆为独立步骤；主页「安装向导」按钮移除。

---

## 5. 拖入路由与文案（本轮追加修复）

- **当前页面优先**：在文档页拖 `.md/.html/.xml/.json/.yaml` 留在文档页；在代码截图页拖代码文件留在代码截图页；其余页面按「图片 > 代码截图 > 文档 > 媒体」。
- 替换确认弹窗按页面定制文案（media / image / document / codeshot），CodeShot 文案明确「代码被替换、样式与画布保留」；长代码画布警告改为结构化 token + QML 本地化，修复原先「代码较长：…长：…」拼接错乱。

---

## 6. 验证

| 项 | 结果 |
|---|---|
| 发布构建 `build/`（MinSizeRel） | ✅ `build/src/FFChan` 2.92 MiB（较 Round-4 +~0.45 MiB，主要来自 QSourceHighlite 语言数据） |
| 离屏冒烟 | ✅ `EXIT=124`，stderr 0 行 |
| 全量 ctest | ✅ **22/22**（18 unit + 2 gui + 1 e2e + fixtures，271 s） |
| 严格 lint | ✅ 7/7、0 findings（含 clang-tidy、`--strict-format`） |
| i18n | ✅ 731 键、en/zh 一致、引用齐全 |
| 新增测试 | `tst_zipmini`（Round-4）、`tst_codeshot_ui`、`tst_output_naming`、字幕/分页/命名/向导 GUI 回归 |

---

## 7. 已知限制（明确记录）

- **Windows 下载路径未在真机执行**（后端纯函数单测 + Linux 构建通过；UI 在 Linux Xvfb 截图验证），需 Windows 真机/CI 跑一次下载与安装。
- MKV 软字幕统一 `srt`（ASS/SSA 样式不保留）；MP4 可能仍把首条字幕标为 default（容器限制）；内嵌轨烧录时媒体文件名含撇号仍受 libass filename 限制。
- 无软字幕轨时输出 `-sn` 是新行为（之前可能隐式复制首条内嵌字幕），发布说明需提示。
- mpeg1video/mpeg2video/dnxhd/svq3 的约束提示仍显示后端英文技术文案（已有 i18n 键的编码器已本地化）。
- 自研词法器仍兜底 Markdown/TOML/Dockerfile/PowerShell/Kotlin/Swift/Ruby；QSourceHighlite 实际覆盖约 22 种语言（不是 100+）。
- 批量媒体在文档页/代码页拖入的当前页优先规则已在 GUI 测试覆盖；仍建议 Windows 真机手动过一遍拖放。
