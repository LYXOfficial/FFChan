# FFChan QML 界面层只读审阅报告

> **Round-4（2026-12-03）**：本清单的条目已在本轮修复（P0/P1 全部，P2/P3 约 90%），逐条状态见 [`FIX_ROUND4.md`](../FIX_ROUND4.md)；原文保留作为问题描述与证据。


- 任务：`task-4`（QML 界面层：MainWindow / 各页面 / 组件）
- 审阅日期：2026-12-03 17:00–17:20（Asia/Shanghai）
- 仓库：`/media/Coding/FFChan`（未做任何 git 操作、未构建、未跑 ctest）
- **只读声明**：本次只创建了本报告文件 `.agents/review/ui.md`，未修改/创建/删除任何源码、配置、测试文件，未读取 `.vscode/`。
- 审阅快照（行号以此为准）：

| 文件 | 行数 | mtime |
| --- | ---: | --- |
| `qml/pages/ConvertPage.qml` | 4323 | 2026-12-03 17:04:47（**审阅期间被外部修改**，见下） |
| `qml/pages/PicturesPage.qml` | 2253 | 2026-12-03 16:14:19 |
| `qml/pages/DocumentsPage.qml` | 1609 | 2026-12-03 16:14:19 |
| `qml/pages/CodeShotPage.qml` | 1170 | 2026-12-03 16:23:01 |
| `qml/pages/SettingsPage.qml` | 858 | 2026-12-03 16:13:30 |
| `qml/MainWindow.qml` | 619 | 2026-12-03 16:14:47 |
| `qml/components/QueueFlyout.qml` | 431 | 2026-12-03 15:24:08 |
| `qml/Wizard.qml` | 473 | 2026-12-03 13:55 |

> ⚠️ `ConvertPage.qml` 在我开始审阅时是 4191 行（16:52），17:04:47 被其他人改成 4323 行。
> 本报告所有行号均在 17:10 前后对**当前文件**重新 `grep` 核对过；若后续再有改动，请以函数名为锚点定位。
> 截图证据分两套：`.agents/screenshots/gui-*.png` 默认用 **software** 后端（`QT_QUICK_BACKEND=software`），
> 而 `gui-gl-*.png` 是 **OpenGL** 后端补拍；`MultiEffect` 只在 OpenGL/RHI 下出图，因此**判断视觉效果时必须看 `gui-gl-*`**。
> 本报告 0.3 节记录了一次因此产生的误判（已排除）。

## 0. 已执行的只读校验

### 0.1 i18n 键一致性（AGENTS.md 中的 python 校验脚本）

```
zh: 526 en: 526
zh-en: []          en-zh: []
used-not-in-zh: []
total used keys: 476
```

结论：**通过**。并且手工补查了脚本覆盖不到的三类动态键，全部存在：
`status.idle/queued/running/paused/completed/failed/cancelled/conflict`、
`wizard.theme.mode.auto/light/dark`、
`codeShot.openError.notFound/tooLarge/binary/unreadable`（C++ `readCodeFile()` 返回的 `errorKey`）。

### 0.2 QML ↔ C++ 属性/方法交叉核对

用脚本剥离字符串字面量后，把 `qml/**/*.qml` 中对上下文对象（`imageService` / `taskQueue` / `ffmpeg` /
`codeShot` / `docService` / `sysfetch` / `theme` / `settings` / `i18n` / `linuxFFmpegSetup`）的**成员访问**
共 2772 处逐个与 C++ 头文件里的 `Q_PROPERTY` / `Q_INVOKABLE` 比对：

- 未声明的属性读取：**0 处**（没有发现会静默创建动态属性的拼写错误）。
- 不可调用的方法：**1 处** —— `taskQueue.setMaxConcurrency(...)`（见 P2-2）。
- 另外人工核对了 `QueueFlyout` 用到的 `modelData.*` 字段与 `TaskQueueManager::tasks()` 的 map 键
  （`id/title/category/inputPath/outputPath/status/progress/message/log/createdAt`）——一致。

> 说明：`qmllint` 1.0（系统 Qt 6.12.1）只是语法校验器，不检查属性是否存在，因此没有用它代替上面的比对。

### 0.3 已排除的疑似问题：`MultiEffect` + `visible: false` 的 source

审阅中曾把 `qml/MainWindow.qml:477` / `qml/components/QueueFlyout.qml:80` 的 `visible: false` 判为会让
`MultiEffect` 输出为空的 P1（悬浮队列按钮不可见、浮层背景卡片不可见）。经复核，**该结论错误，已删除**：

- **实机（OpenGL）截图证明效果正常**：`.agents/screenshots/gui-gl-00-home.png` 右上角「队列」胶囊按钮
  清晰可见且带阴影；`.agents/screenshots/gui-gl-11-queue-flyout.png` 中按钮处于打开态（强调色描边）同样正常。
  lead 已用 `git diff qml/MainWindow.qml` 复核：这段 `MultiEffect` + `visible:false` 在截图生成时（12-03 01:39，
  HEAD 版本）就已存在、并非本次新增改动。说明 Qt 6 的 `MultiEffect` 会把 source 渲染进自己的
  `ShaderEffectSource`（hideSource 语义），source 的 `visible:false` 不影响效果输出。
- **software 后端截图天生没有 MultiEffect 输出**：用 `QT_QUICK_BACKEND=software` 生成的
  `gui-00-home / gui-11 / gui-13 / smoke-07` 中，右上角 200×60 区域是单一纯色（例如 `(246,247,251)`），
  浮层卡片也同样缺失——这是 `MultiEffect` 在该后端不出图，而不是 QML 写错。
  （`smoke-09` 的该区域被 Convert 顶栏按钮占据，无法用同法判读，不计入此证据。）
