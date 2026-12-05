# Round-6 Lead 侧独立复核记录

> 环境：Xvfb `:115` 1600×1000×24、`QT_QPA_PLATFORM=xcb`、`QT_QPA_PLATFORMTHEME=none`、
> `DBUS_SESSION_BUS_ADDRESS`/`WAYLAND_DISPLAY`/`XDG_CURRENT_DESKTOP` 已清空、
> `FFCHAN_CONFIG_DIR=/media/Coding/.ffchan-tmp/r6/lead/work`、
> `source tests/support/quiet-audio.env`。
> 被测二进制：`build/src/FFChan`（commit `30bd329` = a4a5e09 + Qt 6.8 兼容修复，Qt 6.12 行为与 a4a5e09 相同）。
> 截图目录：`.agents/screenshots/r6/lead/`。

## L-01（P2，新发现）拖入不支持的文件类型 → 弹「替换并清空参数」、跳到音视频页、提示文案错位

- **复现**：在图片页已载入图片、音视频页此前载入过视频的后台状态下，把一个不支持的文本文件
  `junk.xyz`（内容任意）从文件管理器拖到窗口中部 (500,300)。
- **实际**：
  1. 弹出「替换并清空参数？当前文件已调好的裁剪、滤镜与混音参数将被清空。」（这是**音视频页**的替换确认，
     但用户当前在图片页）；
  2. 点「替换并清空」后跳到「音视频」页，顶部红条提示「仅支持音视频文件，请勿在此导入静态图片或文档」；
  3. 原视频与字幕轨道未被覆盖（还好），但用户被强行切页并看到与 `.xyz` 无关的错误文案。
- **期望**：不认识的文件类型应直接忽略或给出「不支持的文件类型」提示，**不**弹替换确认、不切页。
- **根因**：`qml/MainWindow.qml:69-71` `routeDroppedFile()` 最后的分支
  ```qml
  } else {
      confirmThenLoad("media", function() { openInConvert(localPath, "", keepParams, true) })
  }
  ```
  把所有未识别的文件都当成媒体处理。
- **证据**：`.agents/screenshots/r6/lead/21-drop-unknown.png`（替换确认弹窗）、
  `.agents/screenshots/r6/lead/22-drop-unknown-confirmed.png`（跳到音视频页 + 红条）。
- **对照**：`.agents/archive/round4/FIX_ROUND4.md §8` 只覆盖了「代码文件拖入」，未覆盖未知扩展名。

## L-02（P1，已知线索已复现）大图模式底部警告：英文界面仍中文 + 与缩放浮条重叠 + 与右侧通知重复 + 单位不一致

- **复现**：中文界面载入 `huge_15000x10000.png`（>144 MP）→ 截图；设置页语言切到 English（热切换）→
  回图片页 → 截图。
- **实际（英文界面）**：
  1. 左下警告条仍是中文：「超大图片（15000×10000，15000 万像素）：已关闭编辑，仅支持格式转换与输出尺寸调整」；
  2. 该警告条右端被右下角缩放浮条（`4%`）**遮挡**，末尾文字「…输出尺」被截断（浮条 z=30 压在警告 z=6 上）；
  3. 右侧橙色面板已有英文通知 `Large image (over 144 MP)...`，与左下警告**语义重复**；
  4. 「15000 万像素」与右侧「over 144 MP / 超过 1.44 亿像素」口径不一致（15000×10000=1.5 亿=15000 万，
     但通常表述为 1.5 亿像素）。
- **期望**：警告文案走 i18n（随 locale 切换）；不与缩放浮条重叠；与右侧通知二选一或明确分工；单位统一。
- **根因**：
  - `src/services/ImageService.cpp:1632-1637` `activateLargeMode()` 里 `m_loadWarning` 硬编码中文；
  - `qml/pages/PicturesPage.qml:1740-1770` 警告条 `anchors.bottomMargin: 62`，而缩放浮条
    `qml/pages/PicturesPage.qml:1646-1668` `anchors.bottomMargin: 60, height: 36`，两者在底部 60–96 px
    范围内水平重叠（警告条横跨整宽，浮条右对齐）；
  - 右侧通知 `qml/pages/PicturesPage.qml:1846-1853`（`pictures.largeMode.notice`）与底部警告重复。
- **证据**：`.agents/screenshots/r6/lead/23b-after-huge-load.png`（中文）、
  `.agents/screenshots/r6/lead/25-large-mode-en.png`（英文界面仍中文 + 浮条遮挡 + 右侧英文通知）。

## L-03（P3，环境稳健性）单实例锁文件放在 `QDir::temp()`，两个实例 `TMPDIR` 不同时会同时打开主窗口

- **复现**：实例 A 用 `TMPDIR=/media/Coding/.ffchan-tmp` 启动；实例 B 同一 `FFCHAN_CONFIG_DIR`
  但 `TMPDIR` 未设置（`/tmp`）启动。
- **实际**：两个实例都成功启动并各显示完整主窗口（没有「已在运行」对话框）。
  用同一 `TMPDIR` 重试时行为正确：第二个实例只弹 390×164 的「FFChan 已在运行」对话框，点「我知道了」后退出。
- **根因**：`src/main.cpp:52-58` 锁路径为 `QDir::temp().filePath("ffchan_instance_<hash>.lock")`，
  `QDir::temp()` 受 `TMPDIR` 影响；`AppPaths::dataDirectory()` 只参与哈希，未参与目录选择。
- **影响**：常规桌面启动两边 `TMPDIR` 一致时无影响；终端/脚本/服务（或 systemd `PrivateTmp`）混用时可能
  出现两个主窗口。属低概率稳健性问题，建议锁文件改放 `AppPaths::dataDirectory()`（该目录已按配置隔离）。
