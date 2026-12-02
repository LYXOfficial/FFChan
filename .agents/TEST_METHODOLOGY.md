# FFChan 测试方法论与案例（Round 1 + Round 2）

> 目的：让下一位 Agent 能在不理解全部实现的情况下，复现、扩展、判定测试。
> 基线：HEAD `7d89ffa`（第一轮修复 + GIF→视频）；详细问题：
> `.agents/ISSUES.md`（R1）、`.agents/ISSUES_ROUND2.md`（R2）。
> 报告：`findings-*.md`、`MANUAL_ROUND2.md`、`FEAT_ROUND2.md`；截图 `.agents/screenshots*/`。

## 1. 核心原则

1. **行为级验证，而非只断言参数字符串**：每个转码/导出用例都要真实执行 `ffmpeg/ffprobe`，用 `ffmpeg -v error -i out -f null -` 完整解码，检查 codec/pix_fmt/尺寸/时长/帧数；内容类用例用首帧 luma、音频过零率（zcr）、像素/文件哈希判定，而不是只看 exit code。
2. **参数构建 + 真实执行双层**：先断言 `buildTranscodeArgs()` 生成的关键参数（顺序、重复、缺失），再执行它，避免“参数看起来对但 ffmpeg 实际失败/静默忽略”。
3. **长尾优先**：所有容器 × 所有 UI 可选编码的真实矩阵（622 组）、copy 矩阵、硬件参数矩阵、极端叠加；对每个失败给出完整命令与 stderr。
4. **边界/异常优先**：0/负/1px/奇数/超大/越界/损坏输入/非法扩展名/start>end/空路径；必须“不崩溃 + 明确失败 + 有错误信息”。
5. **回归用内容断言**：修复过的 P1（reverse+trim）不能只测 exit 0，要用双色/双音调素材验证首帧/首段确实来自裁剪区间。
6. **隔离与可重复**：临时 cwd/QSettings/QTemporaryDir；fixtures 由脚本本地生成；不依赖网络；不修改用户配置；不发出声音；不弹到用户桌面。
7. **两层测试分离**：人工/GUI 测试与新增 feature 测试由不同 Agent 负责，避免“为了测试通过而改产品/改断言”。

## 2. 环境隔离清单（必须）

```bash
source tests/support/quiet-audio.env      # 关键：PULSE/PIPEWIRE/ALSA null，Qt 默认音频设备为 null
export QT_QPA_PLATFORM=offscreen           # unit/gui ctest 默认
export QT_QUICK_BACKEND=software           # 无视频的 QML 冒烟
export QT_FORCE_STDERR_LOGGING=1           # 非 TTY 下也能捕获 qWarning/QML 告警
```

GUI/手动（真实渲染）：

```bash
Xvfb :96 -screen 0 1400x900x24 -nolisten tcp &
env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u XDG_CURRENT_DESKTOP \
  DISPLAY=:96 QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME=none \
  QT_FORCE_STDERR_LOGGING=1 build-tests/src/FFChan
```

- 必须清 `DBUS_SESSION_BUS_ADDRESS`/`WAYLAND_DISPLAY`/`XDG_CURRENT_DESKTOP`，否则 `QFileDialog` 会经 xdg-desktop-portal 弹到用户真实桌面。
- 必须 `source tests/support/quiet-audio.env`；否则 MediaPlayer/AudioPreviewEngine 会从真实扬声器发声（Round 1 已发生过）。
- 视频预览必须用 OpenGL/xcb，`QT_QUICK_BACKEND=software` 下 `VideoOutput` 黑屏。

## 3. 测试层级与工具

| 层级 | 位置 | 说明 |
|---|---|---|
| unit | `tests/unit/tst_*.cpp` | Qt Test，链接 `ffchan_core`（真实实现，非 mock）；每个用例临时目录 |
| gui | `tests/gui/tst_*.cpp` | `QQmlApplicationEngine` 加载真实 `qrc:/qml/MainWindow.qml`，复刻 `Loader.cpp` 上下文属性；截图 |
| e2e | `tests/e2e/test_*.sh` | 真实二进制 + 自建 Xvfb 启动存活；`gui_screenshots.sh` 手动截图 |
| fixtures | `tests/fixtures/generate_fixtures.sh` | lavfi 生成 H.264/HEVC/MPEG2/WMV/VP9/10-bit/444/旋转/音频/GIF/WebP/文档 |
| support | `tests/support/ffchan_test.h` | `runProcess`/`probeJson`/`generateTestClip`/`mediaDuration` |
| lint | `tools/lint/run_lint.py` | QML/i18n/qrc/shell/C++ 告警 + clang-tidy |