- **我的最小复现方法无效**：`QT_QPA_PLATFORM=offscreen qml6` 默认也没有可用 RHI，对照组（source 可见、
  把 `MultiEffect` 偏移 200 px）同样渲染不出任何效果输出，所以「不可见 source → 无输出」的结论不成立。
  采样像素里看到的“全黑”只是 contentItem 抓图透明背景的 RGB 转换结果，并非阴影缺失的证据。

**残留风险（非缺陷，仅记录）**：在 `QT_QUICK_BACKEND=software`（远程桌面/无 GPU 虚拟机等）下，
悬浮队列按钮与队列浮层背景会整块消失，只剩不可见热区 + 浮层文字。若产品需要覆盖该环境，建议为这两处
提供不依赖 `MultiEffect` 的降级（例如直接画 `Rectangle` + 简单 `border`）。

---

## 1. 缺陷清单

> **Round-3 复核（2026-12-03 18:25，只读）**：由 [`.agents/round3/ui-ux.md`](../round3/ui-ux.md) 动态 + 源码复核。
> 18 条中 **1 条已修复**（P2-6，动态验证通过）、**1 条前提变化建议重定级**（P2-12：图片任务实际由单线程 workerPool 串行执行，"8 路并发解码 OOM"不成立）、**16 条仍存在**。
> 动态复现：P1-1（Space 无反应）、P2-2（TypeError）、P2-4（切硬件解码 00:02.1→00:00.0）、P2-8（批量删到 1 条参数回退）、P3-1（并发下拉仅 1–6）。
> 新增 2 条 P2（英文界面硬编码中文、h263 静默改 352×288 且无提示）与 3 条 P3；编码约束反馈、拖入清空参数专项见 Round-3 报告第 4/5 节。

严重度定义：P0 = 崩溃/数据丢失；P1 = 功能错误或常见路径失败；P2 = 边界/性能/资源问题；P3 = 轻微。

**统计：共 18 条缺陷（P1 × 1、P2 × 12、P3 × 5）；另有 2 条疑似问题已核实为 false positive，见 0.3 节，不计入统计。**

### P1（1 条）

---

#### P1-1（原 P1-3）`ConvertPage` 里有两个完全相同的 `Space` 快捷键 → 空格播放/暂停失效

- **文件:行号**：`qml/pages/ConvertPage.qml:375-379` 与 `qml/pages/ConvertPage.qml:609-614`
- **触发条件**：进入「音视频」页且已加载媒体（`inputPath.length > 0`），焦点不在文本输入框内，按空格。
- **根因**：两个 `Shortcut` 同时绑定 `Space`（一个写 `sequence: "Space"`，一个写 `sequences: ["Space"]`），并且两个 `enabled` 表达式在常见情况下**同时为真**。Qt 的快捷键系统对同一窗口内同一 key sequence 的多个注册项判定为歧义，**两个都不会触发**，同时控制台会打印 `Ambiguous shortcut overload: Space`。
- **验证**（PySide6 6.11.1，`QWidget` + 两个同序列 `QShortcut` + `QTest.keyClick(w, Key_Space)`）：
  ```
  hits: []          # 两个都没有触发
  ```
- **修复建议**：删除其中一个（保留第 609 行那个，因为它的 `hasOwnProperty("cursorPosition")` 守卫能同时覆盖 `TextInput`（TextField 内部）与 `TextInput`/`TextEdit`（TextArea 内部））；把第 375 行那个删掉，或合并成一个 `Shortcut`。

---

### P2（12 条）

---

#### P2-1 图像/文档任务的「暂停」「取消」按钮是死按钮（QML 与 TaskQueueManager 语义不一致）

- **文件:行号**：`qml/components/QueueFlyout.qml:264-283`（Pause / Resume / Stop 按钮只按 `modelData.status` 判断可见性，不看 `modelData.category`）
- **触发条件**：批量导出图片或转换文档，任务处于 `running`，在队列浮层点「暂停」或「停止」。
- **根因**：图像/文档任务在 `TaskQueueManager::dispatchTask()` 里被投到 `QThreadPool` 执行（`src/core/TaskQueueManager.cpp:569-624`），`Job::process == nullptr`。而 `pauseTask()` 对无 process 的 job 直接 `return`（`src/core/TaskQueueManager.cpp:464`），`cancelTask()` 同样 `return`（`src/core/TaskQueueManager.cpp:502` 注释为 “synchronous jobs cannot be interrupted”）。QML 仍然为这两类任务渲染暂停/停止按钮，点了没有任何反馈、状态也不变；用户会以为已取消，实际任务继续在后台写文件。
- **修复建议**：QML 里对 `modelData.category === "media"` 才显示 Pause/Stop；图像/文档任务要么只显示「移除（完成后）」，要么在 C++ 侧提供 `cancelRequested` 协作式取消标志（`exportImageWithSnapshot` 无法中断，但可以在结束时丢弃结果并标记 cancelled）。
- **同类注释漂移**：`src/core/TaskQueueManager.cpp:464` 注释写 “image/document jobs run on the UI thread”，但实际是 worker 线程（见同文件 577/607 行），建议一并修正。

---

#### P2-2 `taskQueue.setMaxConcurrency()` 不是 `Q_INVOKABLE` → 设置页切换并行数会抛 QML 运行时错误

