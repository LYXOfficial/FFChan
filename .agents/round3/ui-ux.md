# FFChan Round-3 UI/UX 全链路只读测试报告

- 测试员：ui-ux-tester（只读）
- 时间：2026-12-03 17:28 – 18:25（Asia/Shanghai），约 57 min 有效测试
- 任务：`task-1`（已 claim / 已 complete）
- **只读声明**：未修改/新增/删除任何产品代码、QML、翻译、测试、构建产物；未运行 cmake/ninja/ctest/测试二进制；未读取 `.vscode/`；未修改 `.agents/review/`。
  仅写入本文件与 `screenshots/ui/`（另在 `/tmp/ffchan-r3-ui/` 写临时脚本/截图）。
  测试中一度误把 4 张裁剪图写入仓库根目录（ImageMagick 相对输出路径），已立即用 `rm` 删除并确认 `git status` 无残留（`c33a-out.png` 等 4 个文件）。
- 运行环境：
  - 快照：`/tmp/ffchan-r3/FFChan-final`，sha256 `a28266746a78ae0a5ad95ee6f460ba9cb64086cbf63b8449e4756d8dd750de38`（17:35:51）。
    早期 17:29–17:56 的结论同时用旧快照 `/tmp/ffchan-r3/FFChan`（sha256 `fa4074b6710b…`）得到；两快照只在容器「不推荐」徽标集合上有差异，UI 结论一致。
  - Xvfb `:101` 1600x1000x24；启动器：`env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u XDG_CURRENT_DESKTOP DISPLAY=:101 QT_QPA_PLATFORM=xcb QT_QUICK_BACKEND=software QT_FORCE_STDERR_LOGGING=1 QT_QPA_PLATFORMTHEME=none XDG_RUNTIME_DIR=/tmp/ffchan-r3-ui/runtime FFCHAN_CONFIG_DIR=… FFCHAN_ALLOW_MULTI_INSTANCE=1`，并 `source tests/support/quiet-audio.env`（app.log 出现 `No audio device detected`，未接触真实音频）。
  - 输入：xdotool；截图：ImageMagick `import`。**Qt 非原生 QFileDialog 的补全弹窗会吃掉第一次 Enter**，需 `Esc` 后再 `Enter`（测试脚本问题，非产品缺陷）。
  - 后端限制：`QT_QUICK_BACKEND=software` 下 `MultiEffect` 不出图 → 右上角悬浮队列按钮不可见、队列浮层无背景卡片（**沿用 OVERVIEW 6.2 结论，不计缺陷**）。视频区域黑屏同理。
  - `gdb -p` 被 `yama/ptrace_scope=1` 拒绝，无法在冻结场景抓栈（见 UI3-07 复现说明）。
  - 硬件：AMD VA-API 可用（设置页 `已检测到硬件编码器: 2`：`h264_vaapi`/`hevc_vaapi`、`/dev/dri/renderD128`），因此 P2-4「硬件解码开关」可动态验证。

## 1. 覆盖矩阵

| 场景 | 暗色 zh_CN | 亮色 zh_CN | 亮色 en | 1280×800 |
| --- | --- | --- | --- | --- |
| HomePage（空态/快捷入口） | ✅ 01 | ✅ 26 | ✅ 32 | ✅ 36 |
| ConvertPage（空态/已加载媒体/参数栏） | ✅ 02 03 | ✅ 27 | ✅ 34 | ✅ 35 |
| PicturesPage（空态） | ✅ 04 | ✅ 28 | — | — |
| CodeShotPage | ✅ 05 | ✅ 29 | ✅（71 临时） | — |
| DocumentsPage（空态） | ✅ 06 | ✅ 30 | — | — |
| SettingsPage（全部卡片，滚动两屏） | ✅ 07 08 | ✅ 31 | ✅ 33 | ✅ 80 临时 |
| 首次启动 Wizard 5 步 | ✅ 09–13 | —（第 2 步主题选择见 10） | — | — |
| 队列浮层（完成态、日志/暂停/取消按钮） | ✅ 14 | — | — | — |
| BatchFileStrip（2 条 / 删到 1 条） | ✅ 15 16 | — | — | — |
| 容器下拉 + 「不推荐」徽标 | — | ✅ 25 37 | — | — |
| 对话框：ConfirmDialog / ColorPickerPopup / AppContextMenu / TextContextMenuArea / SingleInstanceDialog / DocEngineWizardDialog / LinuxFFmpegWizardDialog | ⚠️ 仅**静态**核对结构，未逐一弹出（时间不足） | — | — | — |

