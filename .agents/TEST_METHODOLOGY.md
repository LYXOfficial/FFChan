# FFChan 手动测试方法论（夜间慢测）

> **定位**：给「夜间手动慢慢测」用——按改动面选场景、怎么造样本、怎么判、怎么记。
> **与自动化无关**：仓库只剩 5 个纯逻辑单测，命令在 [`docs/BUILD_AND_CI.md`](../docs/BUILD_AND_CI.md)；本文件**不涉及** `build_tests` / `ctest`。
> **状态只记**：[`OPEN_ISSUES.md`](OPEN_ISSUES.md)。

---

## 0. 取舍：测什么、不测什么

**手动测试不是把功能全点一遍。** 先判断这次改动属于哪一类，只测「改动面 + 相邻风险面」。

**必须测（任一命中）：**

- 会**写 / 覆盖 / 删除用户文件**（导出、重命名、覆盖确认）。
- 会**崩溃 / 卡死 / 内存暴涨**（大文件、超大 PDF、批量、硬编）。
- **跨线程 / 跨进程 / 外部命令**（ffmpeg、pdftoppm、LibreOffice、Pandoc、PowerShell）。
- 用户能看到的**失败提示**（错误文案、重复提示、静默失败）。

**可以跳过：**

- 纯文案、颜色、间距 → 编译 + 冒烟即可。
- 纯内部重构（行为不变）→ 看 diff + 冒烟。
- 本地无法验证的（Windows 注册表、真实 GPU、真实托盘、Wayland 置顶）→ 标「未验证」，**不假装通过**。
- 全笛卡尔矩阵 → 抽「一个代表 + 一个边界」，别在夜里把 500 个组合跑一遍。

**时间预算**：日常改动 5 分钟内；夜间慢测一次专注 1–2 个模块，不要贪多。**超时就停，记未测项。**

**红线**：没测就不写「已验证」。

---

## 1. 六条原则

1. **行为级验证，不只断言参数串**：真实执行 `ffmpeg/ffprobe`，用 `ffmpeg -v error -i out -f null -` 完整解码，检查 codec / pix_fmt / 尺寸 / 时长 / 帧数；内容类用首帧 luma、音频过零率（zcr）、像素差（RMSE）判定，**不看 exit code 就下结论**。
2. **参数 + 真实执行双层**：先看生成的关键参数（顺序、重复、缺失、是否在 `-i` 前后），再真实跑一遍——避免「参数看着对，ffmpeg 静默忽略」。
3. **长尾优先**：容器 × 编码的抽代表组合、`-c copy`、硬编参数、极端叠加，比只测 MP4+H.264 有价值。
4. **边界 / 异常优先**：0 / 负数 / 1px / 奇数 / 超大 / 越界 / 损坏输入 / 伪扩展名 / `start > end` / 空路径。判据是「**不崩溃 + 明确失败 + 有可读错误**」。
5. **回归用内容断言**：修过的 P1 不能只看 exit 0。例：reverse+trim 用「黑白双色 + 440/880 Hz」素材，验证首帧 luma 与 zcr 确实来自裁剪区间。
6. **隔离、可重复、不打扰**：临时 cwd / 独立配置目录；素材本地生成；不依赖网络；不写用户真实配置；**不发出声音**；**不弹到用户桌面**。

---

## 2. 夜间慢测的做法

1. **选一个模块**（例如今晚只测文档），按 §4 挑 2–3 个场景。
2. **准备隔离环境**（§3）：独立 `FFCHAN_CONFIG_DIR`、独立 `TMPDIR`、静音、Xvfb。
3. **造样本**：用 ffmpeg / 图片工具现场生成最小样本；不要依赖仓库里的大素材。
4. **执行 + 取证**：记录命令、期望 vs 实际、ffprobe 输出或像素数值。
5. **回到台账**：通过的不写；失败的按 §5 记一行到 `OPEN_ISSUES.md`。
6. **收工**：清掉临时目录；**不写轮次报告、不存截图、不建 archive**。

---

## 3. 环境隔离（不做就会出事）

```bash
source tests/support/quiet-audio.env   # PULSE/PIPEWIRE/ALSA 全指向 null，不会从真实扬声器发声
export QT_FORCE_STDERR_LOGGING=1        # 非 TTY 也能抓到 qWarning/QML 告警
export TMPDIR=/media/Coding/.ffchan-tmp # /tmp 是 tmpfs，大样本会写满
```

**所有手动 / Agent 启动一律走隔离启动器**，不要直接跑二进制：