- **文件:行号**：`qml/pages/SettingsPage.qml:645`
- **触发条件**：设置页把「并行任务数」下拉框从 2 改到 3（任意改动）。
- **根因**：`TaskQueueManager::setMaxConcurrency(int)` 只是普通 public 方法（`src/core/TaskQueueManager.h:73`），没有 `Q_INVOKABLE`/`slots`，moc 不会把它暴露给 QML；QML 调用会得到 `TypeError: Property 'setMaxConcurrency' ... is not a function`。对比同一页面第 598 行 `setHistoryEnabled`、第 618 行 `setOverwriteWarnEnabled` 都是 `Q_INVOKABLE`（`src/core/TaskQueueManager.h:111,115`），只有并行数这一个漏了。
- **影响范围**：设置值本身仍会通过 `settings.set("queue/concurrency", ...)` → `Loader.cpp:168-170` 的 `settingChanged` 连接生效，所以功能“看起来正常”，但每次修改都会打印一条 QML 错误（还会被 GUI 测试当作告警计数）。
- **修复建议**：把 `setMaxConcurrency` 标成 `Q_INVOKABLE`，或 QML 改成属性赋值 `taskQueue.maxConcurrency = idx + 1`（该属性有 `WRITE`，`src/core/TaskQueueManager.h:50`）。

---

#### P2-3 日志面板在每个 stderr chunk 都重取整段日志（每行最多 32 KB × 全部任务行）

- **文件:行号**：`qml/components/QueueFlyout.qml:287`（日志按钮可见性绑定）、`qml/components/QueueFlyout.qml:402`（`TextArea.text` 绑定）
- **触发条件**：任意 FFmpeg 任务运行（FFmpeg 每 0.2–0.5 s 往 stderr 写一行进度/统计）。
- **根因**：C++ 在 `handleJobStderr()` 里对每个 stderr chunk `++m_logRevision; emit logRevisionChanged();`（`src/core/TaskQueueManager.cpp:890-913`，日志上限 32 KB 见 893-895 行，`++m_logRevision; emit logRevisionChanged()` 在 911-912 行）。QML 的这两个绑定都依赖 `taskQueue.logRevision`，于是**每个 chunk** 都会：
  1. 对 `Repeater` 里的**每一行**（不管是否展开）调用一次 `taskQueue.taskLog(modelData.id)` —— 该方法按值返回 `QString`（`src/core/TaskQueueManager.cpp` 中 `taskLog` 返回 `QString`，日志最长 32 KB），即 N 行 × 32 KB 的字符串复制；
  2. 对已展开的行把整段日志重新赋给 `TextArea.text`，触发整段文本重新 layout。
  多任务并行（默认 2，最高 8）时这是持续的 GUI 线程开销，且日志越长越明显。
- **修复建议**：`TaskQueueManager` 增加 `Q_INVOKABLE QString taskLogTail(int id, int maxChars)` 或仅在行展开时做增量追加；或者把 `logRevisionChanged` 改成携带 `(taskId, chunk)` 的增量信号，QML 侧只 append。至少应把 `text` 绑定改为只在 `isLogExpanded(id)` 时求值（用 `Loader`/`active` 控制），并避免 `taskLog().length` 这种整段取值。

---

#### P2-4 暂停状态下切换「硬件解码」会把播放位置重置到 0

- **文件:行号**：`qml/pages/ConvertPage.qml:2782-2799`（`onToggled`），配合 `qml/pages/ConvertPage.qml:1745-1753`（`onPositionChanged` 里的 `pendingFirstFrame` 分支）
- **触发条件**：加载带视频的文件 → 暂停在任意位置（>200 ms）→ 打开视频页的「硬件解码」开关。
- **根因**：`onToggled` 保存 `savedPos = mediaPlayer.position`，重启 MediaPlayer 后 `mediaPlayer.position = savedPos`；由于此时 `wasPlaying === false`，代码走 `convertPage.pendingFirstFrame = true; mediaPlayer.play()`（2797-2798）。随后 `onPositionChanged` 的 `pendingFirstFrame` 分支在拿到首帧后执行 `if (position > 200) mediaPlayer.position = 0`（第 1752 行），把刚恢复的位置又拉回 0。切一次开关 = 丢失播放位置/裁剪点定位，用户需要重新拖时间轴。
- **修复建议**：`pendingFirstFrame` 分支里不要无条件归零；只在“首次加载文件”时归零（可以增加一个 `forceStartAtZero` 标志），或者在 `onToggled` 里把 `savedPos` 保存到独立变量并在 `pendingFirstFrame` 清除后恢复。

---

#### P2-5 「返回原片」丢失播放位置（同一处 `position > 200 → 0`）

- **文件:行号**：`qml/pages/ConvertPage.qml:590-596`（`exitReversePreview` → `loadPlaybackSource(target, savedPosBeforeReverse, false)`）、`qml/pages/ConvertPage.qml:527-541`（`loadPlaybackSource`）、`qml/pages/ConvertPage.qml:1745-1753`
- **触发条件**：开启反向预览（`renderReversePreview`），播放头在 >200 ms 处，点「返回原片」。
- **根因**：`loadPlaybackSource(..., autoPlay=false)` 把 `pendingFirstFrame` 置真并 `play()`；首帧回调里 `if (position > 200) mediaPlayer.position = 0`。另外 `mediaPlayer.source = ...` 之后立刻 `mediaPlayer.position = resumePosMs`（第 535-537 行）在 Qt Multimedia 里对新 source 通常不生效（媒体尚未加载完），所以即使去掉归零逻辑，恢复位置也不可靠。结果：反向预览退出后总是回到片头。
- **修复建议**：在 `onMediaStatusChanged` 的 `LoadedMedia` 之后再执行 `position = resumePosMs`（或在 `pendingFirstFrame` 分支里把 `0` 改成保存的 `resumePos`），并让 `pendingFirstFrame` 只负责“解码首帧后暂停”，不要负责定位。