## 2. 历史 18 条状态表（`.agents/review/ui.md`）

| 编号 | 结论 | 证据 / 现状 |
| --- | --- | --- |
| **P1-1** 重复 Space 快捷键 | **仍存在** | 源码仍有两处：`ConvertPage.qml:375-379`（`sequence: "Space"`）与 `609-614`（`sequences: ["Space"]`），enabled 条件在焦点非输入框时同时为真。动态：暂停在 `00:02.1`、焦点在进度条（非文本输入）按 Space，1.2 s 后截图与按前**逐像素相同**（18）。另注：Qt 6.12 下 app.log **没有** `Ambiguous shortcut overload` 输出（与 ui.md 预期不同），但行为一致=空格不生效。 |
| **P2-1** 图像/文档任务暂停/取消是死按钮 | **仍存在（静态确认，未动态复现）** | `QueueFlyout.qml:263-283` 的 Pause/Stop 仍只按 `status` 判断，无 `category` 守卫；`TaskQueueManager` 对无 `process` 的 job 在 `pauseTask/cancelTask` 直接 return。本次图片/文档任务在测试中 <1 s 完成，未抓到可操作窗口。 |
| **P2-2** `setMaxConcurrency` 非 Q_INVOKABLE | **仍存在（动态复现）** | 设置页并发数 2→3 后 app.log 新增：`qrc:/qml/pages/SettingsPage.qml:645: TypeError: Property 'setMaxConcurrency' of object FFChan::TaskQueueManager(0x…) is not a function`（23/24 截图；`TaskQueueManager.h:73` 仍是普通方法，仅 `Q_PROPERTY` WRITE）。值仍经 `settings.set` 生效。 |
| **P2-3** 日志面板每 chunk 重取整段日志 | **仍存在（静态确认）** | `QueueFlyout.qml:287`（按钮 visible 里调 `taskLog(id).length`）与 `402`（`text: logRevision>=0 ? taskLog(id) : ""`）都依赖 `logRevision`，未加 `isLogExpanded` 门控。本次单任务 2 s 完成，未做长时间 CPU 采样。 |
| **P2-4** 暂停后切「硬件解码」位置归零 | **仍存在（动态复现）** | 暂停在 `00:02.1` → 点「启用硬件解码」→ 2.5 s 后 `00:00.0`（19→20）。代码 `ConvertPage.qml:1758` `if (position > 200) mediaPlayer.position = 0` 仍在；开关处理在 `2830-2845`。 |
| **P2-5** 「返回原片」丢位置 | **仍存在（同源代码未改）** | `exitReversePreview()`→`loadPlaybackSource(target, savedPosBeforeReverse, false)`（590-596、527-541）仍走 `pendingFirstFrame`，同样命中 `1758` 归零。本机可生成反向预览，但 2 s 素材上未额外跑完整往返（时间不足）。 |
| **P2-6** 输出名换文件后仍显示旧值 | **已修复（动态验证 1 次）** | 手动改输出名为 `MY_TEST_OUT`（21）→「更换」加载 `sample_hevc.mkv` → 输入框显示 `sample_hevc_out`（22）。旧快照与 final 均如此。可能原因：文件加载使包含该字段的绑定重新求值（未在源码找到显式 `text =` 同步），建议补一条 GUI 回归用例锁死。 |
| **P2-7** 起止时间手输无校验 | **仍存在** | `ConvertPage.qml:4051/4056/4178/4183`：`onEditingFinished: startSec = parseFloat(text) || 0`，无 validator/clamp；`parseFloat("-5")||0 === -5`。 |
| **P2-8** 批量删到 1 个文件参数被重置 | **仍存在（动态复现 + 源码）** | `removeBatchItem`：`loadInputFile(next[0].path)`（Convert 1111-1113；Pictures 505-507；Docs 328-330）。动态：2 条批量删 1 条后，输出名从用户自定义回退为自动 `sample_hevc_out`（15→16），说明走了 `preserveParams=false` 分支。 |
| **P2-9** 棋盘 Canvas 尺寸=图片×缩放 | **仍存在** | `PicturesPage.qml:734-775`：`imgStage.width = singleViewport.dispW` 且 `Canvas { anchors.fill: parent }`，`setZoom` 上限 16（199-202）。 |
| **P2-10** 文档页同步解析/渲染 | **仍存在** | `DocumentsPage.qml:232` `const p = docService.previewDocument(inputPath, pageIdx, 16000)` 仍在 `loadInputFile`/`refreshPreview`/`previewBatchItem` 同步调用；`previewLoading` 只用于别的分支。 |
| **P2-11** 代码截图每键全量高亮 | **仍存在** | `CodeShotPage.qml:480-486`：`if (editor.text.length < 60000) refreshHighlight()` 同步全篇；`highlightTimer` 仅用于超阈值。 |
| **P2-12** 图片批量并发无内存上限 | **部分缓解 / 前提变化** | `TaskQueueManager.cpp:33` `m_workerPool.setMaxThreadCount(1)` → 图片任务实际串行执行，报告的「8 路并发解码」不成立；但队列语义仍显示 running 排队、且无按像素预算。建议重新定级（P3）并修正文档。 |
| **P3-1** 并发数下拉 1..6 vs C++ 1..8 | **仍存在（动态）** | 下拉打开只有 1–6 项（23）；`SettingsPage.qml:637/640` 仍 `["1".."6"]`/`Math.min(6, saved)`；`TaskQueueManager.cpp:360` 仍 `qBound(1, value, 8)`。 |
| **P3-2** 命名规则重置后输入框仍显示旧文本 | **仍存在（源码）** | `SettingsPage.qml:764/779` 仍是 `text: namingCard.namePattern/nameReplace` 绑定，重置按钮（741-751）只改属性，未显式回写 `text`。 |
| **P3-3** PillButton/导航无键盘可达性 | **仍存在（源码）** | `PillButton.qml` 仍为 `Rectangle+MouseArea`，无 `activeFocusOnTab`/`Keys`/`Accessible.*`；`MainWindow.qml` 导航仍用 `HoverHandler+TapHandler`。Tab 走查中未出现任何焦点环。 |
| **P3-4** 预设落到不存在的编码器时静默选第 0 项 | **仍存在（源码）** | `ConvertPage.qml:1282/1287/1292-1295` `Math.max(0, findCodecIndex(...))` 未变。 |
| **P3-5** 改容器/编码器不置脏、不弹丢弃确认 | **仍存在（源码）** | `selectContainer()`（650-661）不设 `hasUnsavedChanges`；`requestLoadInputFile`（878-891）仍只以 `hasUnsavedChanges` 为条件；`crfSlider` 等处才置脏。 |

