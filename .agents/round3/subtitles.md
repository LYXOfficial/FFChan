# 字幕系统专项测试与改造项（Round-3 · 先行）

> 生成时间：2026-12-03 17:45（Asia/Shanghai）
> 基线：`build/src/FFChan` sha256 `a28266746a78ae0a5ad95ee6f460ba9cb64086cbf63b8449e4756d8dd750de38`（17:35:51，MinSizeRel）
> 编码器/容器侧逻辑来自 `src/services/FFmpegService.cpp`、UI 来自 `qml/pages/ConvertPage.qml`
> 方式：只读代码核对 + 用 `buildTranscodeArgs()` 真实生成的命令跑 FFmpeg n9.1 + 抽帧取证；未修改任何代码。
> 本轮编解码器会话已冻结，以下问题均留待用户权衡后另行修复。

---

## 1. 烧录效果截图（用户优先要求）

![烧录字幕效果](screenshots/subtitles/burn-demo.png)

- 原始素材：`build-tests/test-fixtures/sample_h264.mp4`（640×360，3 s 区间）
- 字幕：`/tmp/ffchan-r3/codec/subs/demo.srt`（中文 + 英文两条 cue）
- 参数：容器 MKV、`libx264` + `aac`、`subtitleMode=burn`、`subtitleFont=Noto Sans CJK SC`、`subtitleFontSize=36`、`subtitleLanguage=chi`
- 实际产物：`/tmp/ffchan-r3/codec/out/subtitle_demo.mkv`，时长 3.021 s，`h264 + aac`
- 截帧：0.6 s（中文“媒体小工坊！FFChan 烧录字幕演示”）、2.2 s（英文“Burned-in subtitles · 白字黑边”）；libass 默认带黑色描边与阴影。
- 结论：**当前烧录链路可用**，中文/英文、字体族、字号均能在成片里正确渲染；字幕面板的控件与预览能力是下一步的主要问题（见第 4 节）。

---

## 2. 三种字幕模式实测（真实产物）

| 用例 | 命令要点 | 结果 | 证据 |
|---|---|---|---|
| MP4 软字幕 | `-map 0:v -map 0:a? -map 1:s -c:s mov_text` | ✅ 产物含 `mov_text` 字幕轨 | `/tmp/ffchan-r3/codec/out/soft.mp4` |
| MKV 软字幕 | `-c:s srt` | ✅ 产物含 `subrip` 字幕轨 | `out/soft.mkv` |
| M4V 软字幕 | 输出名 `.m4v`，未带 `-f m4v` | ✅ FFmpeg 按扩展名选 mp4 muxer，产物含 `mov_text`（历史审阅 M-02/M-07 据此判定为误报） | `out/soft.m4v` |
| WebM 软字幕 | VP9 + Opus + `-c:s webvtt` | ✅ 产物含 `webvtt` 字幕轨 | `out/soft.webm` |
| AVI 软字幕 | AVI 无软字幕编码器 | ✅ 自动回退烧录（参数含 `subtitles=`） | `out/soft.avi` |
| MKV 烧录 | `-vf subtitles=...:force_style='FontName=...,FontSize=...'` | ✅ 中文正常渲染 | `out/burn_ok.mkv`、上方截图 |
| HLS 软字幕 | `-master_pl_name out.m3u8 -var_stream_map v:0,a:0,s:0,sgroup:subs -c:s webvtt -f hls` | ✅ master 含 `#EXT-X-MEDIA:TYPE=SUBTITLES`、`SUBTITLES="subs"`，生成 3 个 WebVTT 相关文件 | `out/hs/` |
| HLS 烧录 | `-vf subtitles=... -f hls` | ✅ 成功出片/分片 | `out/hs/` |
| HLS TS 分片 | `hlsTime=1` + 4 s 源 | ✅ 4 个 `#EXTINF`/4 个 `.ts`/`#EXT-X-ENDLIST` | `out/hls_ts/` |
| HLS fMP4 | `hlsSegmentType=fmp4` | ✅ `#EXT-X-MAP`、1 个 init、4 个 `.m4s` | `out/hls_fmp4/` |
| HLS stream copy | `videoCodec=copy` | ✅ 不带 `-force_key_frames`、可解码 | `out/hls_copy/` |
| HLS 纯音频 | `videoCodec=none` | ✅ 只有音频流 | `out/hls_audio/` |