---

#### ✅ [Round-3 复核：已修复] P2-6 输出文件名输入框的绑定一旦被用户编辑就被破坏 → 换文件后仍显示旧文件名

- **文件:行号**：`qml/pages/ConvertPage.qml:4191-4210`、`qml/pages/PicturesPage.qml:2133-2140`、`qml/pages/DocumentsPage.qml:1496-1503`
- **触发条件**：手动编辑过一次输出名（`onTextEdited` → `applyOutputStem/newPath`），然后通过「更换文件」或拖入新文件加载另一个媒体/图片/文档。
- **根因**：`AppTextField.text:` 是**绑定**（`stripPathExt(outputPath)`），而用户在输入框里打字会由 TextField 内部写 `text` 属性，**QML 会因此移除这条绑定**。之后 `loadInputFile()` → `updateOutputSuggestion()` 只改 `outputPath` 这个属性，输入框不再跟随，于是界面上显示上一个文件的 stem，而真正导出的 `outputPath` 已经是新文件建议值——显示与实际输出不一致。
- **验证方式**：QML 属性绑定的既有语义（控件写自身属性即断绑）；同文件其它输入框（如 `targetSizeField.text`、`widthField.text`）也用“代码里主动同步”回避了同样问题，唯独输出名这一行没有。
- **修复建议**：给输入框一个 `id`，在 `updateOutputSuggestion()`、格式切换、选择目录等所有程序化改变 `outputPath` 的地方显式 `outputStemField.text = stripPathExt(outputPath)`；或者用 `Binding { target: field; property: "text"; value: ...; restoreMode: Binding.RestoreBindingOrValue }` 管理。

---

#### P2-7 起止时间手输没有任何校验（负数 / start > end / 超过时长）直接进入 FFmpeg 参数

- **文件:行号**：`qml/pages/ConvertPage.qml:4009`、`4014`（Trim 页签）、`4136`、`4141`（GIF 页签）
- **触发条件**：在「裁剪/时间」页签或 GIF 页签的手动输入框里输入 `-5`、`abc`、`9999`，或把开始时间填得比结束时间大。
- **根因**：`onEditingFinished: convertPage.startSec = parseFloat(text) || 0`，既没有 `IntValidator`/`DoubleValidator` 也没有 `Math.max(0, Math.min(duration, ...))`；`parseFloat("-5") || 0` 得到 `-5`（负数在 JS 里是 truthy）。随后 `currentArgs()` 直接把 `startTime: startSec` / `endTime: endSec` 传给 `ffmpeg.buildTranscodeArgs`（`qml/pages/ConvertPage.qml:1425-1426`）；`-ss` 负值/`-to` 小于 `-ss` 时 FFmpeg 会失败或产出空文件，而界面没有给出任何前置错误（`validationError` 只在 probe 和预览失败时设置）。
- **修复建议**：给两个字段加 `DoubleValidator { bottom: 0; top: <mediaInfo.duration> }`，并在 `enqueueCurrentTask()` 里校验 `startSec < endSec`（越界时 clamp 或设置 `validationError` 阻止入队）；`parseFloat` 结果用 `isNaN` 显式判断而不是 `|| 0`。

---

#### P2-8 批量列表删到只剩 1 个文件时，所有参数被静默重置

- **文件:行号**：`qml/pages/ConvertPage.qml:1111-1114`、`qml/pages/PicturesPage.qml:505-508`、`qml/pages/DocumentsPage.qml:328-331`（`removeBatchItem` 里 `if (next.length === 1) loadInputFile(next[0])`）
- **触发条件**：批量列表有 2 个文件（已调好裁剪/滤镜/编码/输出名），删除其中一个。
- **根因**：`loadInputFile(path, preserveParams)` 的第二个参数没传 → `preserveParams === false`，会执行 `resetEdits()` / 重置 `startSec/endSec/旋转/裁剪/EQ/混音...`，并且 `userEditedOutputStem = false` 后 `updateOutputSuggestion()` 覆盖 `outputPath`。用户只是移除一个条目，却把为“批量共用参数”做的设置全丢了。同理，`loadInputFiles()` 在只剩一个文件时也是 `requestLoadInputFile(next[0])`（无 preserve）。
- **修复建议**：`removeBatchItem` 的两分支都传 `preserveParams = true`（`loadInputFile(next[0].path, true)`），或者抽出“只切换预览源、不动参数”的函数。

---

#### P2-9 图片页棋盘背景 `Canvas` 尺寸 = 图片尺寸 × 缩放（最大 16×）→ 大图高倍缩放内存/重绘爆炸