**小结：18 条中 1 条已修复（P2-6）、1 条前提变化建议重定级（P2-12）、16 条仍存在。**

## 3. 新问题表（UI3-…）

| 编号 | 严重度 | 现象 | 位置 | 复现步骤 | 期望 / 实际 | 证据 |
| --- | --- | --- | --- | --- | --- | --- |
| **UI3-01** | **P2** | 英文界面出现硬编码中文 | ① `src/services/FFmpegService.cpp:1166-1167,1175,1181,1188,1190-1191,1241-1243` 等约 10 处 `QStringLiteral("H.264 · %1 (硬件)")`；② `qml/pages/ConvertPage.qml:3088` `model: ["目标码率 kbps", …]` | 语言切 en 并重启，进「音视频」页看视频编码器与码率控制下拉 | 期望纯英文；实际显示 `H.264 · h264_vaapi (硬件)`、`目标码率 kbps` | 34、35、38（裁剪图 38 同时含两处） |
| **UI3-02** | P3 | 运行时切换语言后，**已实例化的下拉模型不刷新**（部分项仍显示旧语言），重启才正确 | 各页把 `i18n.tr` 结果装进 JS 数组当 `model` 的下拉（如字幕模式、码率模式、预设列表） | 设置页语言 zh_CN→English，不重启直接看「字幕」下拉：仍显示「无字幕」；重启后显示「None」 | 期望切换语言即时全量刷新；实际仅绑定型文案刷新 | 34（切语言后）vs 35（重启后） |
| **UI3-03** | P2 | `h263` 的基础规格提示缺失（同族 `h263p`/`h261` 有提示） | `ConvertPage.qml:663-673 retroSpecHint()` 无 `h263` 分支；`FFmpegService.cpp:180-190` 对 `h261`/`h263` 都静默改成 352×288@25 | 视频编码器选 `h263`（需滚动列表），看编码器下方是否出现规格提示 | 期望提示「H.263 固定 352×288」；实际无任何提示，且导出会静默变成 352×288，用户输入的分辨率被丢弃且无说明 | 静态代码（见 §4.1） |
| **UI3-04** | P3 | 1280×800 下输出路径占位文案被截断为 `Auto-generated once input is sele…` | ConvertPage 输出路径 `AppTextField`（约 4230-4245） | 窗口缩到 1280×800、语言 en，看输出路径输入框 | 期望完整或更短文案；实际省略号截断（可接受但不理想） | 35 |
| **UI3-05** | P3 | 队列浮层在 software 后端无背景卡片，文字与页面内容重叠、可读性极差 | `MainWindow.qml` 队列按钮 / `QueueFlyout.qml:80` 的 `MultiEffect` | `QT_QUICK_BACKEND=software` 下入队任意任务，浮层自动弹出 | 已知为环境限制（OVERVIEW 6.2），**不计缺陷**；建议提供无 `MultiEffect` 降级 | 14 |
| **UI3-06** | P3 | 「清除」按钮无二次确认，直接丢弃已加载文件与已调参数 | ConvertPage 顶栏 `清除`（PillButton，约 1897 附近） | 加载媒体→调参数→点「清除」 | 期望与「替换」一样有丢弃确认（设置里已有 confirm-clear）；实际立即清空 | 动态操作（未留对比截图） |
| **UI3-07** | 观察 | 一次「清除后重新加载」过程中，窗口内容 2 s 未刷新（看似冻结）；实测进程主线程在 `poll_schedule_timeout` 空闲、8 线程正常，**排查为选中了被遮挡/未激活窗口 + 一个未关闭的 QFileDialog 窗口**，非产品冻结 | — | — | 不属于缺陷，记录排除过程，避免误报 | — |