结论：软字幕、烧录、sidecar、HLS 字幕的**后端主路径可用**；问题集中在边界与 UI 表达。

---

## 3. 已确认的字幕相关缺陷（按用户影响排序）

### S-01（P1，用户可感知）烧录路径转义不完整
- 位置：`src/services/FFmpegService.cpp:50-78`（`escapeSubtitleFilterPath` / `subtitleBurnFilter`）
- 只转义 `\` 与 `'`，**不转义 `:`**；`force_style` 与外层引号嵌套也不安全。
- 实测：
  - 字幕路径 `C:/x.srt` → `subtitles=filename='C:/x.srt':...` → `No option name near '/x.srt...'`，exit 234。
  - 字幕文件名 `Bob's.srt` → `filename='.../Bob\'s.srt'` → filtergraph 把引号吃掉，解析失败，exit 234。
  - 普通 ASCII 路径、中文路径、中文内容均正常。
- 影响：Windows 盘符路径（默认场景）烧录必失败；文件名含单引号也失败；普通用户只会看到「FFmpeg 执行失败」。

### S-02（P1，数据/状态）sidecar 在**入队时**就写，任务失败/取消/改名后留下孤儿字幕
- 位置：`qml/pages/ConvertPage.qml:1604-1608`（`enqueueCurrentTask()` 里直接 `ffmpeg.writeSubtitleSidecar(...)`）
- 与成片是否成功、输出名是否被后续改动无关；历史审阅 M-08 仍然成立。
- **用户要求：移除「仅外挂字幕」选项**（见第 4 节 U-01），此项可随该改造一并删除。

### S-03（P1，用户可感知）烧录 + 视频编码器「直接复制」强制改 libx264，WebM/OGV 等容器必失败
- 位置：`src/services/FFmpegService.cpp:2058-2061`（burn 时 `videoCodec == copy` → `libx264`）
- 实测：WebM + copy + burn → `Only VP8 or VP9 or AV1 ... supported for WebM`，exit 234。
- AVI/MKV 等允许 H.264 的容器可通过；WebM/OGV 用户会直接失败。

### S-04（P2，内容错位）裁剪 + 字幕没有同步时间轴
- 位置：`-ss` 只作用于主输入（`FFmpegService.cpp:2136`），字幕输入无 `-ss`，烧录 filter 无 PTS 平移。
- 实测参数：`-ss 1.000 -i input -i sub.srt -t 2.000 ... -vf subtitles=...`；字幕仍从原片 0 s 开始计时。
- 软字幕会晚 `startTime`；烧录会把开头几秒的台词画到裁剪后的画面上。
- 证据：`trim_burn.json` / `trim_soft.json` 生成的命令（`/tmp/ffchan-r3/codec/`）。

### S-05（P3，UI 一致性）「不支持软字幕」提示与 sidecar 模式并存，文案已提到「仅外挂字幕」
- `convert.subtitleSoftUnsupported` 会提示自动改为烧录；`convert.subtitleHint` 也解释 sidecar。用户要求去掉外挂后，这两处文案与模式项需同步删除。
- 另外：MKV/MP4 等容器切到 burn 后，UI 没有「将重新编码」的成本提示（只有 hint 一句小字）。

### S-06（P2，功能缺口）字幕字体/字号/语言的组合能力不足
- 当前字体是自由文本 `AppTextField`（`ConvertPage.qml:3030-3036`），用户必须精确输入已安装字体族名；写错时 libass 回退且无提示。
- 字号是 `AppTextField + IntValidator(8..96)`（`:3046-3052`），不是 SpinBox：无上下步进、无拖动、无非法输入即时反馈。
- 语言下拉只用于「自动挑字体」（chi→Noto Sans CJK SC 等），不改变字幕内容/样式。