- **证据**：无截图（两个窗口事件已被后续正确用例覆盖）；正确行为截图
  `.agents/screenshots/r6/lead/09-single-instance-dialog.png`。

## L-04（通过项，单实例主路径）「已在运行」对话框 + 唤起

- 同一 `TMPDIR` 下第二实例：先请求唤起（`activateRunningInstance()` → `QLocalServer` →
  `raiseMainWindow()` 的 `raise()+requestActivate()`），随后仍弹出「FFChan 已在运行」对话框；
  点「我知道了」后第二进程正常退出、第一实例窗口保留。
- 无窗口管理器（Xvfb 无 WM）时无法观测真实 z 序，但 `xdotool getwindowfocus` 显示激活请求落在主窗口，
  说明 `requestActivate()` 生效。
- **证据**：`.agents/screenshots/r6/lead/09-single-instance-dialog.png`。

## L-05（通过项，拖放路由）任务书要求的拖放路由逐项实测

用自建 XDND 注入器（`.agents/r6-tools/xdnd_drop.c`）做真实 X11 拖放：

| 场景 | 结果 | 证据 |
|---|---|---|
| 音视频页已载入视频，拖入 `zh.srt` | ✅ 字幕模式自动切「软字幕」、出现 1 条轨道、语言自动「中文 (zho)」 | `03-after-drop-srt.png` |
| 再拖入 `中文字幕.srt`（中文文件名） | ✅ 第 2 条轨道，语言仍是中文 (zho) | `05-drop-chinese-name.png`、`06-subtitle-cards-scrolled.png` |
| 再拖入 `en.srt` | ✅ 语言自动识别为「英语 (eng)」 | `07-drop-en-srt.png` |
| 音视频页拖入 `demo.py` | ✅ 切到「代码截图」页并载入，语言 Python、标题 demo.py、中文注释正常渲染 | `18-code-page-repaint.png` |
| 文档页拖入 `doc_sample.md` | ✅ 留在文档页（当前页优先），预览正常 | `19-drop-md-on-doc.png` |
| 文档页拖入 `land_1600x1000.png` | ✅ 按「图片 > 代码 > 文档 > 媒体」切到图片页 | `20-drop-image-on-doc.png` |
| 拖入 `junk.xyz` | ❌ 见 L-01 | `21-drop-unknown.png` |

## L-06（通过项）i18n 热切换（设置页局部）

设置页把语言从简体中文切到 English，无需重启：侧边栏、页标题、主题卡片、透明背景格子、FFmpeg 卡片、
底部状态全部即时变英文。更全面的六页热切换由 `ui-tester` 覆盖。

## L-07（受限项）首次向导 6 步

- 用空配置目录启动向导，第 1 步（欢迎/语言）渲染正常，步骤条 1/6 正确：
  `.agents/screenshots/r6/lead/11-wizard-step1.png`。
- 在无 WM 的 Xvfb 下，向向导窗口发送的鼠标点击未生效（键盘 Tab/Space 可操作下拉），因此未能驱动
  「下一步」完成 6 步全流程；这属测试环境限制（无窗口管理器 + Qt Quick 弹窗焦点），**不记为产品缺陷**。
  向导其余步骤沿用 Round-5 的验证结论，本轮未重复覆盖。

## L-08（P1，已复现）动图截帧警告硬编码中文

- **复现**：`FFCHAN_ANIM_FRAME_BUDGET_MB=1` + 英文配置（`language: en`）启动，
  载入 `anim_4f.gif`（4 帧 480×360），帧预算 1 MB → 只加载 1 帧。
- **实际**：底部警告条显示中文「动图帧数过多，仅加载前 1 帧（共 4 帧，内存上限 1 MB）」，
  同一界面其余文案均为英文；且该警告条右端同样被缩放浮条（118%）压住。
- **期望**：走 i18n，随 locale 显示英文。
- **根因**：`src/services/ImageService.cpp:1729-1734`（`framesTruncated ? QStringLiteral("动图帧数过多，仅加载前 %1 帧…")`）。
- **证据**：`.agents/screenshots/r6/lead/26-anim-warning-en.png`。

## L-09（P2，新发现）任务队列浮层每次入队自动展开并遮挡右侧参数面板；Esc 关不掉

- **复现**：图片页连续导出（每次「加入队列并导出」）→ 浮层自动弹出；浮层宽 420、高最多 520，
  覆盖右侧参数栏从 y≈70 起的整块区域（格式/裁剪按钮/角度滑块都被盖住）。
- **实际**：
  1. 每次入队自动展开（`qml/MainWindow.qml:205-212` `onTaskEnqueued`），连续调参导出会被打断；
  2. **按 Esc 不关闭**（`QueueFlyout.qml:68` 声明了 `CloseOnEscape | CloseOnPressOutside`；
     实测 XTEST Esc 无效，疑似 Popup 未获得键盘焦点）；
  3. 点击浮层外（如预览区）可以关闭（`CloseOnPressOutside` 生效）；
  4. 点击右上角「队列」按钮可 toggle（`MainWindow.qml:610-618`）。
- **期望**：入队后不强制展开（或展开时避让参数面板/半透明不挡点击）；Esc 能关闭。
- **证据**：`.agents/screenshots/r6/lead/27-queue-open.png`（浮层挡住 Target Format/旋转区）、
  `.agents/screenshots/r6/lead/28-queue-after-esc.png`（Esc 后与 27 完全相同）、
  `.agents/screenshots/r6/lead/29-queue-after-outside.png`（点外部后关闭）。
- **影响**：`img-tester` 的自动化在连续导出后被该浮层挡住 20+ 分钟无法点参数面板（真实用户同样会被打断）。