> 说明：`ConfirmDialog`/`ColorPickerPopup`/`AppContextMenu`/`TextContextMenuArea`/`BatchFileStrip`/`SingleInstanceDialog`/`DocEngineWizardDialog`/`LinuxFFmpegWizardDialog` 只做了结构与调用点静态核对（见 §5），未逐一弹出截图，属未覆盖项。

## 4. 编码约束的 UI/UX 反馈专项（Lead 追加）

### 4.1 固定规格编码器：约束执行 vs 用户告知

- **约束确实被执行**：`FFmpegService.cpp:170-235` 在生成参数时对 `h261/h263` 强制 `352×288@25 yuv420p`、`dvvideo` 强制 720×480@30000/1001 或 720×576@25、`h263p/rv10/rv20` 按 16 对齐并限幅到 2048×1152 / 1280×720、`svq1` 按 4 对齐并限幅 2560×1440（注释：超过约 3200×1800 会崩）、`cinepak/msvideo1` 4 对齐。也就是说**导出尺寸以 C++ 静默改写为准**。
- **提示行（`retroSpecHint`，`ConvertPage.qml:663-673`）覆盖**：`dvvideo / h261 / amv / h263p / svq1 / rv10|rv20 / cinepak|msvideo1`。
  - **缺口 1**：`h263` 没有任何提示（见 UI3-03），而它同样被静默改成 352×288。
  - **缺口 2**：提示只是「说明文字」，**分辨率/帧率/码率控件不会随之禁用或限幅**。用户可把目标分辨率设成 4K，再选 h261/h263，UI 不拦截、不报错，导出后尺寸与输入不一致，也没有任何事后说明（只在提示行里写着固定规格）。这是「用户会困惑但没有明确需求」的典型点。
  - **缺口 3**：`h261` 的提示文案是「固定规格 352×288 CIF」，但没有说明**帧率会被改成 25**、像素格式被强制；`dvvideo` 提示写了两档规格，但**没有说明按什么规则选 PAL/NTSC**（源码是按 `h==576` 或源 fps≈25 判定，NTSC 的 29.97 是固定有理数）。
  - **缺口 4**：`amv` 提示写了 25 fps + 22050 Hz 单声道，但**音频采样率/声道控件不会跟着锁**，用户仍可选 48 kHz 立体声，导出结果与选择不一致。
