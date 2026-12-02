# FFChan 第二轮人工/GUI 严苛测试报告

> 测试时间：2026-12-02 13:50–14:30 (+0800)
> 仓库：`/media/Coding/FFChan`，HEAD `7d89ffa`（含全部修复 + GIF→视频新功能）
> 二进制：`build-tests/src/FFChan`（Debug，已构建）
> 测试员：manual-round2（task-7）

## 0. 环境与静默措施（已验证）

| 项 | 值 |
|---|---|
| 显示 | 自建 `Xvfb :96`，1600×1000×24；**未使用** :1 / Wayland / 用户真实桌面 |
| 平台 | `DISPLAY=:96 QT_QPA_PLATFORM=xcb QT_FORCE_STDERR_LOGGING=1 QT_QPA_PLATFORMTHEME=none` |
| 清理 | `env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u XDG_CURRENT_DESKTOP` |
| 音频 | 每次启动前 `source tests/support/quiet-audio.env`（`PULSE_SERVER=unix:/nonexistent-ffchan-qa`、`PIPEWIRE_REMOTE=ffchan-qa-no-audio`、`ALSA_CONFIG_PATH=tests/support/alsa-null.conf`） |
| 音频验证 | 应用日志每次加载媒体均输出 **`No audio device detected`**；PulseAudio `pa_context_connect() failed`；全程未接触真实声卡 |
| 配置隔离 | 应用以 `cwd=/tmp/ffchan-r2/work` 启动（`config.yaml` 为仓库副本），设置/主题改动不污染仓库 |
| 文件对话框 | Qt 内置非原生对话框（无 portal 弹窗），使用绝对路径输入 |

## 1. 结论摘要

| # | 测试项 | 结论 | 级别 |
|---|---|---|---|
| 1 | 反向 + 裁剪（0.5–1.5s）**真实导出**内容 | ✅ **通过** | — |
| 2 | “试播倒放片段 / 反向预览”播放内容 | ❌ **失败**（预览取文件尾部，与裁剪区间无关） | **P2** |
| 3 | GIF→视频 101×99（默认硬件加速 ON） | ❌ **失败**（只显示“FFmpeg 执行失败”） | **P2** |
| 4 | GIF→视频 100×100（默认硬件加速 ON） | ❌ **失败**（同上） | **P2** |
| 5 | GIF→视频 1×1（默认硬件加速 ON） | ❌ **失败**（`width not divisible by 2 (1x2)` 等，队列仍只显示泛化错误） | **P2** |
| 6 | QueueFlyout 点击外部关闭 | ✅ **通过** | — |
| 7 | Markdown 预览渲染 | ✅ **通过**（标题/粗斜体/列表/引用/代码块/链接均渲染） | — |
| 8 | PDF→TXT 文本抽取 | ✅ **通过**（pdftotext 路径，文字可读） | — |
| 9 | GIF 循环次数控件仅在 GIF 输入时显示 | ✅ **通过**（GIF 显示 1×/2×/3×/5×/10×；mp4 输入无此控件） | — |
| 10 | QML 运行期无 Shortcut / position 警告 | ✅ 本次会话日志 0 条相关警告 | — |

**本轮未发现 P0/P1 回归**；`.agents/ISSUES.md` 的 P1（反向+裁剪）在**导出内容**上确认已修复，但预览侧仍存在独立缺陷（见 #2）。

## 2. 逐项详细验证

### 2.1 反向 + 裁剪真实导出 —— ✅ 通过

**素材**：`/tmp/ffchan-r2/fx/tones.mp4`，320×240/25fps/4s；0–2s 黑场 + 440Hz，2–4s 白场 + 880Hz。

**GUI 操作**：
1. 媒体页加载 `tones.mp4`；
2. 打开“剪辑与高级”页签，起始时间填 `0.5`、结束时间填 `1.5`；
3. 打开“视频画面倒放”“音频声音倒放”；
4. 输出 `/tmp/ffchan-r2/fx/tones_out.mp4`，点“加入队列并处理”。

**实际结果（ffprobe/ffmpeg 实测）**：

| 指标 | 期望 | 实际 | 结论 |
|---|---|---|---|
| 时长 | 1.000 s | `1.000000` | ✅ |
| 首帧 luma (YAVG) | 16（黑） | **16** | ✅ |
| 音频过零率 | ≈0.0183（440Hz） | **0.018312** | ✅ |
| 编码/像素格式 | h264 / yuv420p | `h264` / `yuv420p` / 320×240 | ✅ |
| 完整解码 | 无错误 | `ffmpeg -f null -` 通过 | ✅ |

**截图**：`08-trim-reverse-set.png`（裁剪 0.5–1.5 + 倒放开关 + 命令预览）、`22-trim-reset.png`、`26-export-done.png`（队列完成）。

