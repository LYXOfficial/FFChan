# FFChan Round-6 全链路回归巡检报告（2026-12-05）

> **性质**：严格只读巡检。未修改 `src/`、`qml/`、`shaders/`、`translations/`、`tests/`、`tools/` 与构建脚本；
> 唯一源码改动是按用户当次「紧急修复 CI 并推送」的指令完成的 Qt 6.8 编译兼容修复（见 §0.1），已单独提交推送。
> **被测基线**：`30bd329`（= `a4a5e09` + 该兼容修复）。修复只把 `QImage::flipped` 换成带版本守卫的同语义调用，
> 在本地 Qt 6.12.1 上走同一 API、像素行为与 `a4a5e09` 完全一致。
> **行号说明**：兼容修复在 `src/services/ImageService.cpp:271` 处插入了 11 行，因此本报告中该文件 >271 的行号
> 比 `a4a5e09`/旧报告中的行号大 11（例如旧 1632 → 现 1644，旧 1717 → 现 1728）。
> **报告分片**：`.agents/r6-findings/{lead,img,media,doc,ui}.md`；截图 `.agents/screenshots/r6/{lead,img,media,doc,doc2,ui,ui2}/`。
> **被测二进制**：`build/src/FFChan`（MinSizeRel + LTO，3,271,408 B），与工作树 `30bd329` 一致（`cmake --build -n` 无待编译项）。

---

## 0. 结论摘要

- **自动化基线全绿**：离屏冒烟 `EXIT=124` 且 stderr 0 行；`ctest` **23/23**（296.66 s）；`make lint` **7/7、0 findings**。
- **CI 阻塞已修复并推送**：`30bd329 fix(build): keep Qt 6.8 CI kits building`，`origin/main` 已同步（详见 §0.1）。
- **本轮新发现**：P0 = 0；P1 = 1 类（2 处同类硬编码中文，R6-01）；P2 = 11 项（R6-02…R6-08、R6-11、M-27a、IMG-Q1/Q3）；P3 = 20 项（R6-09/10/12…R6-22、M-27b、M-6…M-11）；另 3 项环境疑似/未确认（M-pause、M-11、DOC-07）。
  - 亮点：`cropAngle` 全角度矩阵（0/±15/45/-90/180）**预览与导出方向/尺寸/透明区域一致**（RMSE 3.7–5.1，仅缩放重采样误差）；
    拖放路由（字幕/代码/文档/图片）、单实例对话框、i18n 热切换主路径、CodeShot fallbackFont 等均通过。
- **既有行为（非本轮回归）**：队列浮层每次入队自动展开并遮挡右侧参数面板（`b22795a` v0.2 引入，
  round3 `docs.md:84/103` 已记录过同类摩擦），记为 P3 建议项，不视为本轮 feat 回归。
- **未落实/受影响**：Windows 专有路径（AMF/QSV/COM/单实例 raise）、真实 GPU/声卡、向导全 6 步点击在本环境无法完整验证（§7）。

### 0.1 唯一的源码改动（用户当次指令，已推送）

| 项 | 内容 |
|---|---|
| 问题 | CI（Qt 6.8.3）编译失败：`ImageService::applyImageTransformation()` 无条件调用 Qt 6.9 才有的 `QImage::flipped()` |
| 修复 | 新增 `flippedImage()` 帮助函数：`QT_VERSION >= 6.9` 用 `flipped()`，否则回退 `mirrored()`（两分支像素等价）；`applyTransform()` 复用同一帮助函数 |
| 提交 | `30bd329`，仅 `src/services/ImageService.cpp`（+16/−9） |
| 验证 | `build` 重建成功；`tst_image_service` 91 passed、`tst_image_large` 11 passed、`tst_qml_smoke` 33 passed；`make lint` 7/7；离屏冒烟 `EXIT=124`；已 `git push origin main`（a4a5e09..30bd329） |
| 备注 | 按用户要求**没有**提交/推送任何未完成的 md、截图或脚本；工作树中他人未提交的 workflow/文档改动未被触碰 |

---

## 1. 测试环境与执行命令

### 1.1 环境

| 项 | 值 |
|---|---|
| 主机 | Linux x86_64，16 核 / 23 GB，Mesa llvmpipe（软件 OpenGL 4.6，`direct rendering: Yes`） |
| Qt | 6.12.1（构建树）；CI 对照为 Qt 6.8.3 |
| FFmpeg / FFprobe | `/usr/bin/ffmpeg` n9.1（GPL），含 libass / libx264 / libvpx / VA-API |
| 隔离方式 | 每个测试流独立 `Xvfb :111`–`:118` + 独立 `FFCHAN_CONFIG_DIR`/`XDG_*`；`QT_QPA_PLATFORMTHEME=none`；`unset DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY XDG_CURRENT_DESKTOP`；`source tests/support/quiet-audio.env`（音频全部走 null sink） |
| 窗口 | 主窗口 1180×730；窄窗用例 960×620；向导 620×600 |
| 临时目录 | `TMPDIR=/media/Coding/.ffchan-tmp`（/tmp 为 12G tmpfs） |

### 1.2 关键命令

```bash
# 自动化基线（串行）
QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan; echo EXIT=$?
TMPDIR=/media/Coding/.ffchan-tmp ctest --test-dir build-tests --output-on-failure -j2
make lint JOBS=4

# GUI 会话（每个流）
source .agents/r6-tools/gui_lib.sh
gui_start <stream> :11x        # Xvfb + 私有配置 + 应用
gui_pick_file <bx> <by> <abs>  # 键盘驱动 QFileDialog（Alt+N → 路径 → Return）
gui_shot <name>                # import -window（主窗口坐标 1:1）

# 像素核验
python3 .agents/r6-tools/imgcheck.py info|corners|band|sharp|alpha|diff <file>
ffprobe -v error -show_streams <file>
```

### 1.3 复现工具（新增，未跟踪，可复用）

| 文件 | 作用 |
|---|---|
| `.agents/r6-tools/gui_lib.sh` | 隔离 GUI 会话（Xvfb/配置/启停/截图/文件对话框/导出等待），状态持久化到 `session.env`，支持跨 bash 调用 `gui_attach` |
| `.agents/r6-tools/xdnd_drop.c` | **真实 X11 XDND 拖放注入器**（`gcc -o xdnd_drop xdnd_drop.c -lX11`），已实测可把 `.srt/.py/.md/.png` 拖进窗口；解决「Xvfb 无 WM 无法测拖放」的限制 |
| `.agents/r6-tools/make_assets.py` | 确定性素材生成（方向标记图/透明图/AA 斜线/动图/EXIF/150MP 大图/409MP 超限图/字幕/内嵌字幕 mkv/OFD/扫描 PDF/加密 PDF） |
| `.agents/r6-tools/imgcheck.py` | 尺寸/四角颜色/暗带倾斜/锐度/透明度/RMSE 等像素核验 |