- 文案一致性（zh/en 都有）：`convert.retroSpec.dv/h261/amv/h263p/svq1/realvideo/align4` 文案与 C++ 限幅值基本吻合（已逐条对照 170-235 行）。

### 4.2 MXF + 44.1 kHz（未动态验证）

- 无 MXF 测试素材、且切片时间不足，**未实测**。静态结论：MXF 采样率强制逻辑在 `FFmpegService.cpp` 的容器分支（本次未逐行复核该函数），QML 侧没有任何「MXF 只能 48 kHz，将自动重采样」的提示项（`grep mxfsample` 无命中）。属**提示缺失待确认**项。

### 4.3 字幕 burn + 视频编码器 copy

- UI 在字幕区常驻一行说明（英文界面）：`SRT / ASS / SSA / VTT supported. Burn-in re-encodes the picture; sidecar only copies the subtitle next to the output.`（截图 07/33/38 可见）。即**「烧录会重编码」有说明**，但没有「当前视频编码器=直接复制，将与烧录冲突」的即时校验/警告文案（QML 未按 `copy + burn` 组合设置 `validationError`，`enqueueCurrentTask` 也未拦截）。属**可困惑点**（用户选了 copy 以为无损，实际会被改编码）。

### 4.4 不支持软字幕的容器（AVI/FLV/WMV）+ 软字幕（未动态验证）

- 静态：容器/字幕矩阵在 `FFmpegService` 的软字幕分支（CODEC.md 11.2 为权威），QML 层**没有**在选中「软字幕」后按容器给出「该容器不支持软字幕，将回退烧录」的提示。未实测 M4V 产物是否含字幕轨。

### 4.5 HLS：分片参数与容器徽标

- 分片参数控件存在：`ConvertPage.qml:2909-2940`（`hlsTimeField`、`hlsListSizeField`、`hlsSegmentTypeBox`），透传在 1437-1439。
- **容器徽标（final 快照实测）**：下拉中 `FLV`、`M4V`、`WMV`、`AC3`、`AIFF` 均显示紧凑「不推荐」短徽标，**不遮挡文字、不换行**（25、37）。`m3u8/m3u` **不在** `FFmpegService::isUncommonContainer()` 集合里（`FFmpegService.cpp:1012-1025`）+ 未在 UI 出现 → 符合 Lead 要求。`mp2/spx/dts/mka/ac3/aiff/wma` 均在集合中 → 会显示徽标（本次视口内只直接看到 FLV/M4V/WMV/AC3/AIFF，其余为同集合源码确认，下拉可滚动）。