---

### 2.2 “反向预览 / 试播倒放片段”内容错误 —— ❌ P2

**现象**：设置裁剪 0.5–1.5s 且开启视频/音频倒放后，点“试播倒放片段”，播放的是**整段文件（自当前位置到结尾）的倒放**，而不是裁剪区间的倒放。

**复现步骤**：
1. 加载上述双色/双音调素材；
2. 起始 `0.5`、结束 `1.5`，开启视频倒放 + 音频倒放；
3. 播放头置于 0.5s，点“试播倒放片段”。

**证据（预览临时文件 `/tmp/ffchan_preview_2.mp4`）**：

| 指标 | 期望（区间 [0.5,1.5] 倒放） | 实际（预览文件） |
|---|---|---|
| 时长 | 1.000 s | **3.498 s** |
| 首帧 YAVG | 16（黑） | **235（白）** |
| 音频过零率 | ≈0.0183（440Hz） | **0.036646（880Hz）** |

**根因（代码级复核）**：`qml/pages/ConvertPage.qml:364 renderReversePreview()` 只传 `previewStartSec`（当前播放头）与 `previewDurationSec=8`，**没有传 `startSec/endSec`**；`src/services/FFmpegService.cpp:1541 renderPreviewClip()` 也只接受 `previewStartSec/previewDurationSec`，因此无法按裁剪区间渲染。与 Lead 的 C++ 侧复现一致。

**影响**：用户无法用预览确认“反向+裁剪”效果；导出本身正确（2.1 已证明），属**预览误导**，不会产出错误文件，故定 P2。

**截图**：`24-preview-at05.png`（预览激活、时间轴显示）、`21c.png`（“倒放片段预览”状态）。

---

### 2.3 GIF→视频：默认硬件加速下小尺寸一律失败 —— ❌ P2

**默认状态**：媒体页“启用硬件加速”开关默认 **ON**，本机解析为 `VAAPI · h264_vaapi`（命令含 `-vaapi_device /dev/dri/renderD128 -c:v h264_vaapi -qp 20 -compression_level 4 -vf format=nv12,hwupload`）。

| 输入 | 尺寸 | 循环控件 | 队列结果 | 证据 |
|---|---|---|---|---|
| `anim_101x99.gif` | 101×99 | 1× | ❌ 失败：`处理失败 · FFmpeg 执行失败` | `36-gif101-hw-result.png`、`38-gif101-log.png` |
| `anim_100x100.gif` | 100×100 | 1× | ❌ 失败：同上 | `50-gif100-hw-result.png` |
| `anim_1x1.gif` | 1×1 | 1× | ❌ 失败：同上；错误横幅另有 `[libx264] width not divisible by 2 (1x2)` | `55-gif1x1-result.png` |

**101×99 展开日志中的实际命令**：
```
/usr/bin/ffmpeg -y -vaapi_device /dev/dri/renderD128 -i /tmp/ffchan-r2/fx/anim_101x99.gif \
  -c:v h264_vaapi -qp 20 -compression_level 4 -vf format=nv12,hwupload -an \
  -movflags +faststart /tmp/ffchan-r2/fx/anim_101x99_out.mp4
```
日志尾部为 `Invalid argument`（Lead 侧同场景报 `Hardware does not support encoding at size 112x112 (constraints: 128-4096)`）。

**问题点**：
1. **功能**：默认硬件加速对 `<128` 的小尺寸 GIF 直接失败，`101×99`/`100×100`/`1×1` 均不可导出；一键预设 `gif_to_video` 未自动回退软编。
2. **可诊断性（P3，随 P2 一起记录）**：队列仅显示“处理失败 · FFmpeg 执行失败”，**没有**把“VAAPI 最小 128，请关闭硬件加速或使用更大尺寸”这类人话提示暴露到主界面；需手动展开日志才能看到 `Invalid argument`。

**截图**：`32-gif101-loaded.png`（预设加载 101×99）、`34-gif101-scrolled.png`（GIF 循环 1×/2×/3×/5×/10× 控件可见）、`36/38`、`50`、`55`。

---

### 2.4 QueueFlyout 点击外部关闭 —— ✅ 通过

打开队列浮层（`36-gif101-hw-result.png`），在应用内浮层外点击视频区（400,300），浮层立即关闭（`40-flyout-outside2.png`）。`Popup.CloseOnPressOutside` 生效。
（注：点击窗口外桌面区域不属于 Popup 处理范围，属正常 Qt 行为。）

---

### 2.5 Markdown 预览渲染 —— ✅ 通过

加载 `/tmp/ffchan-r2/fx/test.md`（H1/H2、粗体、斜体、行内代码、嵌套列表、引用、代码块、链接），预览区以 `MarkdownText` 渲染为富文本而非原始 `#` 文本，字体为非等宽正文链。**截图：`42-markdown-rendered.png`**。