---

## 2. 自动化基线结果

| 检查 | 命令 | 结果 |
|---|---|---|
| 工作树 | `git status --porcelain` | 无源码改动（仅他人未提交的 workflow/文档 + 本会话未跟踪的 `.agents/r6-*`） |
| 构建一致性 | `cmake --build build -n` / `cmake --build build-tests -n` | 无待编译项；`build/src/FFChan` 3,271,408 B 与 `30bd329` 对应 |
| 离屏冒烟 | `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan` | `EXIT=124`，stderr 0 行 |
| 全量测试 | `TMPDIR=/media/Coding/.ffchan-tmp ctest --test-dir build-tests -j2` | **23/23 通过**，296.66 s（19 unit + 2 gui + 1 e2e + fixtures） |
| 严格 lint | `make lint JOBS=4` | **7/7 通过、0 findings**：32 QML / 957 i18n 键（873 引用）/ 38 资源 / 8 shell / 15 TU warnings + clang-tidy；format 5 个非阻断漂移 |
| i18n 键一致性 | AGENTS.md §3 脚本 | 通过（957 键，en/zh 一致） |

测试规模抽样：`tst_image_service` 91、`tst_qml_smoke` 33、`tst_image_large` 11、`tst_codec_matrix`（622 组真实转码）全通过。

---

## 3. 覆盖矩阵（按流）

> 图例：✅ 通过；⚠️ 部分/受限；❌ 失败（缺陷）；➖ 未测（原因见备注）。
> 详细证据与逐步记录见对应 `.agents/r6-findings/<stream>.md`。

### 3.1 图片工坊（stream `img`，99 张截图）

| 用例 | 结果 | 证据/说明 |
|---|---|---|
| A1 载入/启用裁剪，裁剪后尺寸显示 | ✅ | 默认 80% → 1280×800（1600×1000 源）正确 |
| A2 cropAngle 0 / +15 / −15 / +45 / −90 / 180（调整→查看结果→导出 PNG） | ✅ | 六角度导出均 1280×800；内容旋转 −15/−45…（与框架 +15 互逆，拉直语义正确）；预览 vs 导出 RMSE 3.7–5.1；透明占比 0/1/11/21.7%；`img/A2-crop*-adjust.png`、`-result.png` |
| A2 方向一致性（不再依赖四角，用 TOP/BOTTOM 标签 + 暗带斜率） | ✅ | +15° 框架↔−15° 内容、−15° 对称；`img/A2-crop45-result.png` |
| A3 角度 15° 下拖四角手柄缩放/尺寸联动 | ⚠️ | 曾因队列浮层遮挡阻塞约 20 分钟，解锁后继续（结论见 img.md §1） |
| A4 「查看结果」/切页签往返一致性 | ✅ 部分 | 0° 逐像素 diff；切页签往返已补 |
| A5 竖图/方图 ±15/45 | ⚠️ | 见 img.md 增量 |
| A6 四路导出（单图 PNG / 动图帧 / ICO / FFmpeg 路径 TIFF·AVIF） | ⚠️ | 见 img.md 增量 |
| B 整图旋转 rotateDeg × rotateScale × rotateCropOverflow，显示尺寸 vs 实际导出 | ⚠️ | Lead 独立抽测：24° + 两开关关 → 显示 1495×1252，实际导出 **1495×1252** ✅；另两模式见 §3.5 |
| C AA 算法 supersample/bicubic/bilinear/neighbor | ⚠️ | 见 img.md 增量 |
| D 百分比/maxLongEdge × 裁剪/旋转联动 | ⚠️ | 见 img.md 增量 |
| E >144MP 大图模式（装载/禁用页签/±90/翻转/FFmpeg 导出/409MP 拒绝） | ⚠️ | Lead 侧已完成装载+UI+中英截图（§3.5）；旋转/翻转导出由 img 流补 |
| F 批量/并排对比/命名 | ⚠️ | 见 img.md 增量 |
| G 设置页透明棋盘格配色（浅/深/重启） | ⚠️ | 见 img.md 增量 |
| 队列浮层遮挡（阻塞测试的根因） | ❌ | 见 R6-08（既有行为，非回归） |
| cropAngle 越界透明边带 | ❌ | 见 R6-09（P3，新发现） |
| 45° 调整裁剪框视图被画布裁切 | ❌ | 见 R6-10（P3，新发现） |

### 3.2 媒体 / 视频 FX / 字幕（stream `media`，147 张截图）

| 用例 | 结果 | 证据/说明 |
|---|---|---|
| A1 三模式按钮启用态（不烧录时禁用添加） | ✅ | 符合 AGENTS 约定 |
| A2 真实 X11 XDND 拖入 `.srt`/`.ass` | ✅ | 用 `xdnd_drop` 自动化，单文件稳定；轨道语言/标题/模式可改 |
| A3 中文文件名/英文内容语言自动探测 | ✅ | `中文字幕.srt`→zho、`english.srt`→eng |
| A4 双语烧录（主 24pt 底部 + 副 19pt 上方） | ✅ | 2.7 s 实时 QML 叠加正常；mp4+mkv 导出抽帧双字幕正确；`media/A4-bilingual-preview-2s.png`、`A4-bilingual-export-frame2.png` |
| A5 内嵌双轨 `si=N`（软/烧录） | ✅ | ffprobe：zho default=1、eng default=0、forced=0；烧录帧双字幕正确；`A5-embedded-burn-frame2.png` |
| A6 不兼容组合（AVI/FLV + 软字幕） | ⚠️ | 校验与本地化通过（入队被禁、中英文案），但提示文案「将自动改为烧录」与实际「禁用并要求手动改」矛盾（M-6/R6-25）；FLV 下拖字幕还误弹媒体替换框（M-7/R6-26） |
| A7 trim 1–5 s + 字幕 `setpts` 偏移 | ✅ | 导出 4.000 s；0.5 s 源无字幕、2.5 s 源显示 TWO_TIMECODE；`A7-trim-frame-0.5/2.5.png` |
| A8 960×620 窄窗字幕语言下拉 | ⚠️ | 下拉项完整无溢出，但固定 126px 关闭态省略长名（M-10/R6-29）；顶栏队列按钮遮挡「更换/清除」（M-9/R6-28） |
| B9/B10 模糊预览 vs 导出（M-27） | ❌ | 同半径 11：预览 checker 区 Laplacian 方差 79.4 vs 导出 3.2（约 25× 更糊）；box/avg 预览逐像素相同但导出不同（M-27a/M-27b） |
| B11 缩放算法（Spline/Bicubic/Lanczos 等） | ✅ | 导出侧三种算法 md5/体积均不同；预览由 GPU 缩放不体现 swscale flags（已知限制） |
| 硬编核查（AMD RX6600 + VA-API） | ✅ | `/dev/dri/renderD128` 存在，默认 `h264_vaapi` 真实导出成功，**不存在**「硬编不可用却默认选中」 |
| C12–C14 队列 3 并发 / 图文档串行 / 暂停取消 | ➖ 未测 | 时间边界；由接手方在阶段 4 补齐 |
| D15 probeMedia 计时 / D16 混音面板 | ➖ 未测 | 同上 |
| 播放→暂停后预览黑屏、时间轴卡 00:00.1 | ⚠️ 待复测 | 2 次复现，疑似 llvmpipe/VideoOutput 环境问题（M-pause，非确证产品缺陷），需原生 GPU 复测 |

