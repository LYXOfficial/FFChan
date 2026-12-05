# FFChan 测试方法论（现行）

> **定位**：怎么在「不读完全部实现」的前提下，复现、扩展、判定 FFChan 的测试。
> **关系**：命令见根 [`AGENTS.md`](../AGENTS.md) §3，目录树见 [`docs/STRUCTURE.md`](../docs/STRUCTURE.md)，模块细节见 [`docs/arch/`](../docs/arch/README.md)；*问题状态*只认 [`OPEN_ISSUES.md`](OPEN_ISSUES.md)；本文件只管**怎么测、怎么判、证据放哪**。
> **沿革**：Round-1/2 的原始版本（案例目录 + 当时结果表）已并入本文并归档，细节在 git 历史与 `archive/round1-2/`。

---

## 0. 语境（2026-12-05 重定义，优先于下文）

**测试不是开发步骤，是离线批处理。** 三层互不阻塞：

| 层 | 何时 | 做什么 | 阻塞谁 |
|---|---|---|---|
| 开发环 | 每次改动 | 只编译 + 2 秒离屏冒烟 | 不阻塞 |
| 夜间批 | 每晚 / 免费模型 | 受影响测试 + 全量 ctest，产出 ≤10 行失败清单 | 不阻塞当天开发 |
| 发版门禁 | 人工触发 | 全量 ctest + lint + 文档自检 | 只阻塞发版 |

- **新功能默认不写测试**；只给「曾经坏过 / 高风险」的点补，且进夜间批。
- **CI 在 push/PR 只构建**；全量测试放 nightly 与手动触发。
- **台账是备忘，不是债务**：不追求清零，临时/心血来潮的功能不登记。
- **AI 最小读取集**：`AGENTS.md` + 当前任务涉及的文件；禁止读 `archive/`、`REGRESSION_*`、长篇报告。
- 测试红了在台账记一行、第二天修；不影响当天继续加功能。

下文 §1–§7 是**测试怎么写**的参考，不是日常必跑清单。

---

## 1. 六条原则

1. **行为级验证，不只断言参数串**：每个转码/导出用例都要真实执行 `ffmpeg/ffprobe`，用 `ffmpeg -v error -i out -f null -` 完整解码，检查 codec / pix_fmt / 尺寸 / 时长 / 帧数；内容类用首帧 luma、音频过零率（zcr）、像素差（RMSE）判定，**不看 exit code 就下结论**。
2. **参数 + 真实执行双层**：先断言 `buildTranscodeArgs()` 之类生成的关键参数（顺序、重复、缺失、是否在 `-i` 前后），再执行它——避免「参数看着对，ffmpeg 静默忽略」。
3. **长尾优先**：容器 × 编码的真实笛卡尔矩阵、`-c copy` 矩阵、硬编参数矩阵、极端叠加，比只测 MP4+H.264 有价值得多。
4. **边界/异常优先**：0 / 负数 / 1px / 奇数 / 超大 / 越界 / 损坏输入 / 伪扩展名 / `start > end` / 空路径。判据是「**不崩溃 + 明确失败 + 有可读错误**」，不是「顺便崩了也没事」。
5. **回归用内容断言**：修过的 P1 不能只测 exit 0。例：reverse+trim 用「黑白双色 + 440/880 Hz」素材，验证首帧 luma 与 zcr 确实来自裁剪区间。
6. **隔离、可重复、可并行核查**：临时 cwd / 独立配置目录 / `QTemporaryDir`；素材由脚本本地生成；不依赖网络；不写用户真实配置；**不发出声音**；**不弹到用户桌面**；同一缺陷由两条独立路线各测一遍（见 §7.3）。

---

## 2. 完整验证循环（仅发版 / 夜间批，不是日常）

**必须串行**，每步并发 ≤4（见 AGENTS.md §3「资源占用与并发限制」）：

