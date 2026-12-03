# FFChan Round-3 近期新功能全链路测试报告（只读）

- 测试员：`features-tester`（Team task `task-3`，只读，未修改任何产品代码/QML/翻译/测试/构建产物，未运行 cmake/ninja/ctest）
- 时间：2026-12-03 17:28 – 19:00（Asia/Shanghai）
- 被测快照：`/tmp/ffchan-r3/FFChan`，sha256 `fa4074b6710befdde3caf426cb6a8ae47e32fed533668c54238fee4e495d988e`（17:26:09 MinSizeRel）。
  - 期间 Lead 告知最终快照为 `/tmp/ffchan-r3/FFChan-final`（sha256 `a2826674…`，17:35:51），二者仅容器徽标差异、与本次被测功能无关；为保持一致性与证据可复现性，全程未切换二进制。
- 环境：Xvfb `:103` 1600×1000×24（**无窗口管理器**）；`QT_QPA_PLATFORM=xcb`、`QT_QUICK_BACKEND=software`、`QT_QPA_PLATFORMTHEME=none`；unset `DBUS_SESSION_BUS_ADDRESS/WAYLAND_DISPLAY/XDG_CURRENT_DESKTOP`；`source tests/support/quiet-audio.env`；`FFCHAN_CONFIG_DIR=/tmp/ffchan-r3-feat/config`（拷入仓库 `ffchan_config.yaml` 跳过向导）；`TMPDIR=/media/Coding/.ffchan-tmp`。
- 截图：`.agents/round3/screenshots/features/`（43 张）；导出产物与临时工程在 `/tmp/ffchan-r3-feat/`。

## 0. 结论摘要

- 新增问题：**P0 = 0，P1 = 0，P2 = 4，P3 = 7**（共 11 条，见 §4）。
- 已端到端跑通（有产物/状态证据）：CodeShot 全流程（打开文件→自动语言→22 语言/10 配色/3 边框→画布锁定与快捷宽度→灯箱→导出 PNG→复制剪贴板→超大文件拒绝）、批量文件条 5 文件、批量转码 5/5 成功且产物可解码、文本右键菜单、单实例对话框、并行队列 2/3 并发与 ETA/进度。
- 用户重点质疑的「CSS 高亮几乎是乱搞、很多格式没被支持」：**部分成立**（详见 §3）——CSS 只对「属性名 + 数字/字符串/注释/at-rule」着色，选择器、`#hex` 颜色、`!important`、`::after`、自定义属性全部与普通文本同色；TOML / CMakeLists.txt / Dockerfile 自动识别为 **Plain Text**（完全无高亮），SCSS/SASS/LESS 套用 CSS 词法。
- 历史 infra 相关项：并发数上限 1..6 vs 后端 1..8 **仍存在**（动态确认）；单实例锁不区分 `FFCHAN_CONFIG_DIR` **仍存在**（代码确认 + 动态复现）；P1-3/P1-4/P2-1/P2-2/P2-6 本次**未动态覆盖**（未制造失败/退出/冲突场景）。

## 1. 功能矩阵