**媒体流新增发现（保留原编号便于对照 `media.md`）**

| ID | 级别 | 问题 | 文件:行号 | 证据 |
|---|---|---|---|---|
| M-27a | **P2** | 模糊预览与导出强度严重不一致（M-27 未修） | 预览 `qml/pages/ConvertPage.qml:3487` + `shaders/video_fx.frag:63-95`（13-tap 近似） vs 导出 `src/services/FFmpegService.cpp:2975`（`gblur=sigma`） | `media/B9-gaussian-preview.png`、`B10-blur-export-gaussian-frame.png`、`B10-blur-compare-preview-vs-export.png` |
| M-27b | P3 | 「方框/均值模糊」预览映射到同一着色器分支（逐像素 maxdiff=0），导出却分别 `boxblur`/`avgblur` | `ConvertPage.qml:3487,3510`、`video_fx.frag:68-83`、`FFmpegService.cpp:2970-2973` | `media/B9-box-preview.png`、`B9-avg-preview.png` |
| M-6 | P3 | 不支持软字幕的容器提示「将自动改为烧录」，但校验直接禁用入队并要求手动改（文案/行为矛盾，中英文均验证） | `ConvertPage.qml` 校验提示 + `FFmpegService.cpp` resolveSubtitlePlan | `media/A6h-flv-soft-zh.png`、`A6t-en-flv-soft-error.png` |
| M-7 | P3 | FLV 下拖入字幕文件不提示「不支持软字幕」，反而弹「放弃当前更改/替换并清除参数」的媒体替换框 | `qml/MainWindow.qml:35-38` + `ConvertPage.qml:940-951` | `media/A6r-en-flv-soft.png` |
| M-8 | P3 | 切换 UI 语言后字幕模式被重置为「不烧录」、轨道显示「不使用/Not used」，再导出会丢字幕配置 | `ConvertPage.qml:4551-4570` | `media/A6l-en-flv-soft.png` |
| M-9 | P3 | 960×620 顶栏「队列」按钮盖住「更换」，「清除」被裁 | `qml/MainWindow.qml` 顶栏 + `ConvertPage.qml` 顶部按钮 | `media/A8b-narrow-clean.png` |
| M-10 | P3 | 字幕语言下拉固定 126 px，长名关闭态省略（`西班牙语 (s…`），无溢出 | `ConvertPage.qml` 语言下拉 | `media/A8f-narrow-long-language.png` |
| M-11 | P3 | 多文件 XDND 注入偶发不稳定/`MainWindow.qml:648 TypeError`（单文件 100% 成功，疑注入器连续拖放问题，非确证产品缺陷） | `qml/MainWindow.qml:648` | `media/A4d-multidrop-4s.png`、`A4g-multidrop-wait8.png` |

### 3.3 文档 / CodeShot / 单实例（stream `doc` + `doc2`，56 张截图）

| 用例 | 结果 | 证据/说明 |
|---|---|---|
| A1 OFD→TXT/Markdown/HTML/DOCX | ✅ 4/4 | 各 0.206–0.207 s，中文正确、UTF-8；`doc/A1-ofd-txt.png`、`07/08/09-*` |
| A2 加密 OFD | ✅ | ≤0.13 s 明确「已加密…请另存为未加密文件」，无输出文件；`doc/11b-encrypted-ofd-detail.png` |
| A3 纯字形无 Unicode 的 OFD | ✅/⚠️ | 自带素材不是真纯字形（`&#x45;`=「E」，见 DOC-02）；**自造「TextObject 无 TextCode」包后正确报错** ≤1.5 s；`doc/15b-true-glyph-detail.png` |
| A4 OFD 耗时（不得走 Office 长超时） | ✅ | 全部 0.206–0.207 s，无 COM/LibreOffice 调用 |
| B5 扫描件 PDF→TXT | ✅ | 0.22 s 返回可操作提示（先导图片再 OCR）；`doc/B5-scanned-reject.png` |
| B6 加密 PDF | ✅ | 0.15 s 提示先解除保护；`doc/25b-encrypted-pdf-detail.png` |
| B7 有文本层 PDF 对照 | ✅ | 0.207 s，中文完整；`doc/26-pdf-txt-success.png` |
| C8 cleanEngineOutput（假 soffice 输出 CLIXML） | ❌ | 任务详情原样显示 `<Objs …><S S="Error">…` XML（DOC-04/R6-18）；`doc/C8-engine-log-RAW-XML.png` |
| D CodeShot fallbackFont Auto | ✅ | 自动解析 Noto Sans Mono CJK SC，中文正常（423×412） |
| D fallbackFont None | ✅ | 方框（411×385），与 Auto 同区域 RMSE 21.4 / 15% 像素差；`doc/D11-fallback-none.png` |
| D fallbackFont 指定拉丁字体 | ⚠️ 设计待确认 | 指定 Liberation Sans 后中文**仍正常**（Qt 系统合并），只有 None 才方框；与「指定即唯一回落源」预期不符（DOC-08/R6-21） |
| D nowrap + maxLineWidthPx=400 | ✅ | 省略号正常（492×222） |
| D 分页（776 行、按行数） | ✅ | 徽标「8 页」，导出恰 8 个文件 `long_code_1..8.png`；首页有标题栏、后续页独立卡片；`doc/D13b-pagination-8pages.png` |
| E14 单实例（同 TMPDIR + 同配置） | ✅ | 弹「已在运行」且不起第二个主窗口；`doc/E14-single-instance-dialog.png` |
| E14b 单实例（TMPDIR 不同） | ❌ | 两个完整主窗口并存、无弹窗（R6-11，P2）；`doc/E14b-tmpdir-bypass-two-windows.png` |
| E15 不同 `FFCHAN_CONFIG_DIR` 并行 | ✅ | 两实例可并存；`doc/E15-two-instances-parallel.png` |
| E16 stale 锁（kill -9 后重启） | ✅ | 1.67 s 出现主窗口，无 30 s 阻塞 |
| F17 同步卡顿（56 MB 1080p 30 s 媒体） | ✅ | 接受→对话框关闭 0.13 s、元数据 0.28 s、预览首帧 0.18 s；无可感知秒级卡顿（但 M-13 代码路径仍在，见 §5.1） |
| F 文档预览精确计时 | ⚠️ 受限 | 无头文件对话框键盘不稳定，只取得定性 <0.5 s |