| 顺序 | 做什么 | 命令 | 通过判据 |
|---|---|---|---|
| 1 | 构建用户侧产物 | `cmake --build build -j4`（或 `make JOBS=4`） | 无 error / warning 新增；`build/src/FFChan` 时间戳新 |
| 2 | 离屏冒烟 | `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan` | `EXIT=124`，stderr 无 QML/ShaderEffect/FontAwesome 告警 |
| 3 | 全量测试 | `make test`（或 `ctest --test-dir build-tests -j4 --output-on-failure`） | 全绿；先 `ctest -N` 看条目数，**不要照抄文档里的数字** |
| 4 | 严格 lint | `make lint`（`python3 tools/lint/run_lint.py --all --jobs 4`） | 0 findings；`size`（C++≤600 / QML≤400 行）不得新增超标 |
| 5 | 文档自检 | `python3 tools/docs/check_agent_docs.py` | 0 error |

- 单点改动优先走局部：`tools/test/build_tests.sh tst_image_service && tools/test/run_test.sh tst_image_service`（内部有 `flock`，避免并行构建打架）。
- `tools/test/build_tests.sh` 是**增量构建**；只重跑单个用例用 `tools/test/run_test.sh <正则>`。

---

## 3. 环境隔离清单（不做就会出事）

```bash
source tests/support/quiet-audio.env   # PULSE/PIPEWIRE/ALSA 全指向 null：MediaPlayer/AudioPreviewEngine 不会从真实扬声器发声
export QT_FORCE_STDERR_LOGGING=1        # 非 TTY 也能抓到 qWarning/QML 告警
export TMPDIR=/media/Coding/.ffchan-tmp # /tmp 是 tmpfs，全量 codec matrix 会写满（历史事故）
```

**无头 / 离屏（unit、gui、冒烟）**：`QT_QPA_PLATFORM=offscreen` + `QT_QUICK_BACKEND=software`（ctest 已代为设置）。

**真实 GUI 渲染（手动 / 截图 / 拖放）**：必须自建 Xvfb，别用 `:0`

```bash
Xvfb :97 -screen 0 1600x1000x24 -nolisten tcp &
env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u XDG_CURRENT_DESKTOP \
  DISPLAY=:97 QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME=none QT_FORCE_STDERR_LOGGING=1 \
  FFCHAN_CONFIG_DIR=/media/Coding/.ffchan-tmp/qa/config \
  build/src/FFChan
```

要点：

- **必须清 `DBUS_SESSION_BUS_ADDRESS` / `WAYLAND_DISPLAY` / `XDG_CURRENT_DESKTOP`**：否则 `QFileDialog` 会经 xdg-desktop-portal 弹到用户真实桌面（Round-1 已发生过）。
- **必须独立 `FFCHAN_CONFIG_DIR`**：不污染用户 `ffchan_config.yaml`；不同目录的实例还能并行（单实例锁按目录哈希隔离）。
- 视频预览必须走 OpenGL/xcb；`QT_QUICK_BACKEND=software` 下 `VideoOutput` 一定黑屏——这是环境限制，**不要**据此报缺陷。
- 冒烟/多实例测试设 `FFCHAN_ALLOW_MULTI_INSTANCE=1`（offscreen 模式本来就会跳过单实例锁）。

---

## 4. 测试放哪一层（新增用例先做这个决定）

| 层级 | 位置 | 适合 | 注意 |
|---|---|---|---|
| unit | `tests/unit/tst_*.cpp` | 服务/参数/解析/边界；链接 `ffchan_core` 真实实现，不 mock | 每个用例独立临时目录；能断言参数就先断言参数 |
| gui | `tests/gui/tst_*.cpp` | 真实 `qrc:/qml/MainWindow.qml` + 真实 QML 引擎；截图存 `.agents/screenshots/` | 复刻 `Loader.cpp` 的上下文属性；别硬编码屏幕坐标 |
| e2e | `tests/e2e/test_*.sh` | 真实二进制 + Xvfb 启动存活、真实 ffmpeg 端到端 | 仅 Linux/CTest 启用 |
| fixtures | `tests/fixtures/generate_fixtures.sh` | 用 lavfi 生成确定性素材（codec/像素格式/旋转/音频/GIF/WebP/文档） | 新增素材尽量 seed 固定，可复现 |
| support | `tests/support/ffchan_test.h` | `runProcess` / `probeJson` / `generateTestClip` / `mediaDuration` | 公共逻辑进这里，不要各测试各写一份 |
| lint | `tools/lint/run_lint.py` | QML / i18n / qrc / shell / size / C++ 告警 / clang-tidy / format | 只报告不改代码；`--strict-format` 才阻断 |
| win | `tests/win/` | Windows 右键菜单 COM 处理器宿主（MinGW + Wine） | **不进 CTest**，见 §9 |