| # | 功能 | 入口 | 步骤 / 结果 | 产物 / 证据 | 截图 |
|---|---|---|---|---|---|
| 1 | CodeShot 页面 | 侧边栏「代码截图」（索引 3） | 页面加载：左编辑器（语言/Tab/统计）+ 右预览与参数；默认示例 C++ 自动识别、窗口标题 `codeShot.cpp` | — | 01 |
| 2 | 打开代码文件 | 顶部「打开代码文件」 | 选择 `/tmp/.../demo.py`（854 B，中文+UTF-8）：语言自动切 **Python**，窗口标题自动变 `demo.py`，状态「已加载 demo.py」，预览 654×986；中文注释/字符串正常渲染 | `02` | 02 |
| 3 | 22 语言切换 | 编辑器顶部「语言」下拉 | 下拉可滚动，可选项与 `CodeShotService::allLanguages()` 一致（22 项）；切换后行内 token 颜色即时变化 | 代码枚举 22 | 03 |
| 4 | 10 配色切换 | 右栏「配色方案」 | 下拉列出 One Dark/Dracula/Monokai/GitHub Dark/GitHub Light/Nord/Solarized Dark/Solarized Light/Tokyo Night/Catppuccin Mocha；选 Dracula 后色板圆点变粉/黄/绿/紫 | 导出图背景/ token 色随之改变（PIL 采样：One Dark bg `33,37,43` → Dracula `33,34,44`） | 05、06、41、42 |
| 5 | 3 边框 | 右栏「边框样式」 | 纯色/圆角卡片/窗口（窗口含红黄绿交通灯+标题栏），当前「窗口」渲染正确 | 01/02/41 | 04 |
| 6 | 行号/字体/字号/内边距/Tab/标题 | 右栏对应控件 | 行号开关 ON 时导出图含 1..N 行号；字体下拉列出系统字体（默认 `JetBrainsMono Nerd Font`）；字号 15px、内边距 26px、Tab 4；窗口标题随文件自动填写 | 41 图行号与标题 `main.rs` | 07 |
| 7 | 编辑器实时高亮 | 透明 TextArea + 富文本 Text 叠加 | 打开文件/切换语言/主题后富文本层重绘正确；**键盘输入无法在本环境验证**（见 §8） | 03/18/19/25/26/27 | — |
| 8 | 画布自动 | 「画布」宽度/高度留空 | 打开 `main.rs` 自动 702×495；打开 `demo.py` 654×986 | 07 | 07 |
| 9 | 比例锁定联动 | 「锁定比例」开关 ON | 宽度 1280 → 高度自动 903；宽度 5120 → 高度 3610（预览标签 5120×3610） | 08、09 | 08、09 |
| 10 | 宽高上限 5120 | 直接输入宽度 6000 | 预览/导出逻辑尺寸被钳到 **5120×4231**（高度仍按 6000 计算），输入框保留 6000（见 FEAT3-05） | 10 | 10 |
| 11 | 常用宽度快捷按钮 | 自动/1280/1920/2560 | 点击 1280/1920 均正确联动高度并刷新预览与导出尺寸 | 08 | 08 |
| 12 | 预览（image://codeshot，≤1600） | 右栏「预览」 | 预览按 panel 显示；标签显示逻辑导出尺寸（与实际导出像素一致，如 1920×1354） | 41 尺寸一致 | 07/09 |
| 13 | 灯箱 | 点击预览图 | 全窗口灯箱：Dracula 背景、4 行/14 行内容、底部居中「1920 × 1354 px」、右上关闭；**Esc 可关闭**（背景/关闭按钮未单独点测） | 11 | 11 |
| 14 | 导出 PNG | 底部「导出图片」→ 保存对话框 | 导出到 `/tmp/ffchan-r3-feat/out/codeshot-1920.png`：PIL 读取 **1920×1354 RGBA**，内容完整（行号/窗口边框/Rust 高亮/中文任务字符串），与预览逻辑尺寸一致；换 Dracula 后再导出 `42` 为 1920×1354 且配色变化 | 41、42 | 11、15 |
| 15 | 复制到剪贴板 | 底部「复制图片」 | 绿色状态「图片已复制到剪贴板」；系统无 xclip 无法二次读回（见 §8） | 12 | 12 |
| 16 | >512KB 拒绝 | 打开 `huge.py`（669,300 B） | 红色状态「无法打开文件: 文件大于 512 KB」，编辑器保持原文件不变 | 13 | 13 |
| 17 | 长文件（3200 行/77KB） | 打开 `mid.py` | 高亮正常；但自动画布塌缩为 **23×5120**，预览空白，导出 PNG 23×5120（文字约 1px）→ FEAT3-01 | 14、43 | 14 |
| 18 | 批量文件条 | 音视频页「浏览」/「更换」多选 | 选中 5 个不同容器/编码文件（HEVC mp4 / H.264 mp4 / 10-bit mkv / VP9 webm / yuv444 mkv），文件条显示「批处理 · 5」+ 每项 `×` + 「同源文件目录 / + 添加 / 清空」 | 29、30、31 | 29–32 |
| 19 | 条目删除 | 文件条 `×` | 单击 `×` 删除对应项，计数 5→4→3→2；删除后其余参数（MP4 容器/目标码率 4000/编码器）保持不变 | 26/28 | 30 |
| 20 | 删到只剩 1 个 | 继续删除 | 剩 1 个时**整个批量条消失**（无法继续添加/清空，需右上「更换」）；当前文件参数保留（符合历史 P2-8 修复预期）→ FEAT3-08 | 32 | 32 |
| 21 | 批量转码 | 设置输出目录 `/tmp/ffchan-r3-feat/out/media` → 「全部加入队列 (5)」 | 5 个任务全部「已完成 · 处理完成」；参数共用（MP4 / H.264 / 目标码率控制）；输出 `*_out.mp4` 命名；`ffprobe` 校验 5/5 可解码、h264、时长 2.000s、分辨率与源一致 | `/tmp/ffchan-r3-feat/out/media/*.mp4`；33 | 33 |
| 22 | 输出命名 | 设置页「默认输出命名规则」示例 `sample_01 → sample_01_out.mp4` | 源 `sample_hevc_out.mp4` 输出为 `sample_hevc_out_out.mp4`（双 `_out`）→ FEAT3-07 | ls + ffprobe | — |
| 23 | 文本右键菜单 | 输出文件夹输入框右键 | 菜单：撤销(灰)/重做(灰)/剪切/复制/粘贴/删除/全选，中文文案，禁用态正确；Esc/点外行为未单独验证（键盘限制） | 38 | 38 |
| 24 | 单实例 | 同 `FFCHAN_CONFIG_DIR` 启动第二个进程 | 第二个进程弹 390×164 对话框「FFChan 已在运行 / 一次只能运行一个 FFChan 进程，请切换到已打开的窗口。/ 我知道了」，点击后进程退出；**不激活已有窗口**；不同配置目录**也不能并行**（锁路径只按 homePath）→ FEAT3-06 | 36、37 + `src/main.cpp:33-40` | 36、37 |
| 25 | 并行队列 | 3 个 40s 长片入队（默认并发 2） | 0.7s 快照：2 行「正在处理 · 0%」+ 1 行「排队中」；1.2s 后两行分别 66%/71%，显示「剩余 1s」、fps、速度；运行行有暂停(⏸)/停止(⏹)，排队行只有停止 | 34、35 | 34、35 |
| 26 | 并发数设置 | 设置页「并发任务数」 | 下拉只有 1..6，当前 2；后端 `TaskQueueManager` 钳制 1..8 → FEAT3-10 | 39、40 + `SettingsPage.qml:637` | 39、40 |
| 27 | 硬件解码开关 | 音视频页「启用硬件解码」 | 关闭后显示「软件解码」，但视频编码器仍为 `h264_vaapi (硬件)`、命令预览仍带 `-vaapi_device`，无软件编码自动回退提示 → FEAT3-09 | 28、29 | 29 |
| 28 | 设置页硬件信息 | 设置页 | 「硬件加速 AMD · 已检测到硬件编码器: 2」（h264_vaapi / hevc_vaapi），VA-API 设备 `/dev/dri/renderD128` | 39 | 39 |