### 3.4 UI/UX 与 i18n（stream `ui` + `ui2`，132 张截图）

| 用例 | 结果 | 证据/说明 |
|---|---|---|
| A 大图模式三连（英文仍中文 / 与缩放浮条重叠 / 双提示重复） | ❌ | R6-01、R6-02、R6-03；`ui/A1-large-zhWarn-in-enUI.png`、`A1-large-overlap-zh-crop.png`、`A1-large-narrow-overlap.png` |
| A 动图帧预算截断警告（英文界面） | ❌ | R6-01；`ui2/A2-anim-trunc-en.png` |
| B 六页 × 双语热切换全量截图 | ✅ 主路径 | 仅 `AppComboBox` 当前值徽标失效（R6-04）；其余页面即时刷新 |
| B 未绑定 `i18n.locale` 静态清单（70 行） | ⚠️ 风险 | 多数当前仍能刷新，列清单备查（R6-16） |
| C C++ 服务层硬编码中文（图片载入/导出、PDF、OFD） | ❌ | R6-05、R6-06；CodeShot 二进制/超大文件错误**已 i18n**（通过） |
| C 队列冲突态英文化 | ✅ | `File Exists` 正确；`已中断/已跳过` 等未触发（R6-17） |
| D 输出路径框初载滚动位置 | ❌ P3 | R6-12 |
| D 编码器提示中间省略 | ❌ P3 | R6-13；`ui/D11-hint-avif-en-crop.png` |
| D 960 窄窗字幕语言下拉截断 | ❌ P3 | R6-14 |
| D 960 图片页底部条溢出 | ❌ P3 | R6-15 |
| D 深色主题对比度/图标可见性 | ✅ | 各页正常；A2 重叠在深色同样复现 |
| D 下拉框窄窗自动向上展开、夹在窗口内 | ✅ | `ui/D15-narrow-codec-dropdown-open.png` |
| D 语言/主题重启保持 | ✅ | `ui/D16-restart-dark-en2.png`；注意 `gui_start` 会用仓库根被 gitignore 的 `ffchan_config.yaml` 覆盖会话配置（测试夹具陷阱，非产品问题） |

### 3.5 Lead 侧独立复核（stream `lead`，独立 Xvfb）

| 用例 | 结果 | 证据/说明 |
|---|---|---|
| 自动化基线（冒烟/ctest/lint/构建一致性） | ✅ | §2 |
| 单实例：同 `TMPDIR` 第二实例 | ✅ | 390×164「FFChan 已在运行」+「我知道了」；关闭后第二进程退出、主窗口保留；`requestActivate` 生效（`xdotool getwindowfocus` 落主窗）；`lead/09-single-instance-dialog.png` |
| 单实例：不同 `TMPDIR` | ❌ P3 | 两个实例同时打开主窗口（R6-11） |
| 拖放：`.srt` → 已有视频 | ✅ | 自动切「软字幕」、1 条轨道、语言自动 zho；`lead/03-after-drop-srt.png` |
| 拖放：中文文件名 `中文字幕.srt` | ✅ | 第 2 条轨道、zho；`lead/05-drop-chinese-name.png` |
| 拖放：`en.srt` | ✅ | 自动识别英语 eng；`lead/07-drop-en-srt.png` |
| 拖放：`.py` → 代码截图页 | ✅ | 自动切页、语言 Python、标题 demo.py、中文正常渲染；`lead/18-code-page-repaint.png` |
| 拖放：文档页拖 `.md` 留在文档页（当前页优先） | ✅ | `lead/19-drop-md-on-doc.png` |
| 拖放：文档页拖 PNG → 图片页（图片优先于文档/媒体） | ✅ | `lead/20-drop-image-on-doc.png` |
| 拖放：未知扩展名 `.xyz` | ❌ P2 | 弹「替换并清空参数」→ 跳音视频页 → 报「仅支持音视频文件…」（R6-07）；`lead/21,22` |
| 大图模式 15000×10000：装载/禁用编辑页签/旋转区/中英文警告 | ✅/❌ | 功能可用；警告问题见 R6-01/02/03；`lead/23b-after-huge-load.png`、`lead/25-large-mode-en.png` |
| 动图帧预算（`FFCHAN_ANIM_FRAME_BUDGET_MB=1`）英文界面警告 | ❌ | 中文警告 + 浮条遮挡（R6-01）；`lead/26-anim-warning-en.png` |
| 24° 整图旋转 + 两开关关：显示尺寸 vs 实际导出 | ✅ | 显示 1495×1252 ↔ `identify` 实际 1495×1252；四角透明符合外接框语义；`rot/45-both-off-size.png`、`rot/46-export-both-off.png` |
| 队列浮层行为（入队自动展开/外部点击/Esc/toggle） | ⚠️ | 外部点击可关；Esc 关不掉；每次入队自动展开遮挡右栏（R6-08）；`lead/27,28,29,30` |
| 首次向导 6 步 | ⚠️ 受限 | 第 1 步渲染正常（`lead/11-wizard-step1.png`）；无 WM 的 Xvfb 下向导窗口鼠标点击不生效（键盘可操作），未能走完 6 步——环境限制，非产品结论 |