---

### 2.6 PDF→TXT 文本抽取 —— ✅ 通过

用 Ghostscript 生成可搜索文本 PDF（`test.pdf`，内容含 `FFChan PDF text extraction test 12345`），Documents 页加载 → 目标格式选 `TXT` → 导出。输出 `/tmp/ffchan-r2/fx/test_out.txt` 内容与原文一致，单词未被逐字符换行。**截图：`43-pdf-loaded.png`、`44-pdf-txt-selected.png`、`45-pdf-txt-done.png`**。

---

### 2.7 GIF 循环控件可见性 —— ✅ 通过（可见性）

- GIF 输入：视频页显示“GIF 循环次数 1×/2×/3×/5×/10×”（`34-gif101-scrolled.png`）。
- 非 GIF 输入（tones.mp4）：该控件不存在（`08-trim-reverse-set.png` 视频页同位置无循环控件）。
- 代码侧 `readonly property bool isGifInput: sysfetch.fileExtension(inputPath) === "gif"`，而 `fileExtension()` 返回 `QFileInfo::suffix().toLower()`，因此**大写 `.GIF` 也走 GIF 分支**（源码级确认；GUI 未单独导出验证）。

## 3. 未覆盖项（本轮未测，明确列出）

以下项因时间/环境限制未执行，**不代表通过**：

1. GIF 1×/2×/3×/5×/10× 的**实际时长倍增**导出（仅确认控件存在；未在关闭硬编后逐档导出比对）。
2. GIF → `webm`（libvpx-vp9）/ `mkv` 容器、透明 GIF、大写 `.GIF` 的端到端导出与 ffprobe 校验。
3. 关闭硬件加速后 101×99 是否成功、是否自动偶数对齐（Lead C++ 侧称成功；本轮 GUI 未复测）。
4. 图片页“转为视频”入口（`PicturesPage` 动图卡片按钮）与首页/媒体页三入口的完整交叉验证（本轮已验证首页“GIF 转视频”入口 + 预设生效）。
5. MOV/M4V 编码器下拉列表 UI 检查；warm/cool/sepia 导出 `pix_fmt=yuv420p`；VA-API 显式 `h264_vaapi` + 101×101 裁剪失败/回退；AAC 192k 钳位；PNG 压缩滑块体积变化。
6. 最小窗口 960×620、主题/语言切换、快速连点/切预设、空/非法路径等极端 UI。
7. GIF 输出音频流去除的独立断言（101×99 失败前未见成功输出；命令中已带 `-an`）。

## 4. 截图索引（`.agents/screenshots-round2/`）

| 文件 | 内容 |
|---|---|
| `07b-trim-tab.png` / `08-trim-reverse-set.png` | 剪辑与高级页签：0.5–1.5s + 倒放开关 + 命令预览 |
| `21c.png` / `24-preview-at05.png` | “倒放片段预览”激活状态（错误预览证据） |
| `22-trim-reset.png` | 裁剪值复位为 0.5/1.5 |
| `25-export-queued.png` / `26-export-done.png` | 反向+裁剪导出入队与完成 |
| `32-gif101-loaded.png` | 首页“GIF 转视频”入口 + 预设加载 101×99 GIF |
| `34-gif101-scrolled.png` | GIF 循环次数 1×/2×/3×/5×/10× 控件 |
| `36-gif101-hw-result.png` / `38-gif101-log.png` | 101×99 默认硬编失败 + 展开日志 |
| `50-gif100-hw-result.png` | 100×100 默认硬编失败 |
| `55-gif1x1-result.png` | 1×1 GIF 失败（错误横幅 + 队列泛化提示） |
| `40-flyout-outside2.png` | 队列浮层点击外部关闭 |
| `42-markdown-rendered.png` | Markdown 富文本渲染 |
| `43/44/45` | PDF 加载、TXT 目标、PDF→TXT 导出 |

## 5. 环境限制 / 自动化说明

- 无窗口管理器，`xdotool` 的快速 `click` 偶发被同一帧合并（表现为“点了没反应”）；改用 `mousedown`+120ms+`mouseup` 后稳定。**这不是应用缺陷**，但影响自动化可重复性；真实鼠标不受影响。
- 窗口在 1180×730 与 1500×940 间调整时，页签 `Flow` 会把第 5 个页签“剪辑与高级”换行到第二行，且未激活时无胶囊背景，视觉上像分组标题（属 UI 观察项，未定级）。
- 硬件加速能力依赖本机 `/dev/dri/renderD128`；本机 `h264_vaapi` 最小 128 约束是 P2 失败的根因环境。
- 所有测试均在静音 env 下完成，日志确认无音频设备。