## 2. CodeShot 高亮覆盖率专项（Lead 追加）

### 2.1 语言表（`allLanguages()`，共 22 项）

`C++`、`C`、`Python`、`JavaScript`、`TypeScript`、`Java`、`C#`、`Go`、`Rust`、`Kotlin`、`Swift`、`PHP`、`Ruby`、`HTML`、`XML`、`CSS`、`JSON`、`YAML`、`Shell`、`SQL`、`Markdown`、`Plain Text`。
语言下拉可滚动浏览（03）；本次视觉核验 11 门（Python/CSS/JSON/YAML/HTML/Markdown/Rust/SQL/Shell/TOML→Plain/C++），其余通用词法族按代码核验。

### 2.2 逐语言视觉核验

| 语言 | 文件/自动识别 | 高亮结果 | 结论 |
|---|---|---|---|
| Python | `demo.py` → Python | 关键字紫、字符串绿、注释灰、数字橙、中文正常；跨行 docstring 第一行绿、后续行是否保持绿**未能确认**（截图分辨率下中间行偏灰） | 可用 |
| CSS | `style.css` → CSS | 属性名青色、数字/单位橙、字符串绿、注释灰、`@media/@import/supports/keyframes` 关键字色、`url()/linear-gradient()` 函数蓝；**选择器/伪类/`#hex`/`!important`/`--var` 不着色** | 覆盖不足（FEAT3-02） |
| JSON | `data.json` → JSON | 键青色、字符串绿、数字/布尔橙；中文值正常 | 可用，质量好 |
| YAML | `config.yaml` → YAML | 键青色、注释灰、数字橙 | 可用，质量好 |
| HTML | `page.html` → HTML | 标签/DOCTYPE 紫蓝、属性名青、字符串绿、注释灰 | 可用 |
| Markdown | `readme.md` → Markdown | 标题/粗体/链接/行内代码均与正文同色；仅代码围栏内的注释显示灰色 | 偏弱（FEAT3-04） |
| Rust | `main.rs` → Rust | `use/struct/fn/let/mut/for/in/as` 紫、类型/宏名青、数字橙、`#[derive]` 紫、字符串绿、中文串正常 | 可用 |
| SQL | `query.sql` → SQL | 关键字蓝、字符串绿、数字橙、`--` 注释灰 | 可用 |
| Shell | `build.sh` → Shell | `if/then/fi` 关键字蓝、`$变量` 青、`echo` 函数色、`#` 注释灰 | 可用 |
| C++ | 默认示例 → C++ | 关键字/类型/字符串/注释/预处理均分色 | 可用 |
| TOML | `data.toml` → **Plain Text** | 完全无高亮 | 不支持（FEAT3-03） |
| Dockerfile | `Dockerfile`（无扩展名）→ **Plain Text** | 完全无高亮 | 不支持（FEAT3-03） |
| CMake | `CMakeLists.txt` → **Plain Text** | 完全无高亮 | 不支持（FEAT3-03） |