- **文件:行号**：`qml/pages/PicturesPage.qml:734-739`（`imgStage.width = singleViewport.dispW`，`dispW = sourceWidth * zoomScale`）、`qml/pages/PicturesPage.qml:742-775`（`Canvas { anchors.fill: parent }` 逐格绘制棋盘）、`qml/pages/PicturesPage.qml:199-202`（`setZoom` 上限 16.0）
- **触发条件**：打开一张 4000×3000 的照片，用滚轮放大到 8–16 倍，或放大后切换明暗主题/调整窗口。
- **根因**：`Canvas` 的后备绘制目标尺寸等于 item 尺寸（`anchors.fill: imgStage`），即 `4000×3000×16 = 64000×48000` 像素。后果分两层：
  1. **分配层**：Canvas 需要按 item 尺寸创建绘制表面（GPU 后端受最大纹理尺寸约束，通常 16384；软件后端则会尝试申请巨型缓冲区）。超过上限时棋盘背景会直接不再显示/绘制失败。
  2. **重绘层**：`onPaint` 里按 12 px 步长双重循环 `fillRect`，单次重绘矩形数约 `w×h/288`；滚轮每滚一格都改 `imgStage` 尺寸 → 触发 `onWidthChanged/onHeightChanged` → `requestPaint()`，在 GUI 线程上做一次这种规模的绘制。也就是说，放大到 8×/16× 后，棋盘背景要么消失，要么每次滚轮都卡一下。
- **修复建议**：棋盘只绘制视口大小（放在 `singleViewport` 上、而不是 `imgStage` 上），或用 `ShaderEffect`/`Texture` 平铺、或用一张 24×24 的小图 `Image { fillMode: Image.Tile }`；并对 `zoomScale` 与 `imgStage` 尺寸加上限。

---

#### P2-10 文档页加载即同步解析/渲染（最长 8 s 级的阻塞）

- **文件:行号**：`qml/pages/DocumentsPage.qml:232`（`const p = docService.previewDocument(inputPath, pageIdx, 16000)`），由 `qml/pages/DocumentsPage.qml:291`（`loadInputFile`）和 `273`（`previewBatchItem`）同步调用
- **触发条件**：加载一个较大/复杂的 PDF（无 Qt PDF 时走 `pdftotext`），或带扫描页的 PDF（走整页渲染）。
- **根因**：`DocumentService::previewDocument()` 是同步实现：Qt PDF 分支会 `pdf.render()` 整页位图（`src/services/DocumentService.cpp:2506-2538`），系统 `pdftotext` 分支在 `src/services/DocumentService.cpp` 里用 `proc.waitForFinished(8000)` 阻塞；这些调用发生在 QML 的 `loadInputFile` / `refreshPreview` 中，即 GUI 线程。文档越大、页越复杂，界面卡顿越久（切换批量条目 `previewBatchItem` 时同样卡）。
- **修复建议**：把首帧/首页预览改到已有 `m_workerPool` 或 `QtConcurrent` 里执行，完成后用信号回填（`requestRichPreview` 已经是异步模式，可以复用）；至少在文档页显示 loading 态（`docService.previewLoading` 已有属性可用但 `previewDocument` 路径没有驱动它）。

---

#### P2-11 代码截图页每次按键同步做整篇语法高亮（≤60 000 字符）

- **文件:行号**：`qml/pages/CodeShotPage.qml:480-486`（`onTextChanged`）→ `qml/pages/CodeShotPage.qml:105-111`（`refreshHighlight()` → `codeShot.highlightHtml(...)`）
- **触发条件**：打开或粘贴一个接近阈值（例如 40–60 KB）的代码文件后持续输入。
- **根因**：阈值是 `editor.text.length < 60000`，小于阈值时**每次 `textChanged` 都同步调用 C++ `highlightHtml()`**，对整篇文档重新做词法分析并生成整段 HTML 字符串；随后富文本 `Text` 立刻重新排版。60 KB 源码在普通机器上通常是几十毫秒级，连续输入会明显掉帧；阈值附近还会出现“刚好小于阈值时每键全量、超过后走 120 ms 定时器”的突变。
- **修复建议**：统一走已有的 `highlightTimer`（120–200 ms 防抖），不要对“小于阈值”的文本做每键同步高亮；或只重算可见行/改动行。

---

#### ⚠️ [Round-3 复核：前提变化，建议重定级 P3] P2-12 图片批量导出并发解码无内存上限

- **文件:行号**：`qml/pages/PicturesPage.qml:2225-2239`（批量循环 `taskQueue.enqueueImageTask(...)`），C++ 侧 `src/core/TaskQueueManager.cpp:569-594`（每个 image 任务在 `m_workerPool` 里独立解码 + 处理）
- **触发条件**：设置「并行任务数」为 8，批量导出一批 5000 万像素级照片（例如 8K 或扫描图）。
- **根因**：`ImageService::exportImageWithSnapshot()` 对每个 batch 文件都会在 worker 里完整 `decodeImageFile()`（`src/services/ImageService.cpp:1216-1223`），再叠加 process/crop/rotate 的多份 `QImage` 副本；`TaskQueueManager` 只按 `m_maxConcurrency`（QML 可设到 8）限制并发，没有任何按像素/字节的内存配额。按单张 ARGB32 8000×6000 ≈ 192 MB 估算，8 路并发很容易达到数 GB 峰值，触发 OOM 或整机卡死。
- **修复建议**：对 `category === "image"` 的任务串行化（或按 `maxConcurrency` 之外再单独限制为 1–2），或在 `dispatchTask` 里按预计解码内存排队；QML 侧也可以在批量图片导出前把并行数临时降为 1。

---

### P3（5 条）

---

#### P3-1 设置页「并行任务数」只提供 1..6，C++ 实际支持 1..8

- **文件:行号**：`qml/pages/SettingsPage.qml:637`（`model: ["1".."6"]`）、`qml/pages/SettingsPage.qml:640`（`Math.min(6, saved)`）
- **触发条件**：配置文件里已有 `queue/concurrency: 8`（例如手工编辑或旧版本），或用户需要 7/8 路并发。
- **根因**：`TaskQueueManager::setMaxConcurrency()` 的合法范围是 `qBound(1, value, 8)`（`src/core/TaskQueueManager.cpp:360-361`），而 QML 的下拉框只有 6 项，且初始化时把已保存的 8 夹到 6 → 显示与实际运行值不一致（显示 6、实际 8）。
- **修复建议**：对齐成 1..8（或在 C++ 侧改为 1..6 并同步更新 AGENTS.md 的范围说明）。