**选择规则**：能纯逻辑验证 → unit；必须看真实 QML 行为/布局 → gui；必须真实进程/命令 → e2e。新增测试文件**不需要改 CMake**（glob 自动发现）。

---

## 5. 案例方案库（按被测对象）

### 5.1 容器 × 编码矩阵
- `availableContainers()` × `compatibleVideoCodecs` × `compatibleAudioCodecs` 全笛卡尔，1 s 输入，真实转码；统计 `ok / failed / copy / both-none`，失败按根因归类（muxer tag、编码器未编译、参数冲突），**每条失败附完整命令 + stderr**。
- 单独跑 `-c copy` 矩阵：`canStreamCopy` 的静态判断 vs 真实 `-c copy` 结果。
- 判据：列表给出的组合必须真能 mux；不一致的要么是列表错，要么是参数错，必须归因。

### 5.2 硬件编码参数矩阵
- `h264_vaapi` / `hevc_vaapi` / AMF / QSV / NVENC × 速率控制（bitrate / CRF）× preset × pix_fmt × scale/pad/crop/rotate/flip/eq/gblur/unsharp/fps/trim/reverse/音频滤镜/元数据/extraArgs。
- 真实执行 + ffprobe + 完整解码，并与 `libx264/libx265` 同参数对照，区分**被静默忽略**（preset/pix_fmt）、**降级**（10-bit/444→8-bit 420）、**显式失败**。
- 尺寸边界：101/127/128/129、1px、奇数、0、4K、0.1 s。

### 5.3 极端参数叠加
- 同时开：奇数 crop + rotate + flip + scale pad + reverse + eq + blur + sharpen + 5 段 EQ + 混响 + 压缩器 + 限制器 + loudnorm + trim + fps + hwaccel + stripMetadata + extraArgs。
- 判据：真实成功或明确失败；参数不重复/不互斥；输出可完整解码；元数据策略符合预期。

### 5.4 内容正确性（回归专用）
- reverse+trim：0–2 s 黑 / 2–4 s 白 + 440/880 Hz；裁 0.5–1.5 s 后 reverse → 首帧 luma≈16（黑）、音频 zcr≈0.11（440 Hz）。
- 预览与导出一致性：同参数下 `renderPreviewClip` / 着色器分支 与 导出参数必须对应（历史上模糊强度、box/avg blur 都出过不一致）。
- 抽帧/GIF/批量：ffprobe 帧数、尺寸、时长核对。

### 5.5 图片（`qml/pages/pictures/` + `src/services/image/`）
- 加载：PNG/JPG/WebP/GIF（动/单帧）/透明/大图/截断/损坏/伪扩展名；失败态要检查 `lastSuccess`/`lastMessage`/`animPlaying`。
- 导出：PNG 压缩档体积递减；JPG 4:4:4 + 渐进式；GIF 颜色数/抖动/loop/延迟；ICO 16/256/512/重复/空；AVIF speed；1×1 / 100000×1 / 16384×1；内存用子进程 `ulimit` 隔离。
- **超大图只转换模式**：>144 MP 必须只剩 ≤640 px 预览、编辑参数被清零；>400 MP 拒绝；可用 `FFCHAN_MAX_SOURCE_PIXELS` / `FFCHAN_MAX_EDITABLE_PIXELS` 缩小阈值造用例。
- 裁剪旋转（`cropAngle`）：**预览与导出必须一致**；角度矩阵 15°/45°/±90° 要覆盖，注意大角度会带来透明/填充边带（属已知取舍，见 `OPEN_ISSUES.md`）。