### 2.3 CSS 细项结论（对应 15–17 截图）

- **会被着色**：属性名（标识符后紧跟 `:`，`Role::Type`）、数字与单位（`12px`/`.25s`/`135deg`/`0%`）、字符串（含字体名）、`/* */` 注释、`@media/@import/@supports/@keyframes`（关键字色）、`url()`/`linear-gradient()`（函数蓝）。
- **不会着色（与正文同色）**：`body`、`.btn.primary`、`#id`、`:hover`、`::after`、`[data-state="active"]` 选择器部分；`#4f8cff/#1b1e28/#fff` 颜色值；`!important`；自定义属性 `--brand/--radius`；`>` 组合符。
- 说明：CSS 有高亮，但不是「乱搞」到全错；问题是**结构相关的选择器与颜色值全部无色**，视觉上大片同色，用户感知为「几乎没有高亮」。同时 SCSS/SASS/LESS 复用 CSS 词法，`$var`、嵌套选择器、`@mixin/@include` 的着色不可靠。

### 2.4 扩展名 → 语言映射（`languageForPath()`）

- 已覆盖：`c/h/cc/cpp/cxx/hpp/hxx`→C++，`py/pyw`，`js/mjs/cjs/jsx`，`ts/tsx`，`java`，`cs`，`go`，`rs`，`kt/kts`，`swift`，`php`，`rb`，`html/htm`，`xml/svg/xaml`，`css/scss/sass/less`，`json`，`yaml/yml`，`sh/bash/zsh/fish`，`sql`，`md/markdown`。
- **缺失且常见**：`.toml`、`.ini`、`.cfg`、`.conf`、`.env`、`.cmake`、`.mk`；无扩展名文件 `Dockerfile`、`CMakeLists.txt`（后缀 `txt`）、`Makefile`、`Caddyfile`；`.ps1`、`.dart`、`.scala`、`.lua`、`.pl`、`.r`、`.m/.mm`、`.zig`、`.ex/.exs`、`.hs`、`.vue`、`.svelte`、`.graphql`、`.proto`、`.diff/.patch`、`.tex`、`.asm/.s`。全部静默落到 `Plain Text`，UI 无「不支持」提示。

## 3. 新问题表（FEAT3-）