### S-07（P2，功能缺口）无双语字幕能力
- 代码与 UI 均无双字幕文件、双字号、主/副语言、上下排布、双语开关的实现（grep `subtitle` 无第二套字段）。
- 现状只能把两种语言写在同一个 SRT 文件里，字体/字号完全共用。

### S-08（P2，功能缺口）无字幕阴影/描边/颜色/预览
- `subtitleBurnFilter()` 只写 `FontName`、`FontSize`（`:56-78`）；`force_style` 未接 `PrimaryColour`、`OutlineColour`、`Outline`、`Shadow`、`BorderStyle`、`MarginV`。
- UI 无颜色选择器、描边宽度、阴影、实时预览；用户无法看到烧录后的实际样式，只能先导出再检查。
- 注意：ASS/SSA 自带样式仍会被 libass 使用，但 UI 覆盖只支持字体与字号。

---

## 4. 用户明确要求的改造项（需用户权衡，不在本轮修复）

| ID | 要求 | 现状 | 影响面 |
|---|---|---|---|
| U-01 | **移除「仅外挂字幕 / Sidecar」选项** | 仍作为第 4 种模式存在（`subtitleMode.sidecar`），入队即复制字幕 | 减少一类孤儿文件与语义混淆；需同步删除 `convert.subtitleHint` 中的 sidecar 说明、C++ 侧 `writeSubtitleSidecar` 是否保留 |
| U-02 | **字号改用 SpinBox** | `AppTextField` + `IntValidator` | 交互一致性；可复用现有 AppSlider/计数控件或新增 AppSpinBox |
| U-03 | **字体引入专用字体选择框**（列出系统已安装字体、支持搜索/预览） | 免费文本输入 | 需要 `QFontDatabase` 列表 + 下拉/弹窗；与 CodeShot 的字体选择可复用 |
| U-04 | **双语字幕开关 + 双语支持 + 双语字号** | 无 | 需要第二条字幕源（或同一文件双语言轨）、主/副字号、上下排布；SRT/ASS 双文件映射与 libass 的 `-map`/多 `subtitles` filter 需设计 |
| U-05 | **字幕阴影 / 描边 / 颜色 + 预览** | 只有 FontName/FontSize；无预览 | `force_style` 扩展 + 预览（首帧/灯箱或实时渲染），颜色选择器可复用 `ColorPickerPopup` |
| U-06 | 字幕面板整体可用性 | 模式下拉 + 字体文本框 + 字号文本框 + 语言下拉 | 与 U-01..U-05 一起重做信息层级；烧录/软字幕/容器能力联动提示 |

以上 U 项不是「缺陷」，是用户已明确提出的产品改造方向；本轮只记录，不实现。

---

## 5. 截图与证据索引

| 文件 | 说明 |
|---|---|
| `screenshots/subtitles/burn-demo.png` | 原片 / 中文烧录 / 英文烧录 三帧对比（640×360 → 1920×406） |
| `/tmp/ffchan-r3/codec/out/subtitle_demo.mkv` | 烧录产物（3.021 s，h264+aac） |
| `/tmp/ffchan-r3/codec/out/hs/` | HLS 软字幕 master + 变体 + WebVTT |
| `/tmp/ffchan-r3/codec/results.json` | 编解码器/字幕用例原始结果（含命令 args、rc、关键指标） |
| `/tmp/ffchan-r3/codec/subs/` | SRT/ASS 测试字幕（中文、英文、GBK 场景） |

## 6. 未覆盖 / 后续

- 字幕**样式预览**目前只能靠导出后抽帧；没有应用内预览入口（U-05 的一部分）。
- ASS/SSA 复杂样式（定位、卡拉 OK、特效）未做逐帧像素比对；本轮只验证可烧录。
- Windows 真机未测；`C:/` 路径问题在 Linux 上用相对目录 `C:/x.srt` 已复现同一 filtergraph 解析错误。
- 双语字幕需要先定产品交互（两份文件还是一份双语 SRT、双语字号是否独立），再进入实现。