---

## 4. 新发现问题清单（P0–P3）

> 每条含：现象、根因定位（`文件:行号`，已 `grep -n` 在当前提交复核）、复现、实际 vs 期望、证据。
> 编号规则：`R6-*` 为本报告主编号；`M-*`（media 流）、`IMG-Q*`（img 流）、`DOC-*`（doc 流）为分报告原编号，保留以便与 `.agents/r6-findings/*.md` 对照。
> 「新发现」= 未见于 `.agents/archive/round4/FIX_ROUND4.md` / `.agents/archive/round5/FEATURES_ROUND5.md` / `round3/*.md`。

### P1（严重：英文界面大面积中文，属 i18n 硬伤）

#### R6-01（P1）大图模式/动图截帧警告由 C++ 写死中文，英文界面不翻译
- **文件:行号**：`src/services/ImageService.cpp:1643-1649`（`activateLargeMode()` 的 `m_loadWarning`）、`src/services/ImageService.cpp:1728-1734`（`framesTruncated` 警告）。
- **复现**：`language: en` 配置启动 → 图片页载入 `huge_15000x10000.png`（>144MP）；或 `FFCHAN_ANIM_FRAME_BUDGET_MB=1` 载入 `anim_4f.gif`（4 帧）。
- **实际**：界面其余全英文，左下警告仍为
  「超大图片（15000×10000，15000 万像素）：已关闭编辑，仅支持格式转换与输出尺寸调整」和
  「动图帧数过多，仅加载前 1 帧（共 4 帧，内存上限 1 MB）」。
- **期望**：所有面向用户的警告走 `i18n`（代码里其它服务层错误已有部分 i18n Key，可复用）。
- **证据**：`.agents/screenshots/r6/lead/23b-after-huge-load.png`、`lead/25-large-mode-en.png`、`lead/26-anim-warning-en.png`、`ui/A1-large-zhWarn-in-enUI.png`、`ui2/A2-anim-trunc-en.png`。
- **建议修法**：沿用仓库已有先例——`CodeShotService::readCodeFile()` 返回 `errorKey`（如 `codeShot.openError.tooLarge`）由 QML `i18n.tr()` 翻译（`src/services/CodeShotService.cpp:3006-3022`）。可给 `ImageService` 增加 `loadWarningKey`/`loadWarningArgs` 两个只读属性（大图 `imageService.warning.large`、动图 `imageService.warning.animTruncated`），QML 侧翻译并按 `warnArgs` 填充；同时在 `translations/*.json` 增加对应键。
- **新发现**（Round-5 遗留，未修）。

#### R6-02（P2）大图警告条与右下缩放浮条视觉重叠，末尾文字被吞
- **文件:行号**：`qml/pages/PicturesPage.qml:1642-1651`（缩放浮条 `z:30`、`bottomMargin:60`、`height:36`）与 `qml/pages/PicturesPage.qml:1749-1762`（警告条 `z:6`、`bottomMargin:62`、横跨整宽）。
- **复现**：同 R6-01 载入大图 → 观察底部。
- **实际**：浮条（4%/118%）压在警告条右端，警告尾部「…输出尺寸调整」/「…1 MB）」被遮挡；像素实测重叠约 139×27 px；960×620 下断句更乱。
- **期望**：警告条右侧留出浮条宽度，或浮条移到警告条上方，或警告条限宽 `width - 浮条宽度`。
- **证据**：`ui/A1-large-overlap-zh-crop.png`、`ui/A1-large-narrow-overlap.png`、`lead/23b`、`lead/26`。

#### R6-03（P2）同一信息双提示 + 单位口径不一致
- **文件:行号**：`qml/pages/PicturesPage.qml:1846-1853`（右侧 `pictures.largeMode.notice`，文本在 1851）与 `ImageService.cpp:1643-1649`（左下警告）。
- **实际**：右侧英文通知「Large image (over 144 MP)…」，左下中文「…15000 万像素…」；同一件事两处出现，且「15000 万像素」不符合常用「1.5 亿像素 / 150 MP」表述；另有「40000 万像素」同类文案（`ImageService.cpp:1389/1462/1699`）。
- **期望**：二选一（建议保留右侧结构化通知，左下仅显示一次性轻提示并自动消失），数字统一为「1.5 亿 / 150 MP」。
- **证据**：`lead/25-large-mode-en.png`、`ui/A1-large-zhWarn-in-enUI.png`。

### P2（常见路径功能/反馈错误、明显 UX 误导）

#### R6-04（P2）`AppComboBox` 当前值「不推荐」徽标不随语言热切换
- **文件:行号**：`qml/components/AppComboBox.qml:78-86`（`text: i18n.tr("common.notRecommended")` 未绑定 `i18n.locale`）；同文件 `:167-175` 列表项徽标同样写法（列表弹出时会重建、表现为英文）。
- **复现**：音视频页选一个「不推荐」编码器（如 MP4 + MPEG-1）→ 语言切 English → 字段仍是「不推荐」，展开列表却是「Not recommended」。
- **期望**：`text: (i18n.locale, i18n.tr(...))` 或抽成随 locale 的绑定。
- **证据**：`ui/B5-badge-*.png`、`ui/D15-narrow-codec-dropdown-open.png`（两段裁剪 sha256 相同）。
- **新发现**（与任务书点名的 56 处未绑定 `i18n.locale` 线索一致）。

#### R6-05（P2）`ImageService` 面向用户的错误文案硬编码中文（载入/导出）
- **文件:行号**：`src/services/ImageService.cpp:1486`（无法解码）、`:1683`（仅支持图片格式）、`:1699`（尺寸过大）、`:2947`（无法创建临时文件）。
- **复现（英文 UI）**：载入损坏 PNG/`.txt`/`absurd_21000x19500.png`；导出到 `/proc/x.png` → 队列「详情」。
- **实际**：状态栏/队列详情为中文；同页其它提示已是英文。
- **期望**：`errorKey`/i18n 或至少按 locale 返回（建议同样用 `errorKey` + `args`，QML 翻译）。
- **证据**：`ui/C1-*.png`、`ui/C3-*.png`；Lead 侧 `lead/22`（媒体错误条同样问题，属 R6-07 的分支）。