```bash
# 无窗口冒烟
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan

# 真实 GUI（自动起私有 Xvfb）
tools/test/run-isolated.sh ./build/src/FFChan
```

启动器自动做：独立 `FFCHAN_CONFIG_DIR` / XDG / `TMPDIR`、清空 `DBUS_SESSION_BUS_ADDRESS` / `WAYLAND_DISPLAY`、私有 Xvfb、`FFCHAN_ALLOW_MULTI_INSTANCE=1`、退出时清理。

测单实例行为时加 `--single-instance`：保留锁（私有配置目录已与用户实例隔离），默认则跳过锁。

要点：

- **必须清 `DBUS_SESSION_BUS_ADDRESS` / `WAYLAND_DISPLAY` / `XDG_CURRENT_DESKTOP`**：否则 `QFileDialog` 会经 xdg-desktop-portal 弹到真实桌面。
- **必须独立 `FFCHAN_CONFIG_DIR`**：不污染用户配置；单实例锁按目录哈希隔离，否则会和用户自己的实例互斥。
- 视频预览必须走 OpenGL/xcb；`QT_QUICK_BACKEND=software` 下 `VideoOutput` 一定黑屏——这是环境限制，**不要据此报缺陷**。

---

## 4. 场景库（按被测对象）

> 每个模块先记住**最容易坏的 3 件事**，其余按需展开。

### 4.0 各模块最容易坏的 3 件事（要点）

- **媒体**：音画同步；烧录字幕后仍能播；`-c copy` 与容器兼容性。
- **图片**：EXIF 方向；透明通道；大角度裁剪越界。
- **文档**：没有 LibreOffice/Pandoc 时的原生回退链；PDF→PNG 逐页；非 ASCII 路径。
- **代码截图**：中文/emoji 字体回落；分页行号连续；超长行换行/截断。
- **队列**：取消后子进程残留；同路径输出冲突；同一错误提示重复两次。
- **常驻**：第二次启动的文件转发；关窗是否真退；Wayland 下置顶/任务栏行为。

### 4.1 容器 × 编码
- `availableContainers()` × `compatibleVideoCodecs` × `compatibleAudioCodecs` **抽代表**，1 s 输入，真实转码；失败按根因归类（muxer tag、编码器未编译、参数冲突），每条失败附完整命令 + stderr。
- 单独跑 `-c copy`：静态判断 vs 真实结果。
- 判据：列表给出的组合必须真能 mux；不一致要么列表错，要么参数错。

### 4.2 硬件编码参数
- `h264_vaapi` / `hevc_vaapi` / AMF / QSV / NVENC × 速率控制 × preset × pix_fmt × scale/pad/crop/rotate/flip/eq/gblur/unsharp/fps/trim/reverse/音频滤镜/元数据/extraArgs。
- 真实执行 + ffprobe + 完整解码，并与 `libx264/libx265` 同参数对照，区分**被静默忽略**（preset/pix_fmt）、**降级**（10-bit/444→8-bit 420）、**显式失败**。
- 尺寸边界：101/127/128/129、1px、奇数、0、4K、0.1 s。

### 4.3 极端参数叠加
- 同时开：奇数 crop + rotate + flip + scale pad + reverse + eq + blur + sharpen + 5 段 EQ + 混响 + 压缩器 + 限制器 + loudnorm + trim + fps + hwaccel + stripMetadata + extraArgs。
- 判据：真实成功或明确失败；参数不重复/不互斥；输出可完整解码。

### 4.4 内容正确性（回归专用）
- reverse+trim：0–2 s 黑 / 2–4 s 白 + 440/880 Hz；裁 0.5–1.5 s 后 reverse → 首帧 luma≈16（黑）、音频 zcr≈0.11（440 Hz）。
- 预览与导出一致性：同参数下预览着色器分支与导出参数必须对应（历史上模糊强度、box/avg blur 都出过不一致）。
- 抽帧/GIF/批量：ffprobe 帧数、尺寸、时长核对。

### 4.5 图片
- 加载：PNG/JPG/WebP/GIF（动/单帧）/透明/大图/截断/损坏/伪扩展名；失败态检查 `lastSuccess`/`lastMessage`/`animPlaying`。
- 导出：PNG 压缩档体积递减；JPG 4:4:4 + 渐进式；GIF 颜色数/抖动/loop/延迟；ICO 16/256/512/重复/空；1×1 / 100000×1 / 16384×1。
- **超大图只转换模式**：>144 MP 只剩 ≤640 px 预览、编辑参数清零；>400 MP 拒绝。
- 裁剪旋转（`cropAngle`）：**预览与导出必须一致**；15°/45°/±90° 覆盖；大角度透明/填充边带是已知取舍（见 `OPEN_ISSUES.md`）。