---

#### P3-2 命名规则「恢复默认」后，输入框仍显示旧文本

- **文件:行号**：`qml/pages/SettingsPage.qml:764`（`text: namingCard.namePattern`）、`qml/pages/SettingsPage.qml:779`（`text: namingCard.nameReplace`），重置按钮在 `qml/pages/SettingsPage.qml:741-751`
- **触发条件**：先在「输出命名规则」里手动改了 pattern/replace，再点「重置」。
- **根因**：同 P2-6，输入框的 `text` 绑定在用户编辑后被移除；重置按钮只改 `namingCard.namePattern/nameReplace` 与 `settings`，输入框文本不会刷新 → 界面显示用户旧值，实际生效的是 `(.+) / \1_out`，两者不一致。
- **修复建议**：给两个输入框加 `id`，在重置按钮里显式赋 `text`；或统一用 `Binding` 管理。

---

#### P3-3 所有 `PillButton` / 侧边导航都没有键盘可达性与无障碍信息

- **文件:行号**：`qml/components/PillButton.qml:76-82`（只用 `MouseArea` 响应点击，没有 `activeFocusOnTab`/`Keys`/`Accessible.*`），`qml/MainWindow.qml:299-300`（导航项用 `HoverHandler` + `TapHandler`）
- **触发条件**：纯键盘操作，或使用屏幕阅读器。
- **根因**：`PillButton` 是 `Rectangle` + `MouseArea`，不可获得焦点，Tab 无法遍历；没有 `Accessible.role`/`Accessible.name`，读屏软件拿不到“按钮/名称/禁用态”。`MainWindow` 的 6 个导航项同样只有 `TapHandler`。叠加 P1-1（空格快捷键失效）后，纯键盘用户基本无法操作播放与主界面导航。
- **修复建议**：至少在 `PillButton` 上设 `activeFocusOnTab: enabled`、`Keys.onSpacePressed/onReturnPressed` 转发 `clicked()`、`Accessible.role: Accessible.Button` 与 `Accessible.name: text`；导航项改成 `Button`/`AbstractButton` 派生或在 `TapHandler` 之外补 `Keys`。

---

#### P3-4 预设应用到不存在的编码器时静默落到列表第 0 项

- **文件:行号**：`qml/pages/ConvertPage.qml:1282`（libx264）、`1287`（libx265）、`1292-1293`（copy）、`1294-1295`（audio_mp3）
- **触发条件**：本机 FFmpeg 未编译 `libx265` 时，从首页点「高压缩 H.265」预设。
- **根因**：`videoCodecBox.currentIndex = Math.max(0, findCodecIndex(videoCodecOptions, "libx265"))`；`findCodecIndex` 找不到时返回 `-1`，`Math.max(0, -1)` = 0，于是静默选中列表第一项（可能是硬件编码器或某个 `copy`），用户以为应用了 H.265。`applyPreset` 没有校验也没有回退提示。
- **修复建议**：`findCodecIndex` 返回 `-1` 时不要赋值，或回退到 `defaultVideoCodecIndex()` 并通过 `validationError` 提示“本机 FFmpeg 不支持 libx265”。

---

#### P3-5 修改容器/编码器不会置脏，加载新文件时不会弹「放弃修改」确认

- **文件:行号**：`qml/pages/ConvertPage.qml:650-661`（`selectContainer` 不设 `hasUnsavedChanges`）、`qml/pages/ConvertPage.qml:878-891`（`requestLoadInputFile` 只在 `hasUnsavedChanges` 时确认）
- **触发条件**：只改了输出容器/视频编码器/码率/分辨率（没动裁剪、滤镜、EQ），然后拖入另一个文件。
- **根因**：`hasUnsavedChanges = true` 只出现在 trim/裁剪/旋转/滤镜/EQ/混音/输出尺寸等控件（见 2077、2378、3057、3157-3201、3639-3884、3921 等行），容器、编码器、CRF、码率、GIF 设定、帧率等都不置脏；`loadInputFile(preserveParams=false)` 会把它们全部重置且不提示。设置项 `open/confirm-clear`（默认 true）对这类“参数丢失”不生效。
- **修复建议**：要么把这些选择也纳入 `hasUnsavedChanges`，要么把 `requestLoadInputFile` 的确认条件改为“页面已加载文件且 `dropClearParams()` 为真”，而不是只依赖 `hasUnsavedChanges`。

---

## 2. 可维护性建议（非缺陷）