#### R6-06（P2）`DocumentService` 面向用户的错误文案硬编码中文；OFD 加密错误重复两次
- **文件:行号**：`src/services/DocumentService.cpp:5507`（PDF 加密）、`:5512`（PDF 无文本层）、`:4453`（OFD 加密）。
- **复现（英文 UI）**：`scanned.pdf`→TXT、`encrypted.pdf`→TXT、`encrypted.ofd`→TXT。
- **实际**：失败详情全中文；OFD 加密同一句出现两次（原文 + `[Native]` 前缀）。
- **根因（重复部分）**：`src/core/TaskQueueManager.cpp:1246-1252` 失败时把日志末 3 行追加到原因，而 `DocumentService.cpp:5581/5685` 的日志行带 `[Native]`/`[LibreOffice]` 前缀，导致 `reason.contains(tail.left(40))` 判重失败 → 同一句再拼一遍。
- **期望**：i18n + 去重（同一原因只报一次，引擎名作为前缀而非重复整句）。
- **证据**：`ui/C4-*.png`、`ui/C5-*.png`、`doc/11b-encrypted-ofd-detail.png`、`doc/21b-ofd-pdf-fail-detail.png`。

#### R6-07（P2）拖入未知扩展名被当作媒体处理：弹替换确认 → 跳页 → 错误文案不对题
- **文件:行号**：`qml/MainWindow.qml:69-71`（`routeDroppedFile()` 最后一个 `else` 无条件 `confirmThenLoad("media", …)`）。
- **复现**：图片页/文档页拖入任意 `junk.xyz`（后台已有媒体文件）。
- **实际**：① 弹「替换并清空参数？当前文件已调好的裁剪、滤镜与混音参数将被清空」（媒体页文案，即使当前在图片页）；② 确认后跳到音视频页；③ 红条「仅支持音视频文件，请勿在此导入静态图片或文档」——与 `.xyz` 无关。
- **期望**：未识别类型直接忽略或提示「不支持的文件类型」，不弹替换、不切页。
- **证据**：`lead/21-drop-unknown.png`、`lead/22-drop-unknown-confirmed.png`。

#### R6-08（**P2**，既有行为非回归）队列浮层每次入队自动展开，遮挡右侧参数面板；Esc 关不掉；吞掉第一次外部点击
- **文件:行号**：`qml/MainWindow.qml:205-212`（`onTaskEnqueued → queueFlyout.open()`，`b22795a` v0.2 引入）；`qml/components/QueueFlyout.qml:66-68`（宽 420、高 ≤520、`closePolicy: CloseOnEscape | CloseOnPressOutside`）。
- **复现**：图片页连续「加入队列并导出」→ 浮层弹出盖住右侧「格式与缩放」至「裁剪与旋转」大部分控件；按 Esc 无效；点浮层外（预览区）可关闭；点右上角「队列」按钮可 toggle。
- **期望**：入队不强制展开（或展开时不遮挡参数面板/可点击穿透）；Esc 能关闭。
- **证据**：`lead/27-queue-open.png`、`lead/28-queue-after-esc.png`（与 27 字节相同）、`lead/29-queue-after-outside.png`。
- **备注**：`b22795a` 引入的既有交互，round3 `docs.md:84/103` 已记录同类摩擦；**不计入本轮 feat 回归**，是否改由用户/下轮决定。

### P3（观感/低概率/需权衡）

| ID | 问题 | 文件:行号 | 证据 |
|---|---|---|---|
| R6-09 | `cropAngle=±90°` 时旋转裁剪框超出源图，导出出现**透明竖带**（21.7% 透明）且界面无提示（PNG 透明、JPG 会填黑/背景色） | `src/services/ImageService.cpp:1951`（`applyCrop` 直接按 `-cropAngle` 旋转裁切，无边界校验）；`:805-807`（源图外采样为透明） | `img/A2-cropm90-result.png`、`img/A2-cropm90-adjust.png` |
| R6-10 | **P2** 大裁剪框 + cropAngle 15°/45° 时旋转框角柄越出预览画布（只 2 个可见且被边缘裁切），无法拖角缩放（IMG-Q3） | `qml/pages/PicturesPage.qml:1170-1330`（裁剪覆盖层未按外接框留白） | `img/A3-full15-adjust.png`、`img/A2-crop45-adjust.png` |
| R6-23 | 替换警告默认开启（`overwrite/warn=true`），同路径重复导出每次弹「替换」并积压冲突任务（IMG-Q4）；可用不同输出名规避 | `qml/pages/SettingsPage.qml:831`、`src/core/TaskQueueManager.cpp:428-438` | `img/62-after-manual-export.png` |
| R6-11 | **P2** 单实例锁文件放在 `QDir::temp()`，两实例 `TMPDIR` 不同时锁路径不同 → 同一 `FFCHAN_CONFIG_DIR` 也能同时打开两个完整主窗口（配置/历史可能互相覆盖） | `src/main.cpp:52-53` | `doc/E14b-tmpdir-bypass-two-windows.png`、正确行为 `doc/E14-single-instance-dialog.png`、`lead/09-single-instance-dialog.png` |
| R6-12 | 输出路径框初载滚动到末尾，长路径开头被裁掉（显示 `ests/test-fixtures/…`） | `qml/pages/PicturesPage.qml:3102-3112`（`AppTextField` 仅 `text:` 绑定，`qml/components/AppTextField.qml` 无 `cursorPosition` 归零逻辑） | `lead/03-pictures-loaded.png`、`ui/D10-*.png` |
| R6-13 | 英文下「由内置编码器导出」提示过长，被**中间省略**成 `by the···in encoder`（切词不雅） | `qml/pages/PicturesPage.qml:3161/3165`（`elide: Text.ElideMiddle`） | `ui/D11-hint-avif-en-crop.png`、`ui/D11-hint-tiff-en-crop.png` |
| R6-14 | 960 窄窗字幕轨道「语言」下拉截断为 `Chinese (z…` | `qml/pages/ConvertPage.qml` 字幕轨道卡片窄列 | `ui/D12-*.png` |
| R6-15 | 960×620 图片页底部元数据栏溢出：文件名消失、`Replace` 被裁 | `qml/pages/PicturesPage.qml:1677-1730` | `ui/D14-*.png` |
| R6-16 | 70 行 `i18n.tr(...)` 未显式绑定 `i18n.locale` 的静态风险清单（当前仅 R6-04 实测失效，其余因模型/委托重建暂可刷新） | `ConvertPage.qml` 58 行、`CodeShotPage.qml` 6 行、`AppComboBox.qml` 2 行、`PicturesPage.qml`/`SettingsPage.qml`/`Wizard.qml`/`LinuxFFmpegWizardDialog.qml` 各 1 行（明细见 `ui.md §B2`） | `ui/B1-zh-*.png`、`ui/B2-en-*.png` |
| R6-17 | `TaskQueueManager` 的「已中断/已跳过/输出路径与输入文件相同」等中文串（未触发，代码核实） | `src/core/TaskQueueManager.cpp` | 代码核实 |
| R6-18 | `cleanEngineOutput()` 未覆盖 Pandoc/LibreOffice：CLIXML/长 stderr 原样进任务详情（本轮矩阵 C8 未通过） | 唯一调用点 `src/services/DocumentService.cpp:4941`（Office COM）；Pandoc 未清洗 `:4729-4730`；LibreOffice 未清洗 `:4791-4792` | `doc/C8-engine-log-RAW-XML.png`、`doc/36-engine-log-detail.png` |
| R6-19 | OFD 目标格式仍展示 PDF，但原生 OFD 分支必然拒绝 PDF（点击转换 100% 失败） | `src/services/DocumentService.cpp:3545-3549`（目标含 pdf）与 `:4437-4451`（直接报不支持） | `doc/20-ofd-pdf-target.png`、`doc/21b-ofd-pdf-fail-detail.png` |
| R6-20 | CodeShot 指定纯拉丁回落字体时中文仍正常（Qt 继续系统字体合并），只有 None 才方框——需确认「指定字体是否应为唯一回落源」 | `src/services/CodeShotService.cpp:1812-1827` | `doc/D11b-fallback-latin.png`、`doc/D12-latin-zh-crop.png` |
| R6-21 | CodeShot 分页第 2 页起行号从 1 重新计数（源码行号不延续），规范未明确 | `qml/pages/CodeShotPage.qml` / `src/services/CodeShotService.cpp`（PagePlan） | `doc/D13b-page1-top.png`、`doc/D13b-page2-top.png` |
| R6-22 | PDF 输入的默认目标格式是 `XPS`（目标列表首项），输出扩展名自动变 `.xps`；默认路径耗时未测 | `src/services/DocumentService.cpp:3569` | `doc/24-encrypted-pdf-loaded.png` |