### 4.6 文档
- 原生转换矩阵（md/html/txt/csv/docx/xlsx/pptx/pdf/ofd…）+ 反向转换 + PDF→txt 词/行完整性 + Markdown 渲染 vs 纯文本预览。
- 引擎回退：Office/WPS COM（仅 Windows）→ Pandoc → 原生 → LibreOffice；**逐级断开**验证回退链与错误信息（`missingEngineFor()`）。
- 扫描件/加密 PDF 必须快速返回可操作提示（不能空转到 60–180 s）；OFD 走原生分支，加密包与纯字形包分别报错。
- 外部工具缺失时（`pdftotext`/`jpegtran`/`libreoffice`）也要测回退路径。

### 4.7 QML / GUI
- 6 页切换、媒体/图片/文档加载、主题明暗、中英切换（选项标签要随 `i18n.locale` 即时刷新）、队列浮层、窄窗 960×620、Wizard 6 步、极端参数容错。
- 捕获 QML warning，确认「0 个未登记告警」。
- 拖放/文件对话框只能真实注入；Xvfb 无 WM 时鼠标点击不可靠，用键盘可操作的部分做。

### 4.8 系统集成（单实例 / 托盘 / 悬浮控件 / 右键菜单）
- 单实例：无参数第二次启动弹提示；带文件且投递成功**不弹**、文件在已有实例里打开。
- 托盘/悬浮控件/右键菜单：Xvfb 只能验结构（托盘无宿主、无 WM、Wayland 无法定位/置顶），**真机项单独标「仅真机可验证」**。

---

## 5. 判定与记录

### 5.1 结论只有四档

`通过` / `失败（附最小复现 + 期望 vs 实际）` / `存疑（写清复核条件）` / `本环境不可验证（写明需要什么环境）`。

**「代码看起来对」不算通过。**

### 5.2 一条问题必须带齐

编号、级别（P0–P3，按用户影响）、状态、源码位置（按符号名，行号会漂移）、复现命令、实际 vs 期望。

**状态只写进 [`OPEN_ISSUES.md`](OPEN_ISSUES.md)**；不写轮次报告、不存截图、不建 archive。

### 5.3 判「环境问题」还是「产品问题」

先看 §6 的陷阱表；能通过换 backend / 换环境复现差异的，先归环境。反过来，环境里的「偶发」也要至少复现 2 次再定性。

---

## 6. 环境陷阱与误判（高频）

| 现象 | 实际原因 | 处理 |
|---|---|---|
| `VideoOutput` 全黑 / 特效不动 | `QT_QUICK_BACKEND=software` 无 RHI | 换 xcb + OpenGL；或只验结构不报缺陷 |
| 文件对话框弹到真实桌面 | 未清 DBus/portal 变量 | 按 §3 清空 `DBUS_SESSION_BUS_ADDRESS` 等 |
| 测试时电脑突然出声 | 未 `source quiet-audio.env` | 必须 source |
| 写文件失败 `ENOSPC` | `/tmp` 是 tmpfs | 设 `TMPDIR=/media/Coding/.ffchan-tmp` |
| 第二次启动被单实例挡住 | 有残留实例 / 无 offscreen | offscreen 或 `FFCHAN_ALLOW_MULTI_INSTANCE=1` |
| 窗口弹不出来 / 焦点不对 | Xvfb 无窗口管理器 | 只做结构验证；置顶/任务栏/托盘交真机 |
| Wayland 下悬浮控件位置/置顶无效 | 客户端无权定位/置顶，只有 KWin 脚本 | 标「仅真机可验证」 |
| 硬件编码器「没检测到」 | 无 GPU / 无驱动 | 用纯软编对照 |
| 图片/文档导出「静默降级」 | 外部工具缺失（jpegtran/pdftotext/LO） | 显式测缺失路径 |

---

## 7. 本机无法验证、必须交给真机的部分

- **Windows**：AMF/QSV/NVENC/DXGI 厂商过滤、Office/WPS COM 与 CLIXML 清洗、注册表右键菜单（经典 + Win11 COM）、非 ASCII 路径的注册表/回收站、`FFChanShell.dll`。
- **真实硬件**：GPU 预览/着色器/HDR/10-bit、真实声卡混音、Wayland 置顶/去任务栏、真实系统托盘。
- **首次向导 6 步完整点击**（Xvfb 无 WM 时鼠标点击不可靠）。

这些项单独列「未验证（需要 X）」，**不要混进通过率**。