1. **`MultiEffect` 与截图/降级策略**：仓库仅在 `MainWindow.qml`、`QueueFlyout.qml` 两处使用 `MultiEffect`，写法正确（见 0.3 节）。但 `MultiEffect` 依赖 RHI，software 后端下整块不渲染，而 GUI 测试默认就是 software 后端——建议给“依赖 `MultiEffect` 的视觉”保留一条 OpenGL 截图通道（现有 `gui-gl-*` 的做法可复用），或在组件里加 `QT_QUICK_BACKEND` 判断的无效果降级。
2. **`(i18n.locale, i18n.tr("..."))` 的逗号表达式**：全仓库 630 处 `i18n.locale` 都是这个写法（借 `locale` 变化强制重新求值），可读性差且容易被静态检查误判。建议在 `Translator` 上暴露一个 `Q_INVOKABLE QString t(const QString &key)`（它本身就在 `localeChanged` 时触发重算）或在 QML 里用 `i18n.tr(...)` 配合 `Binding`；至少加注释说明这是“依赖 locale 的刷新技巧”。
3. **`TaskQueueManager.cpp:464` 注释与实现不符**（“UI thread” vs QThreadPool），会误导后续维护者（见 P2-1）。
4. **`MainWindow.qml:220` / `SettingsPage.qml:833` 的 `parent.children[0].baseline`**：依赖子项顺序，往 `Row` 前面插入元素就会锚到错误对象；建议改为给版本 `Label` 加 `id` 后锚定。
5. **`HomePage` 内层 `DropArea` 永远收不到拖拽**：`MainWindow.qml:565-579` 的全局 `DropArea`（`z: 100`，`anchors.fill: parent`）覆盖了页面，内层 `smartDropArea.containsDrag` 不会被置真，`HomePage.qml:113-116` 的拖拽高亮/换色是死代码。功能上由全局 `DropArea` 兜底，所以未列为缺陷；建议删除内层判色逻辑或让全局浮层统一反馈。
6. **`cropEnabled/regionX/...` 等 20+ 个图片参数散落在页面属性里**：`buildOptions()`（`PicturesPage.qml:314-382`）手工拼 50+ 个键，新增格式参数时极易漏传。建议抽成 `QtObject` 参数模型或由 `ImageService` 提供 `defaultOptions()` 合并。
7. **`ConvertPage` 单文件 4323 行**：建议按页签拆成 `ConvertVideoInspector.qml` / `ConvertAudioInspector.qml` / `ConvertMixInspector.qml` / `ConvertFxInspector.qml` / `ConvertOutputBar.qml`，把 `currentArgs()`/`buildBatchArgsForEntry()`（约 100 行重复的键值表）抽到一个共享 JS 文件，减少两处参数漂移风险（当前两份参数表已出现细微差异，例如 `startTime/endTime` 只在单文件路径里传）。
8. **`hasOwnProperty("cursorPosition")` 判定文本输入**：属于鸭子类型探测，`TextArea`（内部 `TextEdit`）与 `TextField`（内部 `TextInput`）都能命中，但未来若出现自定义输入控件会失效；建议统一用一个 `activeFocusItem.textInput` 之类的显式标记，或在 `AppTextField`/`TextArea` 上打 `objectName`。

---

## 3. QML 页面结构与数据流摘要

### 3.1 顶层结构

```
ApplicationWindow (MainWindow.qml, id: mainWindow)
├── RowLayout
│   ├── 侧边导航栏 (Rectangle 188px)：品牌头、6 个 Repeater 导航项、主题切换、FFmpeg 状态页脚
│   ├── 1px 分隔线
│   └── Item (clip) —— 6 个 AnimatedTabContainer 叠放，每个 active 绑定 mainWindow.currentTab === N
│       ├── 0 HomePage        (onOpenMedia/onOpenImage/onOpenDocument/onOpenFiles/onOpenSettings)
│       ├── 1 ConvertPage     (isActivePage: currentTab===1, confirmDialog: globalConfirm)
│       ├── 2 PicturesPage    (confirmDialog / onConvertToVideo)
│       ├── 3 CodeShotPage
│       ├── 4 DocumentsPage   (onOpenSettings)
│       └── 5 SettingsPage
├── queueTriggerBtn (z:50, 右上角悬浮队列按钮) + QueueFlyout (parent: Overlay.overlay)
├── globalConfirm (ConfirmDialog)
├── globalDropArea (DropArea z:100) + 拖拽提示浮层 (z:99)
```

- 6 个页面在窗口加载时**全部实例化**（不是 `Loader` 懒加载），所以 `ConvertPage` 的 `Component.onCompleted`
  （`syncCodecsForContainer`）在启动时就执行；切页只切换 `AnimatedTabContainer.active` 做透明/位移动画。
- 所有页面共享上下文属性：`i18n`、`theme`、`settings`（get/set）、`sysfetch`、`ffmpeg`、`imageService`、
  `codeShot`、`docService`、`linuxFFmpegSetup`、`taskQueue`、`appVersion`；图片 provider：`imgpreview`、`codeshot`、`fa`。
- 拖放统一走 `MainWindow.routeDroppedFile(s)`：按 `ffmpeg.isMediaFile/isImageFile/isDocumentFile` 分类，再按
  `settings "open/behavior"`（replace/append）与 `open/clear-params`、`open/confirm-clear` 决定是否弹 `globalConfirm`。

### 3.2 任务队列数据流

```
QML 页面 (Convert/Pictures/Documents)
  └─ taskQueue.enqueueFFmpegTask / enqueueImageTask / enqueueDocumentTask
        ↓ (C++ TaskQueueManager, m_jobs 并发窗口 = maxConcurrency 1..8)
  tasksChanged / runningProgressChanged / logRevisionChanged / taskEnqueued / taskCompleted
        ↓
MainWindow.Connections(taskEnqueued) → queueFlyout.open()
MainWindow 队列按钮 ← taskQueue.running / runningProgress / runningCount / activeCount / paused
QueueFlyout:
  Repeater model: taskQueue.tasks  (整表在 tasksChanged 时重建；行内不再依赖 tasksChanged)
    每个 running 行 400ms Timer → taskQueue.taskProgress/Stats/Eta(id)（并行行不被主进度驱动）
    展开的日志 TextArea ← taskQueue.taskLog(id)，靠 logRevision 刷新（见 P2-3）
    冲突行 → taskQueue.resolveConflict(id, overwrite/rename/reselect/continue)
```