### 4.6 字幕字体/语言对中文烧录（未验证）

- 未实测（需要真实字幕文件 + 导出 + 抽帧确认）。风险点：字体名与语言（chi）只作为参数传入，UI 没有「本机缺少该字体」的前置校验。

## 5. 「拖入新文件清空参数」专项（Lead 追加）

**设置项**（`SettingsPage.qml` 卡片「拖入新文件」）：`open/behavior = 替换当前文件`、`open/clear-params = true`（「替换时清空参数」ON）、`open/confirm-clear = true`（「清空参数前弹窗确认」ON）。

**实测（replace 入口，文件选择对话框「更换」）**：

1. 加载 `sample_h264.mp4` → 手动把输出名改成 `MY_TEST_OUT` → 点「更换」加载 `sample_hevc.mkv`。
2. 结果：文件被替换、输出名被重置为自动 `sample_hevc_out`（21→22），**说明「清空参数」路径确实执行了**。

**关键结论（对应用户说法「拖入新文件后清空参数没有清空」）**：
`loadInputFile(preserveParams=false)` 的重置清单（`ConvertPage.qml:917-943`）**只包含** 起止时间、抽帧/GIF 参数、旋转/翻转/反向、亮度/对比/饱和/滤镜/模糊/锐化、EQ/混响/压缩/限制/响度、裁剪框、输出尺寸文本。**不包含**：输出容器 `selectedContainer`、视频/音频编码器、码率/CRF、目标帧率、HLS 参数、字幕设置。
→ 因此用户「换了文件，容器/编码器/码率还是上一个文件的选择」完全可能，而 UI 把这称作「清空参数」，**语义与实现不一致**（设置页文案是「替换文件后把裁剪、滤镜、混音等参数恢复默认」，严格说只承诺了这三个类别，但用户视角是"参数"）。
→ 另外 `confirm-clear`（清空前的确认弹窗）只在 `hasUnsavedChanges === true` 时出现（`requestLoadInputFile` 878-891），而 P3-5 已说明**改容器/编码器/码率不置脏** → 「只改了容器再换文件」既不清空、也不弹确认，正是用户感知到的「没清空 / 没提示」。

**未覆盖**：真实拖拽（`DropArea`）与「追加到批量」入口的清空行为（`append` 走 `loadInputFiles`，参数保留是预期，但未实测）；不同 `open/behavior` 组合未逐一切换对比。

## 6. 其他走查记录（正向）

- Wizard 5 步全流程可用：欢迎/语言 → 主题（明暗 + 6 色板）→ FFmpeg 路径 → 硬件加速 → 完成；`下一步/返回/完成` 命中区正常，进度点正确递增（09–13）。完成后主窗口正常弹出，配置写入 `ffchan_config.yaml`（含 doc/wine 默认值）。
- 六页导航、切页动画、右上角队列按钮避让（`rightMargin: 156` 等）在各宽度下未见遮挡；Home 的 9 个快捷入口在 1600 宽单行、1280 宽仍单行且不换行（36）。
- 队列浮层：入队自动弹出，完成态显示「已完成 · 输出名」、打开/目录/重试/删除/关闭按钮齐全（14）；但 software 后端无背景（UI3-05）。
- BatchFileStrip：2 条时显示「批处理 · 2」+ 同源目录/添加/清空，chip 的 × 命中区偏小（约 16 px），第一次点在文字上无反应，需精确点 × —— 可点性建议放大到 ≥24 px（P3 级体验问题，未单列编号）。
- 亮/暗主题对比度抽查：暗色下 muted 文案（`#8b93a7` 级）在 `#22252f` 上可读；亮色下无白字白底。未做像素级对比度计算。
- i18n 一致性脚本（AGENTS.md 内置）**通过**：`i18n OK: 543 keys`（zh=en 键集合一致，QML 引用无缺失）。
- 未发现界面直接显示 key 名；`settings`/`i18n` 等上下文对象无 null 报错（Wizard 阶段旧日志里的 `Cannot read property 'locale' of null` 属旧实例残留，本次新实例无该告警）。