> 另：`doc/DOC-02` 是**素材问题而非产品缺陷**——`glyph_only.ofd` 的 `TextCode` 写成了 `&#x45;`（合法 Unicode 'E'），真实纯字形包（TextObject 无 TextCode）能正确报错；建议修 `.agents/r6-tools/make_assets.py:331-336` 而不是改产品判据。
> 另：`img/O-2`（覆盖警告开关不生效）经 Lead 核对为**误报**——YAML 键是嵌套的 `overwrite: {warn: true}` 而非扁平 `overwrite/warn`，`Settings.cpp:424` 写入、`:306` 读取；建议后续复测时用 `grep -A2 '^overwrite'` 确认。

---

## 5. 对照 `.agents/archive/round4/FIX_ROUND4.md` / `.agents/archive/round5/FEATURES_ROUND5.md`

### 5.1 Round-4 遗留项状态（本轮复核）

| ID | Round-4 状态 | 本轮复核 |
|---|---|---|
| M-13 `probeMedia/refreshVersion` 同步跑在 GUI 线程 | ⏸ 未做 | **代码路径仍在**：`Loader.cpp:186`（启动）、`:226`（切路径后）同步调用 `refreshVersion()`。本轮实测 56 MB 1080p30s 媒体：接受→对话框关闭 0.13 s、元数据 0.28 s、预览首帧 0.18 s，**无明显卡顿**（本机 ffmpeg 快 + 能力缓存命中）；冷启动/慢 PATH 下仍有风险，属待异步化项 |
| M-27 预览着色器与导出滤镜像素级一致性 | ⏸ 未做 | **仍存在（实测量化）**：同半径 11 时预览 checker 区 Laplacian 方差 **79.4 vs 导出 3.2（约 25× 更糊）**；且「方框/均值模糊」预览逐像素相同（maxdiff=0），导出分别用 `boxblur`/`avgblur`（`FFmpegService.cpp:2970-2973`）。预览 `shaders/video_fx.frag:63-95`（13-tap 近似） vs 导出 `FFmpegService.cpp:2975`（`gblur=sigma`）。详见 §3.2 的 M-27a/M-27b 与 `media.md` |
| D9 PDF→图片内存预算（非流式） | ⚠️ 部分 | **未变**（沿用 Round-4：预算上限，非逐页流式） |
| P2-6 队列/服务长等待不可中断 | ⚠️ 部分 | **未变**：`TaskQueueManager.cpp:85` 循环 `waitForDone(2000)`；`DocumentService.cpp:2644` 预览池 `waitForDone(120000)` |
| P3-7 其余 UI 线程探针 | ⚠️ 部分 | **未变**（同上） |
| P2-10 `previewDocument()` 同步 | ⚠️ 部分 | **未变**：`DocumentsPage.qml:288` 仍同步调用 `docService.previewDocument(...)` |
| Windows 真机项（YAML 非 ASCII、AMF/QSV、单实例 raise、COM/WPS） | 未验证 | 本轮仍无法验证（Linux only） |

### 5.2 Round-5 功能项状态（本轮复核）

| 项 | 状态 |
|---|---|
| 字幕多轨 / 双语烧录 / QML 实时叠加 / 内置编码器样式 | ✅ 主路径通过（拖入 srt/ass、语言自动探测、双语预览与导出见 media 流） |
| sidecar 模式移除 | ✅ 模式列表只剩 不烧录/软字幕/烧录 |
| CodeShot 高亮库 / 分页 / nowrap / fallbackFont | ✅ fallbackFont Auto/None/指定 三态通过（doc 流）；分页见 doc 流 |
| 序号命名 / 批量冲突 / 失败原因全文 | ✅ 通过（Round-5 修复保持） |
| Windows FFmpeg 下载向导 / 6 步向导 | ⚠️ Linux 无法验证 Windows 下载；向导第 1 步渲染正常，全 6 步受 Xvfb 无 WM 限制未走完 |
| 语言切换刷新下拉标签 | ✅ 主路径；**R6-04 徽标例外** |
| MKV 软字幕统一 srt（ASS/SSA 样式不保留） | ⚠️ 已知限制，保持（用户决策项） |
| MP4 首条字幕 default 标志 | ⚠️ 已知限制，保持 |