| ID | 级别 | 标题 / 位置 | 复现 | 期望 vs 实际 | 证据 |
|---|---|---|---|---|---|
| FEAT3-01 | **P2** | CodeShot 长文件自动画布塌缩为 23×5120（`CodeShotService::logicalCanvasSize` 等比缩放 + 5120 上限） | 打开 `mid.py`（77,779 B，约 3200 行）→ 画布自动 | 期望：自动尺寸下内容可读（或分页/提示超长）；实际：`baseWidth≈119` 按 maxScale 缩到 **23 px 宽**，预览空白，导出 `43-artifact-longfile-23x5120.png` 为 23×5120、文字约 1px，无任何提示 | 14、43 |
| FEAT3-02 | **P2** | CSS 高亮覆盖不足（`lexGenericLine` 的 `cssProps` 仅「标识符+冒号」） | 打开 `style.css`（15 选择器/伪类/hex/`!important`） | 期望：选择器、`#hex`、`!important`、`--var` 至少分色；实际：全部与正文同色，仅属性名/数字/字符串/注释/at-rule 有色 | 15、16、17 |
| FEAT3-03 | **P2** | 常见格式不支持且静默识别为 Plain Text；SCSS 复用 CSS 词法 | 打开 `data.toml`、`Dockerfile`、`CMakeLists.txt` | 期望：TOML/CMake/Dockerfile 有基础高亮或明确提示「不支持」；实际：语言=Plain Text，零高亮；SCSS 的 `$var`/嵌套/指令无法正确着色 | 20、21、22 |
| FEAT3-04 | P3 | Markdown 高亮偏弱（`markdown` 模式） | 打开 `readme.md` | 期望：标题/粗体/链接/行内代码/列表分色；实际：仅代码围栏内注释灰，其余同色 | 23 |
| FEAT3-05 | P3 | 画布输入超 5120 未回写且锁定比例失真 | 宽度输入 `6000` | 期望：输入回写/钳为 5120，高度按真实比例；实际：输入框保留 6000，逻辑画布 5120×4231，宽高比≠内容比例（1.417），内容按 fit 缩放后左右留白 | 10 |
| FEAT3-06 | **P2** | 单实例锁忽略 `FFCHAN_CONFIG_DIR`，不同配置目录也不能并行；对话框不激活已有窗口（`src/main.cpp:33-40`） | 同 `FFCHAN_CONFIG_DIR` 启动第二个实例；再换一个全新配置目录启动 | 期望：同目录时提示并可切换/激活已有窗口；不同目录允许并行。实际：锁文件 `QDir::temp()/ffchan_instance_<hash(homePath)>.lock` 只按 homePath，**任意第二个 FFChan 都弹「已在运行」**；仅提示文案，不激活已有窗口；点「我知道了」后新进程退出 | 36、37 |
| FEAT3-07 | P3 | 批量输出对已含 `_out` 的源文件产生双重后缀 | 源 `sample_hevc_out.mp4` → 输出 `sample_hevc_out_out.mp4` | 期望：`sample_hevc_out_out` 去重或提示；实际：直接追加 | ffprobe/ls（§1 #22） |
| FEAT3-08 | P3 | 批量条删到只剩 1 个文件时整条消失，无法继续添加/清空 | 连续点 `×` 直到 1 个 | 期望：保留批处理区（或明确提示回到单文件模式）；实际：批处理区整体隐藏，仅右上「更换」可再选文件；参数本身保留 | 32 |
| FEAT3-09 | P3 | 关闭「启用硬件解码」后编码器仍为 `h264_vaapi`，命令仍带 `-vaapi_device`，无软件回退提示 | 音视频页关闭硬件解码 | 期望：编码器列表/命令随之切换或明确区分「解码≠编码」；实际：仅解码文案变「软件解码」，编码器与命令不变 | 28、29 |
| FEAT3-10 | P3 | 并发数 UI 上限 1..6，后端 1..8（`SettingsPage.qml:637` vs `TaskQueueManager`） | 设置页打开「并发任务数」 | 期望：1..8 一致；实际：下拉仅 1..6；配置为 7/8 时显示被钳到 6，改一次即写回 6 | 39、40 |
| FEAT3-11 | P3 | CodeShot 字体选择为普通 `AppComboBox`（系统字体列表），无搜索/预览/专用字体框 | 右栏「字体」 | 用户要求「同款专用字体选择框（搜索+预览）」；当前：`codeShot.fontFamilies()` 全量系统字体 + 默认等宽字体，可滚动查找，无搜索、无示例预览 | 07、44 |

## 4. 历史相关项复核（`.agents/review/infra.md` + `.agents/CODESHOT_REPORT.md`）