### 5.6 文档（`src/services/document/` + `document/ofd/`）
- 原生转换矩阵（md/html/txt/csv/docx/xlsx/pptx/pdf/ofd…）+ 反向转换 + PDF→txt 词/行完整性 + Markdown 渲染 vs 纯文本预览。
- 引擎回退：Office/WPS COM（仅 Windows）→ Pandoc → 原生 → LibreOffice；**逐级断开**验证回退链与错误信息（`missingEngineFor()`）。
- 扫描件/加密 PDF 必须快速返回可操作提示（不能空转到 60–180 s）；OFD 走原生分支（文本 + 渲染 + PDF/图片导出），加密包与纯字形包分别报错。
- 外部工具缺失时（`pdftotext`/`jpegtran`/`libreoffice`）也要测回退路径，不要假设一定存在。

### 5.7 QML / GUI
- 真实 `MainWindow` 加载：6 页切换、媒体/图片/文档加载、主题明暗、中英切换（**选项标签要随 `i18n.locale` 即时刷新**）、队列浮层、窄窗 960×620、Wizard 6 步、极端参数容错。
- `qInstallMessageHandler` 捕获 QML warning，断言「0 个未登记告警」；测试失败时打印告警清单。
- 点击用 QML item 的真实坐标（`mapToScene(中心)` + `QTest::mouseClick`），**不要**截图硬编码坐标。
- 拖放/文件对话框这类只能真实注入的，用 §6 的工具，而不是"看起来点了"。

### 5.8 系统集成（单实例 / 托盘 / 悬浮控件 / 右键菜单）
- 单实例：无参数第二次启动弹提示；带文件且投递成功**不弹**、文件在已有实例里打开；`FFCHAN_ALLOW_MULTI_INSTANCE=1` 与 offscreen 跳过锁。
- 托盘/悬浮控件/右键菜单：Xvfb 只能验结构（托盘无宿主、无 WM、Wayland 无法定位/置顶），**真机项单独标「仅真机可验证」**，不要当已通过。

### 5.9 静态检查
- `qmllint` + `qmlformat` 解析全部 QML；`i18n` 键集合/动态前缀/QML 引用；`qml.qrc` 覆盖；shell `bash -n`；`size` 行数预算；C++ `-Wall -Wextra -Wpedantic -fsyntax-only` + clang-tidy。目标 0 findings。

---

## 6. 证据与可复用工具

- **截图**：GUI 测试输出到 `.agents/screenshots/`；一整轮放 `screenshots/r<N>/<stream>/`。命名带用例 id（如 `A5-port15-adjust.png`），并在报告里引用文件名。
- **像素核验**：别用眼睛。用 `.agents/r6-tools/imgcheck.py`（尺寸/四角颜色/暗带倾斜/锐度/透明度/RMSE 等）或等价脚本，报告里给数值。
- **GUI 会话管理**：`.agents/r6-tools/gui_lib.sh` 负责「隔离 Xvfb + 独立配置目录 + 启停 + 截图 + 文件对话框处理 + 导出等待」，支持跨 shell 复用 `session.env`。
- **真实拖放**：`.agents/r6-tools/xdnd_drop.c`（X11 XDND 注入），解决"Xvfb 无 WM 拖不了"的老问题。
- **确定性素材**：`.agents/r6-tools/make_assets.py`（方向标记图/透明图/AA 斜线/动图/EXIF/150MP 与 409MP 大图/字幕/内嵌字幕 mkv/OFD/扫描与加密 PDF）。
- 临时文件放 `/media/Coding/.ffchan-tmp`（`TMPDIR`），不要用 `/tmp`。

---

## 7. 判定与记录

### 7.1 结论只有四档
`通过` / `失败（附最小复现 + 期望 vs 实际 + 证据路径）` / `存疑（写清复核条件）` / `本环境不可验证（写明需要什么环境）`。**「代码看起来对」不算通过**。

### 7.2 一条问题必须带齐
编号、级别（P0–P3，按用户影响）、状态、来源（报告 + 小节/行号）、源码位置（按符号名，行号会漂移）、复现命令、实际 vs 期望、证据（截图/stderr/ffprobe 输出）。
**状态只写进 [`OPEN_ISSUES.md`](OPEN_ISSUES.md)**；旧报告只读，不要回改。