### 3.3 ConvertPage 状态机（预览/导出）

```
输入: requestLoadInputFile / loadInputFiles(append) / 拖放
  → loadInputFile(path, preserveParams):
      ffmpeg.probeMedia → mediaInfo; batchEntries=[{path,info}]
      needsCompatProxy ? (清空 mediaPlayer.source + ffmpeg.prepareCompatProxy)
                       : loadPlaybackSource(path, 0, false)
      pendingFirstFrame / firstFrameTimer(2.2s) / videoFrameReady
      syncCodecsForContainer(true) → videoCodecOptions/audioCodecOptions/预设/能力
导出: currentArgs() → ffmpeg.buildTranscodeArgs（单文件，含 startTime/endTime/HLS/字幕等）
      buildBatchArgsForEntry()（批量，逐条 resolveBatchItemSize/Fps）
      → taskQueue.enqueueFFmpegTask
预览: MediaPlayer.source = 原始文件 / compatProxyPath / reversePreviewPath
      VideoOutput + layer.effect ShaderEffect(video_fx.frag.qsb)
      audioMixActive = 有音轨 + 有混音 FX + 输出不是 none/copy
        → AudioPreviewEngine（ffmpeg -re PCM 管道 → QAudioSink）
状态标志: pendingFirstFrame / videoFrameReady / compatFallbackTried / showingReversePreview /
          showOriginalVideo(bypassVisualFx) / batchMode(batchEntries.length>=2) / batchFrameMode
```

### 3.4 PicturesPage 数据流

```
imageService 单例持有当前图片（sourceImage + m_previewBase ≤640px + animFrames）
  loadImage(path) → sourceChanged/currentFrameChanged/previewChanged
QML: buildOptions() (50+ 键) --24ms debounce--> imageService.updatePreview(opts)
     预览图 = image://imgpreview/processed?rev=<previewRevision>（cache:false）
     原图对比 = image://imgpreview/original?rev=...
交互: zoomScale/panX/panY 驱动 imgStage（真实像素 1:1）；crop/region 归一化坐标；
     画笔 beginStroke/addStrokePoint/undoStroke/clearStrokes
导出: 单张 taskQueue.enqueueImageTask(opts)；批量循环 + 磁盘名去重
```

### 3.5 DocumentsPage 数据流

```
loadInputFile → targetFormats = docService.compatibleTargets(path)
refreshPreview(pageIdx):
   pdfTextOverlay / previewMode（text|richtext|table|image|none）
   docService.previewDocument(...)  ← 同步（见 P2-10）
   hasPdfRender 时再异步 requestRichPreview → richPreviewReady 信号回填图片页预览
导出: taskQueue.enqueueDocumentTask(opts = {dpi, stitchLongImage, stitchCols, stitchRows})
批量: rebuildBatchTargets() = 各文件 compatibleTargets 的并集；不兼容条目在 batchMeta 里标 skipped
```

### 3.6 CodeShotPage / SettingsPage / Wizard

- `CodeShotPage`：`editor`(TextArea) + `highlightedCode`(RichText Text 叠加层) ← `codeShot.highlightHtml()`；
  预览 `image://codeshot?rev=`（`codeShot.previewRevision`）；`buildOptions()` 含 code/language/theme/frame/font/
  width/height/title/tabSize；导出/复制走 `codeShot.exportImage` / `copyToClipboard`。
  画布尺寸由 `canvasDriver`(auto|width|height) + `syncCanvasFrom()` 维护宽高联动（5120 上限）。
- `SettingsPage`：`settings.get/set` 直连 YAML；需要即时生效的项额外调用 `taskQueue.setHistoryEnabled/
  setOverwriteWarnEnabled/setMaxConcurrency`（见 P2-2）、`ffmpeg.refreshVersion()`；主题/语言通过
  `settings.set` → `Loader.cpp` 的 `settingChanged` 连接驱动 `Translator`/`ThemeManager`。
- `Wizard`：5 步；结束时 `Qt.createComponent("qrc:/qml/MainWindow.qml")` 并 `createObject(null)`，
  引存在 `wizardWindow.mainWin`（符合 AGENTS.md，不会被 GC），然后 `win.visible = true` 再 `close()`。

---

## 4. 本次未覆盖 / 建议后续补测

- 未构建、未运行 `build/src/FFChan`，未跑 `ctest`。P1-1（空格快捷键）用 PySide6 最小复现验证；
  其余结论均来自代码阅读与 QML/C++ 接口交叉比对。
- 如需回归队列按钮/浮层外观，请用 **OpenGL** 后端截图（software 后端的 `MultiEffect` 恒为空白），
  并注意现有 `tst_qml_smoke.cpp` 的截图断言只看“无 QML 告警/opened”，不校验像素。
- `LinuxFFmpegWizardDialog.qml`（897 行）、`DocEngineWizardDialog.qml`（775 行）只做了状态/接口抽查，
  未逐行审阅（安装流程依赖外部包管理器，需要真机验证）。
- `ColorPickerPopup.qml`、`AppComboBox.qml` 只审了接口与 `onActivated` 覆盖问题，未做交互回归。
- `ConvertPage` 新版（4323 行）在 17:04 后可能又追加了内容；若与本报告行号不符，请以函数名
  （`exitReversePreview`、`onPositionChanged`、`requestLoadInputFile`、`enqueueBatchTasks` 等）定位复核。
