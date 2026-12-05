# Round-6 只读巡检 · media（媒体/视频 FX/字幕）

- 被测 commit：`30bd329`（工作树 HEAD；本次 GUI 会话启动于 `a4a5e09` 构建产物，期间 rebuild 后进程未重启，按 Lead 说明功能行为一致）
- 会话：stream `media`，Xvfb `:112`，窗口 1180x730（A8 临时 960x620）；GUI 会话已 `gui_stop`
- 构建：`build/src/FFChan`（MinSizeRel，Qt xcb + llvmpipe）；quiet-audio 生效（无音频设备，属预期）
- 只读：未修改 `src/ qml/ shaders/ translations/ tests/ tools/ CMakeLists.txt Makefile` 及根目录文件
- 结论总览：字幕 A1–A7 通过；A8 通过（含 2 个 P3 布局/文案问题）；B9–B11 完成并确认 **M-27（预览 vs 导出像素级不一致）仍存在**；C/D 因时间边界未测（见文末）

## 一、缺陷/风险条目（新发现）

| ID | 严重度 | 标题 | 文件:行号 | 复现步骤 | 实际 | 期望 | 截图 | 状态 |
|---|---|---|---|---|---|---|---|---|
| M-27a | P2 | 模糊预览与导出强度严重不一致（M-27 未修） | `qml/pages/ConvertPage.qml:3487`（uBlurMode 映射）；`shaders/video_fx.frag:63-95`（13-tap 近似）；`src/services/FFmpegService.cpp:2975`（导出 gblur=sigma） | 载入 clip_a.mp4 → 画面与滤镜 → 模糊半径 11/12、高斯；预览截图；同参数导出 mp4 并 `ffmpeg -ss 4.6` 抽帧 | 同一半径：预览 checker 区域 Laplacian 方差 79.4，导出仅 3.2（≈25x 更糊）；整帧方差预览 306.7 vs 导出 2.3 | 预览近似应与导出的 gblur 强度/观感一致（或明确标注“预览为近似”） | `B9-gaussian-preview.png`、`B10-blur-export-gaussian-frame.png`、`B10-blur-compare-preview-vs-export.png` | 已知未修（FIX_ROUND4 M-27 遗留） |
| M-27b | P2/P3 | 预览把「方框模糊」与「均值模糊」当作同一种模式；导出却分别用 boxblur/avgblur | `qml/pages/ConvertPage.qml:3487,3510`（`vBlurAlgo==="gaussian"?0:1`，box/avg 均为 1）；`shaders/video_fx.frag:68-83`（mode>=0.5 同一分支）；`src/services/FFmpegService.cpp:2970-2973` | 画面与滤镜 → 模糊半径 12 → 依次选 方框模糊/均值模糊，暂停同帧截图对比 | 两张预览 **逐像素完全相同**（maxdiff=0，mean=0） | 预览应体现两种算法的差异；导出已区分（box 导出 md5 5831… vs gaussian 3c0a…） | `B9-box-preview.png`、`B9-avg-preview.png`、`B10-box3-exported.png` | 新发现（M-27 子项） |
| M-6 | P3 | 不支持软字幕的容器：提示文案承诺“自动改为烧录”，但校验直接禁用入队并要求手动改 | `translations/zh_CN.json:550`（"当前容器不支持软字幕，将自动改为烧录"）；`translations/en.json:550`；`qml/pages/ConvertPage.qml:4600-4607`（提示）；`src/services/FFmpegService.cpp:2209`（validateCombination 阻断） | 容器 FLV/TS + 软字幕 + 内嵌轨 → 观察提示与红色校验文案；点「加入队列并处理」 | 橙字提示“将自动改为烧录/instead”；同时红字要求“必须改为烧录或移除”，入队按钮灰置，任务未入队 | 提示与行为一致：要么自动回退烧录并允许入队，要么提示“请手动改为烧录” | `A6h-flv-soft-zh.png`、`A6i-flv-enqueue-blocked-zh.png`、`A6t-en-flv-soft-error.png` | 新发现（文案/行为矛盾，本地化通过） |
| M-7 | P3 | 字幕文件拖到不支持软字幕的容器时弹出“放弃当前更改/替换并清除参数”媒体替换对话框 | `qml/MainWindow.qml:35-38`（appendSubtitleFile 返回 false 后继续走媒体路由）；`qml/pages/ConvertPage.qml:940-951`（!softSubtitleSupported 返回 false） | FLV 容器 + 已载入视频 → 把 zh.srt 拖入窗口 | 未按“无法添加字幕轨”提示，而是弹“放弃当前更改？”的替换媒体确认框 | 提示当前容器不支持软字幕/烧录，不应把字幕当作新媒体文件替换当前视频 | `A6r-en-flv-soft.png` | 新发现（P3；点“放弃并导入”会把字幕当媒体尝试打开） |
| M-8 | P3 | 切换 UI 语言后字幕面板模式被重置为「不烧录」，轨道显示「不使用/Not used」 | `qml/pages/ConvertPage.qml:4551-4570`（subtitleModeBox 内联 model 随 i18n.locale 重建，无 onModelChanged 保序）；`:786-800`（轨道模式选项依赖 panelMode） | AVI/FLV+软字幕已配置（有校验报错）→ 设置页把语言切到 English → 回音视频页 | 字幕模式变回「None/无字幕」，轨道模式显示「Not used」；再导出会丢弃已配置字幕轨（subtitleTracksPayload 在 panelMode===0 时返回空） | 切换语言不应改变功能状态（模型应保持 currentIndex/模式） | `A6l-en-flv-soft.png`（切语言后）、对照 `A6h-flv-soft-zh.png` | 新发现（P3，潜在配置丢失） |
| M-9 | P3 | 窄窗口 960x620 顶栏工具与悬浮「队列」按钮重叠 | `qml/MainWindow.qml`（队列按钮固定右上）；`qml/pages/ConvertPage.qml` 顶栏 PillButton 行 | 1180x730 拉窄到 960x620，音视频页 | 「队列」按钮盖住「更换」按钮，「清除」被裁切；右侧参数栏压缩但仍可用 | 窄宽下顶栏应自适应（收起文字/换行/留出安全边距） | `A8b-narrow-clean.png` | 新发现（P3 视觉） |
| M-10 | P3 | 语言下拉固定 126px，窄窗口长语言名只看得到“西班牙语 (s…” | `qml/pages/ConvertPage.qml:4775-4790`（`Layout.preferredWidth: 126`） | 960x620，轨道语言下拉选「西班牙语 (spa)」 | 关闭态以省略号截断，无溢出；下拉列表项完整 | 可接受（有省略号），若要求完整可加宽/自适应 | `A8f-narrow-long-language.png`、`A8e-narrow-language-dropdown.png` | 新发现（P3 体验，不一定算缺陷） |
| M-11 | P3 | 多文件 XDND 注入不稳定：整批丢失或只进 1 个，QML 抛 TypeError | `qml/MainWindow.qml:648`（`sysfetch.urlToLocalPath(drop.urls[i])` → “Could not convert argument 0 from undefined to QUrl”） | 用 `.agents/r6-tools/xdnd_drop.c`（编译后执行 `xdnd_drop`）一次拖 2 个 srt 到已载入视频 | 3 次多文件拖放中：1 次只加第 1 个、1 次 2 个都加、1 次全失败且日志 TypeError；单文件拖放 100% 成功 | 批量子幕应全部加入；日志无 TypeError | 日志摘录见下；截图 `A4d-multidrop-4s.png`、`A4g-multidrop-wait8.png` | 待复测（可能为注入器连续拖放状态问题，非确证产品缺陷） |
| M-pause | P2/P3 | 播放→暂停后视频预览黑屏且时间轴卡住（需重载文件恢复） | `qml/pages/ConvertPage.qml:3458-3490`（VideoOutput+layer/ShaderEffect）；`:1764-1776`（togglePlayback） | 载入 clip_a → 点视频区播放到 ~0.8s → 点暂停（229,573） | 预览立即全黑（中心像素 [14,16,21]），再点播放进度停在 00:00.1 不前进；仅更换文件后恢复。llvmpipe 环境下可复现 2 次 | 暂停后应保留当前帧；再次播放应继续 | `A2h-paused.png`、`A2j-after-escape.png`、`A2l-paused2.png` | 新发现（疑似 Xvfb/llvmpipe 环境问题，标注待原生 GPU 复测） |

日志摘录（多文件拖放）：
```
"Could not convert argument 0 from undefined to QUrl"   "@qrc:/qml/MainWindow.qml:648"
qrc:/qml/MainWindow.qml:648: TypeError: Passing incompatible arguments to C++ functions from JavaScript is not allowed.
```

## 二、通过项（A 字幕）

| 用例 | 结果 | 证据 |
|---|---|---|
| A1 三种模式按钮状态 | PASS：添加文件在「不烧录」禁用、软/烧录启用（`enabled: inputPath.length>0 && subtitlePanelMode>0`，`ConvertPage.qml:4570`）；载入内嵌轨容器后出现「内嵌轨」按钮，软/烧录模式启用 | `03-subtitle-mode-dropdown.png`、`06-mode-none-disabled.png`、`04b-mode-soft-try2.png`、`05-mode-burn.png`、`A5a-embedded-loaded.png` |
| A2 独立拖入 .srt/.ass | PASS（真实 X11 XDND 已自动化，无“拖放不可自动化”限制）：zh.srt 拖入后自动切软字幕、出现轨道卡片；语言/标题/模式(软字幕轨/不使用)可改；默认/强制可切换；zh.ass 亦可拖入成第 3 条轨 | `A2a-drop-zh-srt.png`、`A2b-language-dropdown.png`、`A2i-track-mode-dropdown.png`、`A2g-title-committed.png`、`A4d-multidrop-4s.png`、`A4j-scroll2.png` |
| A3 中文文件名语言探测 | PASS：`中文字幕.srt` → 自动 `zho/中文`；`english.srt` → 自动 `eng/英语` | `A3a-chinese-filename-zho.png`、`A3b-english-filename-eng.png` |
| A4 双语烧录（主/副） | PASS：烧录模式下先拖入 zh.srt=烧录·主字幕（24pt，底部），再拖入 en.srt=烧录·副字幕（19pt，自动叠在主轨上方）；播放到 2.7s 预览实时 QML 叠加正常；导出 mp4 与 mkv 各一，`ffmpeg -ss 2` 抽帧确认两行字幕位置/字号合理 | `A4b-bilingual-tracks.png`、`A4-bilingual-preview-2s.png`、`A4l-enqueued.png`、`A4p-mkv-enqueued.png`、`A4-bilingual-export-frame2.png`、`A4-bilingual-mkv-frame2.png` |
| A5 内嵌轨（si=N） | PASS：载入 embedded_dual.mkv 自动加入 2 条内嵌轨；语言 zho/eng、标题 中文轨/English、默认标志正确（源 ffprobe：stream2 default=1 zho、stream3 default=0 eng）；软字幕导出 MKV 后 ffprobe 复现同样 `language/title/disposition:default`（zho=1, eng=0, forced=0）；切烧录模式后两轨正确成为主/副字幕并烧进画面 | `A5a-embedded-loaded.png`、`A5d-embedded-burn-tracks.png`、`A5c-soft-exported.png`、`A5e-burn-exported.png`、`A5-embedded-burn-frame2.png`；产物 `work/out/A5-soft-embedded.mkv`、`A5-burn-embedded.mkv` |
| A6 不兼容组合校验 + 本地化 | 部分 PASS：FLV/TS + 软字幕被 `validateCombination` 在入队前拦截（按钮禁用、底部红字），zh_CN 显示中文（如“flv 不支持软字幕编码，第 1 条字幕轨必须改为烧录或移除。”）、切 en 后显示英文（"ts has no soft-subtitle codec; subtitle track #1 must use burn-in or be removed."），无后端英文技术文案泄漏。缺陷见 M-6 | `A6h-flv-soft-zh.png`、`A6i-flv-enqueue-blocked-zh.png`、`A6o-en-flv-soft-error.png`、`A6p-en-blocked.png` |
| A7 trim + 字幕偏移 | PASS：起止精确设为 1s/5s（剪辑与高级），烧录 trim.srt（0–1s ZERO_TIMECODE、2–4s TWO_TIMECODE）；导出时长 4.000s；`-ss 0.5` 抽帧源内时间戳 00:00:01.500 无字幕（原 0s 字幕未错位出现）；`-ss 2.5` 抽帧源时间戳 00:00:03.500 显示 TWO_TIMECODE；说明 `setpts` 偏移正确 | `A7g-trim-1-5.png`、`A7h-trim-export2.png`、`A7-trim-frame-0.5.png`、`A7-trim-frame-2.5.png` |
| A8 窄列语言下拉 | PASS（无溢出）：960x620 下轨道语言下拉可正常展开、列表项完整；仅关闭态长名省略（M-10 记录）；窄窗口顶栏重叠见 M-9 | `A8b-narrow-clean.png`、`A8e-narrow-language-dropdown.png`、`A8f-narrow-long-language.png` |
| 硬编默认项核查（Lead 追加） | PASS：本机 `/dev/dri/renderD128`、`vainfo` 报 AMD Radeon RX 6600、`ffmpeg -encoders` 含 h264_vaapi；默认 `H.264 · h264_vaapi · 硬件` 实际导出 **成功**（多条 png/mp4/mkv 产物），不存在“硬编不可用却默认选中”的 P1 | `04-mode-soft.png`、`A4l-enqueued.png`；产物 `work/out/*.mp4` 用 `ffprobe` 确认 h264 |

## 三、B 模糊模式与缩放算法（M-27）

| 用例 | 结果 | 证据 |
|---|---|---|
| B9 预览两种模糊模式、中高档滑块、固定帧 | PASS（预览本身正常渲染）：高斯 12、方框、均值均即时生效；方框与均值预览逐像素相同（M-27b） | `B9-gaussian-preview.png`、`B9-box-preview.png`、`B9-avg-preview.png`、`B9h-algo-popup3.png` |
| B10 相同参数导出 vs 预览 | FAIL（M-27a）：同半径 11/12，导出 gblur 明显强于预览；抽帧量化见 M-27a；导出确实按算法走（box 导出 md5 583113… vs gaussian 3c0a2b…，大小 1545888 vs 1409313） | `B10-gaussian-exported.png`、`B10-box3-exported.png`、`B10-blur-export-gaussian-frame.png`、`B10-blur-export-box-frame.png`、`B10-blur-compare-preview-vs-export.png` |
| B11 缩放算法（Lanczos/Bicubic/Neighbor） | PASS（导出侧）：同源同 640x360、无模糊时，导出文件随算法不同（干净对比：Spline→Bicubic md5 `2cb5e7f0…`→`a661ec8b…`，大小 3490990→3351781；带模糊的 3 算法轮次亦得 3 个不同 md5）。**预览侧限制**：预览由 QML/GPU 缩放渲染（46%/92%），不使用 swscale flags，无法在预览中体现所选缩放算法；因此“预览 vs 导出”只能对比模糊/颜色，缩放算法仅能对比导出产物 | `B11h-scale-algo-popup.png`、`B11d-res-dropdown.png`、`B11k-clean-640x360.png`、`B11b-scale-compare.png`、`B11-scale-lanczos-frame.png`、`B11-scale-bicubic-frame.png`、`B11-scale-neighbor-frame.png` |

> 说明：干净轮次中 `B11b-lanczos.mp4` 实际导出时下拉显示为 Spline（截图 `B11k-clean-640x360.png` 可见），故干净对比以 Spline vs Bicubic 记；带模糊三轮（Lanczos/Bicubic/Neighbor）各自 md5 不同，证明导出尊重算法选择，但差异被重模糊掩盖（均值差 <0.7/255），凸显 M-27 的预览失真影响判断。

## 四、C 队列并发 / D 卡顿（未测）

因 Lead 时间边界要求立即收口，以下未执行，原因：会话需在 06:55 前退出并让源码重建。

- C12 并行任务数=3 + 3 媒体任务同时运行：**未测**（原因：收口时间不足；已观察到导出/入队后队列浮层会弹出并覆盖右侧参数栏，需先关闭才能继续设置）。
- C13 媒体并发 vs 图片/文档串行：**未测**（同上）。
- C14 暂停/取消按钮抽测：**未测**（同上）。
- D15 probeMedia/refreshVersion 同步卡顿计时（1 分钟 1080p 素材）：**未测**。
- D16 播放/暂停/进度条/实时混音面板：**部分测**：进度条 seek 正常（多次 00:04.6/6.5s 定位有效）、播放按钮可切播放/暂停；但“暂停后预览黑屏、时间轴卡住”见 M-pause；实时混音面板未展开验证（未测）。

## 五、环境/方法说明

- 真实 X11 拖放：使用 Lead 提供的 `/media/Coding/.ffchan-tmp/r6/bin/xdnd_drop`（源 `.agents/r6-tools/xdnd_drop.c`），单文件拖放稳定；多文件拖放见 M-11。
- 预览与导出对比：预览为 1180x730 截图内视频区（580x325）裁切，导出帧 1280x720 用 LANCZOS 归一到同尺寸后计算 Laplacian 方差；缩放本身会引入滤波，故只做“强度量级/同参数不同算法”相对比较，不做逐像素绝对一致结论（已在 M-27a 中注明）。
- 所有导出均通过 UI「加入队列并处理」真实执行，产物在 `/media/Coding/.ffchan-tmp/r6/media/work/out/`；关键帧已复制到 `.agents/screenshots/r6/media/`。
- 全程 `DISPLAY=:112`，未触碰用户桌面；`gui_stop` 已执行（见交付摘要）。