---

## 6. 需用户拍板/权衡的问题

1. **大图模式双提示条去留**：右侧结构化通知（i18n 正常）+ 左下 C++ 警告（写死中文、重叠、重复）。建议保留右侧、删除/弱化左下，或反之以警告条为主但必须修 i18n 与避让。涉及 R6-01/02/03。
2. **单实例「唤起 + 弹窗」双动作 vs 静默置前**：现状是「唤起旧窗 + 仍然弹 390×164 提示」。用户需要明确提醒 vs 打扰；若改静默置前，需确认「用户第二次启动无任何反馈」可接受。
3. **`validateCombination` 阻断 vs 降级**：不兼容组合目前是「入队前硬拦截并禁用按钮」；是否改为「允许入队 + 自动降级并提示原因」（更宽松但可能产出非预期结果）。
4. **MKV 软字幕是否保留 ASS/SSA 样式**：现状统一转 `srt`（样式丢失）。保留需要 mkvmerge 或 libass 重编码，成本高；确认是否继续接受。
5. **cropAngle 越界**：±90° 等大角度下裁剪框超出源图会产生透明/填充边带。选择「自动约束裁剪框不越界（会改用户框）」还是「允许越界 + 明确警告」（R6-09）。
6. **未知文件拖放**：忽略 vs 明确「不支持的类型」toast（R6-07）。
7. **队列浮层自动展开**：保持自动展开（进度可见）但右移/半透明/不挡参数面板，或改为仅状态栏通知（R6-08，既有行为）。
8. **单实例锁路径**：改用 `AppPaths::dataDirectory()`（更稳，但不同 TMPDIR 的便携副本将互相排斥）vs 保持现状（R6-11）。
9. **CodeShot 指定回落字体的语义**：现状「指定纯拉丁字体」时 Qt 仍会自动合并系统 CJK 字体（中文正常），只有「None」才方框。若产品意图是「指定字体 = 唯一回落源」，需强制 `NoFontMerging`（会改变现有观感）；否则维持现状并把 UI 文案说清（DOC-08/R6-20）。
10. **OFD 目标格式是否隐藏 PDF**：OFD 原生分支必然拒绝 PDF，但目标格式里仍显示 PDF（100% 失败）。建议隐藏或改为「需 WPS」提示（DOC-03/R6-19）。
11. **PDF 输入默认目标 XPS**：`compatibleTargets` 首项是 XPS，加载 PDF 后输出扩展名自动变 `.xps`；是否改为更常用的 TXT/DOCX/PNG（DOC-06/R6-22）。
12. **CodeShot 分页行号**：第 2 页起从 1 重新计数，是否应延续源码行号（如 101–200）（DOC-07/R6-21）。

---

## 7. Linux 环境无法验证的 Windows 项（下轮/CI 需覆盖）

1. Windows FFmpeg 下载向导（winget/curl/tar/PowerShell 分支、`<app-dir>/ffmpeg` 安装与 `-version` 校验）。
2. AMF/QSV/NVENC 硬编探测与参数（`h264_amf` cqp、`av1_amf` qvbr）、DXGI 厂商过滤、纯 AMD 机器不暴露 NVENC。
3. Office/WPS COM 引擎、PowerShell CLIXML 清洗的真实路径；LibreOffice/Pandoc 回退链在 Windows 的路径/超时。
4. 单实例 `raiseMainWindow()` 的真实 z 序（本环境无 WM，只验证了 `requestActivate` 焦点）。
5. Windows 非 ASCII 路径的 YAML 往返、`QLockFile`/临时文件路径、`moveToTrash` 回收站行为。
6. 真实 GPU 下的视频预览/着色器与 HDR/10-bit 渲染；真实声卡的实时混音听感（本环境为 null sink）。
7. `cleanEngineOutput()` 的 Windows Office COM 分支（`DocumentService.cpp:4941`）本轮无法在 Linux 触发；Linux 侧只验证到 Pandoc/LibreOffice **未接入**清洗（R6-18）。
8. CodeShot 字体回落依赖 Qt 平台字体合并策略，Windows/macOS 的 `NoFontMerging` 与系统 CJK 行为需真机复核（R6-20）。
9. Windows 自带 Qt 6.8.3 的 CI 编译已由 `30bd329` 修复；仍建议在本轮 CI 通过后回归一次 Windows 构建矩阵。

---

## 8. 证据索引

| 目录 | 内容 |
|---|---|
| `.agents/screenshots/r6/lead/` | Lead 独立复核：拖放路由、单实例、大图中英、动图警告、队列浮层（41 张） |
| `.agents/screenshots/r6/img/` | 图片工坊：cropAngle 六角度 adjust/result、拖角、导出件、队列遮挡（176 张） |
| `.agents/screenshots/r6/media/` | 媒体/字幕/模糊/缩放：xdnd 拖放、双语预览与导出抽帧、内嵌轨、trim、B9–B11（146 张） |
| `.agents/screenshots/r6/doc/`、`doc2/` | 文档 OFD/PDF、CodeShot、单实例（56 + 79 张） |
| `.agents/screenshots/r6/ui/`、`ui2/`、`rot/` | 六页双语、窄窗、大图警告、i18n 残留（129 + 3 张）；Lead 旋转尺寸核对（10 张） |
| **合计** | **640 张 PNG**（`find .agents/screenshots/r6 -name '*.png' | wc -l`） |
| `.agents/r6-findings/*.md` | 各流逐条记录（含行号、命令、产物） |
| `/media/Coding/.ffchan-tmp/` | `ctest-baseline.log`、`lint-baseline.log`、`lint-after-fix.log`、素材 `r6/assets/`、各流会话目录 |

---

## 9. 结论与建议顺序

1. **P1 先修**：R6-01（C++ 警告走 i18n）——同时覆盖大图与动图两处，改动集中在 `ImageService` + 两个 `i18n` Key。
2. **P2 次之**：R6-02/03（同一区块布局/去重）、R6-04（一个绑定）、R6-05/06（服务层错误 i18n）、R6-07（路由 else 分支）。
3. **P3 批量**：R6-09…R6-17 可在同一次 UI 收口里处理（路径框 cursor、elide 策略、窄窗布局、未绑定 locale 清单）。
4. **不建议本轮动**：R6-08（既有交互，需产品决策）、M-27（渲染管线级一致性，需独立任务）、M-13/P2-10（异步化重构）。