| 历史项 | 内容 | 本次结论 | 证据/说明 |
|---|---|---|---|
| infra P1-3 | 失败/取消清理输出会删运行前已存在的用户文件 | **未动态覆盖**（未制造 ffmpeg 早失败场景）；代码未见修复痕迹 | 建议 Lead 的 ctest/infra 侧补 |
| infra P1-4 | output==input 不校验，`-y` 截断源 | **未动态覆盖**（未把输出设为输入，避免损坏仓库素材） | 静态仍存在 |
| infra P2-1 | 图像/文档任务占槽位但单线程池串行，暂停/取消死按钮 | **媒体任务未复现**：3 任务 @并发 2 → 2 运行 + 1 排队，暂停/停止按钮均显示；image/doc 未测 | 34、35 |
| infra P2-2 | 覆盖冲突不检查队列内同路径、rename 不预留 | **未动态覆盖** | — |
| infra P2-6 | 退出等待 worker，进程残留 | **未动态覆盖** | — |
| infra P3-1（Lead 清单）/ P2-5 附带 | 并发数 UI 1..6 与后端 1..8 不一致 | **仍存在（已动态确认）** | 39、40 + `SettingsPage.qml:637`、`TaskQueueManager` 钳制 |
| infra P3-6 | `runSingleInstanceDialog` 未注册 `appVersion`，单实例上下文缺失 | **仍存在（潜伏）**：对话框正常显示中/英文案与按钮，但 `Loader.cpp:189-216` 上下文仅注册 i18n/theme；当前 QML 未使用 appVersion | 37 + 代码 |
| CODESHOT_REPORT 22 语言/10 配色/3 边框 | 交付声明 | **属实**（22/10/3 已核验） | 03/05/06 |
| CODESHOT_REPORT 预览 ≤1600、灯箱、导出按目标尺寸、复制、>512KB 拒绝、60k 高亮回落 | 交付声明 | **属实**，但长文件自动画布未在报告中覆盖，实际塌缩 | 11/12/13/14/41 |
| AGENTS「超大文本回落为纯文本」 | 文档声明 | `highlightHtml()` 在 `>300000` 字符返回空；QML 在 `>=60000` 字符改为防抖刷新（`highlightTimer`），并非立即回落；`readCodeFile` 512 KB 拒绝 | `CodeShotService.cpp:1610`、`CodeShotPage.qml:482` |

## 5. 待用户权衡 / 待改造（不算缺陷）

1. **CodeShot 字体选择框**：用户要求与字幕字体一致的「专用字体选择框（列出系统已安装字体、可搜索、可预览）」。当前为普通下拉（系统字体全量、无搜索/预览）。属功能改造，需用户确认样式与范围（是否复用字幕字体组件、是否记住最近使用）。
2. **CSS/SCSS 高亮深度**：是否引入选择器/颜色值/`!important` 规则，以及是否为 SCSS 单独建词法（变量/嵌套/指令）；是否允许引入轻量高亮库（当前项目约定零第三方依赖）。
3. **缺失语言优先级**：建议至少补 TOML、CMake、Dockerfile、INI、PowerShell、Makefile；是否同时补 `.env`/`.diff`/`.proto`。
4. **长文件策略**：超大代码（>5120 高度）是「等比缩到不可读」还是「按页/按块导出」或「限制并提示」。
5. **并发数上限**：UI 是否直接开放 1..8（与后端一致）。
6. **批量命名规则**：源名已含 `_out` 时是否去重/提示。

## 6. 截图与产物索引（`.agents/round3/screenshots/features/`）