### 7.3 两层独立测试（防"为通过而改断言"）
人工/GUI 验证与自动化 feature 测试由不同执行者负责：手动层不改测试/产品；自动层不改产品；Lead 用独立探针复核关键项。两层若各自发现同一缺陷，可信度最高。

### 7.4 判「环境问题」还是「产品问题」
先看 §8 的陷阱表；能通过换 backend / 换环境复现差异的，先归环境，并在报告里写明「环境依赖 + 复现条件」。反过来，环境里出现"偶发"也要至少复现 2 次再定性。

---

## 8. 环境陷阱与误判（高频）

| 现象 | 实际原因 | 处理 |
|---|---|---|
| `VideoOutput` 全黑 / 特效不动 | `QT_QUICK_BACKEND=software` 无 RHI | 换 xcb + OpenGL；或只验结构不报缺陷 |
| 文件对话框没弹，或弹到了真实桌面 | 未清 DBus/portal 变量 | 按 §3 清空 `DBUS_SESSION_BUS_ADDRESS` 等 |
| 测试时电脑突然出声 | 未 `source quiet-audio.env` | 必须 source；否则 MediaPlayer 走真实设备 |
| 写文件失败 `ENOSPC` | `/tmp` 是 tmpfs，被 matrix 写满 | 设 `TMPDIR=/media/Coding/.ffchan-tmp` |
| 第二次启动被单实例挡住 | 有残留实例 / 无 offscreen | offscreen 或 `FFCHAN_ALLOW_MULTI_INSTANCE=1`；正常路径也值得测 |
| 窗口弹不出来/焦点不对 | Xvfb 无窗口管理器 | 只做结构验证；置顶/任务栏/托盘交真机 |
| Wayland 下悬浮控件位置/置顶无效 | 客户端无权定位/置顶，只有 KWin 脚本 | 标记"仅真机可验证"，不要强设 `x/y` |
| 硬件编码器"没检测到" | 无 GPU / 无驱动 / AppImage 打包了 libva | 用纯软编对照；AppImage 用宿主 libva |
| 图片/文档导出"静默降级" | 外部工具缺失（jpegtran/pdftotext/LO） | 显式测缺失路径，确认提示与回退符合预期 |
| lint 全绿但 CI 红 | 本地无 `compile_commands.json`，clang-tidy 段被跳过 | 用 `make lint`（会先 configure），不要裸跑 `run_lint.py` |

---

## 9. 本机无法验证、必须交给 CI / 真机的部分

- Windows：AMF/QSV/NVENC/DXGI 厂商过滤、Office/WPS COM 与 CLIXML 清洗、注册表右键菜单（经典 + Win11 COM）、非 ASCII 路径的注册表/回收站行为、`FFChanShell.dll`。
- 真实 GPU 的预览/着色器/HDR/10-bit、真实声卡的混音试听、Wayland 下的置顶/去任务栏、真实系统托盘。
- 首次向导 6 步完整点击（Xvfb 无 WM 时鼠标点击不可靠，键盘可操作）。

这些项在报告里单独列「未验证（需要 X）」，**不要混进通过率**。

---

## 10. 历史沿革

- Round-1/2：建立「行为级 + 矩阵 + 内容断言 + 隔离」的基本盘，产出 `archive/round1-2/findings-*.md`、`ISSUES*.md`、`MANUAL_ROUND2.md`、`FEAT_ROUND2.md`。
- Round-3/4：加入只读巡检与代码审阅，形成 `archive/round3/` + `archive/round4/FIX_ROUND4.md` 的「测→修→复核」闭环。
- Round-5/6：补齐字幕/HLS/CodeShot/文档引擎矩阵与 GUI 证据链；`r6-tools/` 与 `OPEN_ISSUES.md` 台账从这一轮固定下来。
- 现行版本（本文）：把命令、隔离、层级、案例、证据、判定收敛成一份，作为以后每轮的起点。