## 7. 截图索引（`.agents/round3/screenshots/ui/`）

| 文件 | 内容 |
| --- | --- |
| 01-home-dark-zh | 概览页暗色 zh（空态 + 9 快捷入口） |
| 02-convert-empty-dark-zh | 音视频空态（软件解码、参数栏） |
| 03-convert-loaded-dark-zh | 已加载 h264（媒体信息条、时间轴、输出名） |
| 04-pictures-empty-dark-zh | 图片页空态 + PNG 参数区 |
| 05-codeshot-dark-zh | 代码截图页暗色 zh |
| 06-documents-dark-zh | 办公文档空态 |
| 07-settings-dark-zh | 设置上半屏（主题/语言/FFmpeg/引擎/硬件加速） |
| 08-settings-advanced-dark-zh | 设置下半屏（并发数/拖入新文件/命名规则） |
| 09–13-wizard-* | Wizard 5 步 |
| 14-queue-flyout-dark-zh | 队列浮层（完成态；无背景=software 限制） |
| 15-batch2-dark-zh | 批量 2 条（BatchFileStrip） |
| 16-batch-remove-one-dark-zh | 删到 1 条后输出名回退（P2-8） |
| 17-space-play-test-dark-zh | 空格测试：鼠标点视频区可播放（位置 02.1） |
| 18-space-noop-paused-2s | 空格测试：暂停在 2.1 s 按空格无变化（P1-1） |
| 19/20-hwdec-toggle-* | 切硬件解码前 00:02.1 → 后 00:00.0（P2-4） |
| 21-output-stem-edited | 输出名改为 MY_TEST_OUT |
| 22-output-stem-after-replace | 更换文件后自动更新为新 stem（P2-6 已修复） |
| 23-concurrency-dropdown-1to6 | 并发数下拉仅 1–6（P3-1） |
| 24-concurrency-changed-to-3 | 改为 3（触发 TypeError，见 app.log） |
| 25/37-container-badges-* | 容器下拉「不推荐」紧凑徽标（FLV/M4V/WMV/AC3/AIFF） |
| 26–31-*-light-zh | 六页亮色 zh |
| 32/33-home/settings-light-en | 亮色 en |
| 34-convert-light-en | 亮色 en（重启后，字幕已英译，硬件编码器仍显示「(硬件)」） |
| 35/36-*-1280x800-light-en | 1280×800 布局 |
| 38-en-untranslated-labels-crop | UI3-01 两处硬编码中文裁剪 |

## 8. 未覆盖 / 建议补测

1. 逐一点击 `ConfirmDialog`、`ColorPickerPopup`、`AppContextMenu`、`TextContextMenuArea`、`SingleInstanceDialog`（需同配置目录再启一个实例）、`DocEngineWizardDialog`、`LinuxFFmpegWizardDialog`（设置页「Linux 安装向导」入口可达但未打开）。
2. `QT_SCALE_FACTOR=1.5` 的 DPI 截图（时间不足）。
3. 真实拖拽（全局 `DropArea`）与「追加到批量」入口的「清空/保留」矩阵；`open/behavior=replace/append` × `clear-params` × `confirm-clear` 三开关组合。
4. 长文本/超长路径的截断与溢出（只看了 1280 下的占位符截断）。
5. 编码约束：MXF 44.1 kHz、软字幕容器兼容（AVI/FLV/WMV/M4V）、烧录中文字体/语言、`copy + burn` 的实际入队与报错文案 —— 都需要真实素材 + 导出验证。
6. P2-1/P2-3 需要构造「长耗时图片任务」或大文件 FFmpeg 任务才能稳定复现；建议用 8K 图或 `-t 600` 转码。
7. 键盘 Tab 全链路走查只做了开始几次按键（无焦点环、无变化），建议用 `Accessible` 检查工具复核，而非纯截图。