构建/运行：

```bash
make test
tools/test/build_tests.sh --target tst_round2_features   # flock 串行
tools/test/run_test.sh tst_round2_features
```

## 4. 案例方案（scheme catalog）

### 4.1 容器/编码矩阵
- 32 容器 × `compatibleVideoCodecs` × `compatibleAudioCodecs` 全笛卡尔，1s 输入，真实转码；统计 `ok/failed/copy/both-none`，失败按根因分类（muxer tag、编码器不支持、参数冲突）。
- 额外 `copy` 矩阵：`canStreamCopy` 返回值 vs 真实 `-c copy`；`copy` 与源编码无关的 UI 风险。
- 判定：静态列表给出的每个组合必须可真实 mux；失败必须归类为“列表错误/参数错误/源头不兼容”，不能只记 exit code。

### 4.2 硬件编码参数矩阵
- `h264_vaapi`/`hevc_vaapi` × `crf`/`bitrate` × preset 各档 × `pixFmt` × scale/pad/crop/rotate/flip/eq/gblur/unsharp/fps/trim/reverse/音频滤镜/元数据/extraArgs。
- 真实执行 + ffprobe + 完整解码；与 libx264/libx265 同参数对照，记录被静默忽略（preset/pixFmt）、降级（10-bit/444→8-bit 420）、失败（小尺寸/AAC 192k）。
- 边界：101/127/128/129、1px、奇数、0、4K、0.1s。

### 4.3 极端参数叠加
- 同时开：奇数 crop + rotate + flip + scale pad + reverse + eq + blur + sharpen + 5 段 EQ + cathedral 混响 + compressor + limiter + loudnorm + trim + fps + hwaccel + stripMetadata + extraArgs。
- 判定：真实成功/明确失败；参数不重复/不互斥；输出可解码；metadata 策略符合预期。

### 4.4 内容正确性（回归）
- reverse+trim：0–2s 黑/2–4s 白 + 440/880Hz 音频；裁剪 0.5–1.5s 后 reverse；首帧 luma 必须 16（黑），音频 zcr≈0.11（440Hz）。
- reverse 预览：`renderPreviewClip(start=0.5,dur=1,reverseVideo)` 首帧应为 16；当前发现为 235（R2-01）。
- 抽帧/GIF/批量：用 ffprobe 帧数/尺寸/时长验证。

### 4.5 新功能：GIF 转视频
- 三入口：首页 shortcut、图片页“转为视频”、媒体页 `gif_to_video` 预设。
- 循环 1/2/3/5/10 → 输出时长 ≈ N×GIF；`-stream_loop N-1` 必须在 `-i` 前。
- 奇数 101×99、1×1、透明、单帧、大写 `.GIF`；mp4/webm/mkv；有/无音频；`-pix_fmt yuv420p`、偶数宽高、可完整解码。
- 边界：非法 loopCount（0/负/101）、起点裁剪、trim+loop、输出路径建议、循环控件只在 GIF 输入时可见。

### 4.6 图片
- 加载：PNG/JPG/WebP/GIF（动/单帧）/透明/大图/损坏/截断/伪扩展名；失败状态（`lastSuccess`/`lastMessage`/`animPlaying`）。
- 导出：PNG 压缩档位体积递减；JPG 4:4:4 渐进式；GIF 颜色/抖动/loop/延迟；ICO 16/256/512/重复/空；AVIF speed；极端参数叠加；1×1/100000×1/16384×1；内存用 `ulimit` 子进程隔离。

### 4.7 文档
- 原生转换矩阵（md/html/txt/csv/docx/xlsx/pdf…）；反向转换验证；PDF→txt 词/行完整性；Markdown 渲染 vs 纯文本预览；缺失引擎回退；损坏输入。
- 外部工具 `pdftotext`/`jpegtran` 可选；不存在时回退路径也要测。

### 4.8 QML/GUI
- 真实 `MainWindow` 加载、5 tab、媒体/图片/文档加载、主题/语言、Wizard 5 步、队列 Popup、最小窗口 960×620、极端参数容错。
- `qInstallMessageHandler` 捕获 QML warning；断言 0 个未知告警（已知问题显式登记）。
- 真实鼠标用 `PillButton.mapToScene(中心)` + `QTest::mouseClick`，不要用截图硬编码坐标。