| 文件 | 内容 |
|---|---|
| 01-codeshot-default.png | CodeShot 页面默认（C++ 示例、窗口边框、预览 627×686） |
| 02-codeshot-open-py-auto-lang.png | 打开 demo.py：自动 Python、标题 demo.py、中文渲染 |
| 03-language-dropdown.png | 语言下拉（可滚动，22 项） |
| 04-frame-dropdown.png | 边框下拉：纯色/圆角卡片/窗口 |
| 05-theme-list-10.png | 配色下拉（10 套） |
| 06-theme-dracula-selected.png | 选中 Dracula 后色板变化 |
| 07-canvas-auto-quickwidth.png | 画布自动 + 快捷宽度 + 字体/字号/内边距 |
| 08-canvas-1280x903.png | 1280 px → 1280×903 联动 |
| 09-canvas-5120x3610.png | 5120 px → 5120×3610 |
| 10-canvas-6000-clamped.png | 输入 6000 → 逻辑 5120×4231（FEAT3-05） |
| 11-preview-lightbox.png | 全窗口灯箱 1920×1354 px |
| 12-copy-clipboard-status.png | 「图片已复制到剪贴板」 |
| 13-open-512kb-reject.png | 「无法打开文件: 文件大于 512 KB」 |
| 14-longfile-auto-23x5120.png | mid.py 自动画布 23×5120、预览空白（FEAT3-01） |
| 15-css-editor.png / 16-css-zoom-head.png / 17-css-zoom-body.png | CSS 编辑器与两段放大（选择器/hex/!important 无色） |
| 18-json.png / 19-yaml.png | JSON / YAML 高亮 |
| 20-toml-plaintext.png / 21-dockerfile-plaintext.png / 22-cmakelists-plaintext.png | 三种格式被识别为 Plain Text（FEAT3-03） |
| 23-markdown.png / 24-html.png / 25-rust.png / 26-sql.png / 27-shell.png | 其余语言高亮 |
| 28-lang-montage.png | 8 语言拼接对照 |
| 29-batch-multiselect-dialog.png | 多选文件对话框（4 选中） |
| 30-batch-strip-4.png / 31-batch-strip-5.png | 批量条 4/5 项、删除入口、清空 |
| 32-batch-one-file-left.png | 删到 1 个后批量条消失、参数保留（FEAT3-08） |
| 33-queue-5-completed-flyout.png | 5 任务「已完成 · 处理完成」+ 日志/打开/重试/删除 |
| 34-queue-concurrent-2-of-3.png | 2 运行 + 1 排队（默认并发 2） |
| 35-queue-progress-eta.png | 66%/71%、剩余 1s、fps、速度 |
| 36-single-instance-two-dialogs.png | 两个第二实例各弹「已在运行」 |
| 37-single-instance-dialog.png | 单实例对话框全文案 |
| 38-context-menu-textfield.png | 文本框右键菜单（撤销/重做禁用） |
| 39-settings-queue-section.png | 设置页：历史/覆盖警告/并发数/命名规则/硬件编码器 2 |
| 40-concurrency-options-1-6.png | 并发数选项仅 1..6（FEAT3-10） |
| 44-font-combo.png | CodeShot「字体」下拉现状（系统字体、无搜索/预览） |
| 41-artifact-codeshot-1920x1354.png | 实际导出 PNG 1920×1354 |
| 42-artifact-codeshot-dracula.png | Dracula 导出 PNG |
| 43-artifact-longfile-23x5120.png | 长文件自动导出 23×5120（FEAT3-01） |

其他产物：`/tmp/ffchan-r3-feat/out/media/*.mp4`（5 个批量转码产物）；`/tmp/ffchan-r3-feat/code/*`（测试源码）；日志 `/tmp/ffchan-r3-feat/app.log`。

## 7. 未覆盖项与限制

1. **键盘输入类交互无法动态验证**：本机 Xvfb `:103` 无窗口管理器（mutter 51 仅 Wayland、无法接管 X11），QML 窗口拿不到键盘激活态（Qt Widgets 文件对话框可正常输入）。受影响：编辑器输入跟手性/实时高亮、手动修改窗口标题、右键菜单的剪切/粘贴/全选实际行为、Esc/点背景关闭菜单。右键菜单的**菜单项与禁用态**已截图确认。
2. **灯箱**仅验证 Esc 关闭，未单独点「关闭」按钮与背景区域。
3. **向导**：`DocEngineWizardDialog` / `LinuxFFmpegWizardDialog` 未打开测试（时间与优先级原因）；未触发 `installing` 状态。
4. **并行队列**：未测 1/3/8 并发、暂停→恢复、取消、失败重试、删除到回收站、历史重启恢复（未完成任务转「已中断」）、覆盖冲突提示；仅验证默认并发 2 下的并发/进度/ETA 与 5 任务完成。
5. **纯音频合成**（04c7da3）未测（未找到明确入口/时间不足）。
6. **image/doc 任务**（P2-1 串行/死按钮）未测。
7. **剪贴板**：系统无 `xclip/xsel`，仅确认服务返回成功状态与「已复制」文案，未读回位图内容。
8. **Python 跨行三引号**：截图分辨率下仅能确认首行字符串着色，未逐行放大确认后续行是否保持字符串色（源码 `tripleQuotes` 状态在行间传递，倾向正确）。
9. 22 语言中 C/JavaScript/TypeScript/Java/C#/Go/Kotlin/Swift/PHP/Ruby/XML 未逐门视觉核验，仅按通用词法实现核验；如需逐门截图建议下一轮补。