### 4.9 lint
- QML `qmllint`/`qmlformat`；i18n 键/占位符；qrc 覆盖；shell `bash -n`；C++ `-Wall -Wextra -Wpedantic` + clang-tidy；clang-format 仅报告。
- 目标：0 warnings；修复后 CI 严格通过。

## 5. Round-2 执行清单与结果

| 项 | 方案 | 结果 |
|---|---|---|
| 基线回归 | ctest 10/10 + lint 7/7 | ✅ 全绿（修复后） |
| Round-2 全量（修复后工作树） | ctest 11 项 | ✅ 11/11 全绿；`tst_round2_features` 47 PASS / 0 FAIL（R2-01/02/03/04/05/10 已在工作树修复，未提交） |
| reverse+trim 导出 | 双色/双音调首帧 luma/zcr | ✅ 导出已修复（16/440Hz） |
| reverse 预览 | 同素材 `renderPreviewClip` | ✅ 工作树已修复（首帧 16）；修复前 235/880Hz（R2-01） |
| 显式 VA-API + 小裁剪 | 101×101/200×100 | ❌ 无回退（R2-02） |
| 自动 VA-API + 小裁剪 | libx264→h264_vaapi | ✅ 自动回退软编 |
| 显式 h264_vaapi + 小裁剪 | 101×101/200×100 | ✅ 工作树已回退 libx264（R2-02） |
| 小 GIF + 默认硬件 | 100×100 / 101×99 GIF | ✅ 工作树按 GIF 源尺寸回退软编（R2-04） |
| GIF 循环 | 1/3/10× 时长 | ✅ 1s/3s/3s 等 |
| GIF 奇数 | 101×99 → 100×98/yuv420p | ✅ |
| GIF 1×1 | 自动偶数对齐 | ✅ 工作树 `max(2,...)` 修复（R2-03） |
| GIF 循环+起点 | 3× + 0.2s | ✅ 工作树 effectiveDuration 修复（R2-05） |
| GIF webm/mkv | VP9/H.264 | ✅ |
| AAC 钳位 | 176400/192000 | ✅ 88200/96000 |
| 无 jpegtran 的 4:4:4 渐进式 | PATH 去掉 jpegtran | ❌ 静默变 4:2:0（R2-06） |
| 1x1 GIF / 反向预览 / 显式硬件 | 手工+自动 | 见 MANUAL/FEAT_ROUND2 |
| 人工 GUI | 96 张截图 | Queue/Markdown/PDF/GIF 循环控件通过；反向预览/小 GIF 硬编失败 |

## 6. 两 Agent 分工（用户要求）

- **manual-round2（task-7）**：只做真实 GUI/Xvfb 人工验证，写 `.agents/MANUAL_ROUND2.md` + 96 张 `.agents/screenshots-round2/`；不改测试/产品代码。
- **feat-round2（task-8）**：只做“feat 追加”自动化测试，新增 `tests/unit/tst_round2_features.cpp` + `.agents/FEAT_ROUND2.md`；不改产品代码。
- Lead：独立 C++ 探针复核（reverse preview、显式 VAAPI、小 GIF 硬编、1x1、jpegtran 缺失、loop+start），汇总 ISSUES/TEST_METHODOLOGY，并保证两层互不污染。
- 结果：两层独立得到同一批缺陷（R2-01/R2-03/R2-04），互相验证；人工层额外确认 UI 泛化错误（R2-10）与已修复项（Queue/Markdown/PDF）。

## 7. 打包/CI 验证（补充）

- 构建/打包问题单独记录在 `.agents/BUILD_PACKAGING_NOTES.md`。
- 每次发布前建议检查：`ldd dist/.../FFChan` 不得出现 `not found` 或非预期 `libyaml-cpp.so.*`；在干净目录解压 tarball 后直接运行冒烟。
- Windows nightly 必须在 **CMake 4.x** 下配置；yaml-cpp 使用 `yaml-cpp-0.9.0` + 静态链接。
- Linux CI 需要 `poppler-utils`、`libjpeg-turbo-progs` 才能覆盖 PDF→TXT / 4:4:4 渐进 JPEG 测试。

## 8. 已知限制

- 无真实 GPU/声卡的真机听感/Windows AMF/QSV/NVENC/VideoToolbox 未实测；Xvfb+llvmpipe 只验证渲染结构。
- `QT_QUICK_BACKEND=software` 下 MultiEffect/VideoOutput 不渲染（环境限制，非产品缺陷）。
- 文件对话框必须隔离 DBus；否则会经 portal 弹到用户桌面（测试事故，已在脚本中修复）。
- 截图坐标受主题/字体影响，不要硬编码；用 QML item 真实坐标。
