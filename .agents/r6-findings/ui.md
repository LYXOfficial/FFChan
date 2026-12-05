# Round-6 UI/UX 与 i18n 只读巡检（stream `ui`）

- 仓库：`/media/Coding/FFChan`，commit **`30bd329`**（= `a4a5e09` + Qt 6.8 CI 兼容修复）。
- 只读测试：未修改 `src/` `qml/` `shaders/` `translations/` `tests/` `tools/` `CMakeLists.txt` `Makefile` 及根目录任何文件；未执行 build/ctest/make lint。
- 隔离环境：Xvfb `:114`（主会话 `ui`，1180×730）+ Xvfb `:116`（第二会话 `ui2`，用于 `FFCHAN_ANIM_FRAME_BUDGET_MB=1` 动图预算用例）。全程 `QT_QPA_PLATFORMTHEME=none`，未使用 `:0/:1/:2`。
- 截图根目录：`.agents/screenshots/r6/ui/`（`ui2` 会话在 `.agents/screenshots/r6/ui2/`）。
- 说明：每条结论均为「截图可见」或「代码行号 + 可复现」。行号已用 `grep -n` 在当前 commit 复核。

---

## 0. 结论矩阵（速览）

| ID | 严重度 | 一句话 | 状态 |
|----|--------|--------|------|
| A1 | **P1** | 大图模式左下警告在英文界面仍为中文（C++ 写死） | 新发现（Round-5 遗留，未修） |
| A2 | **P2** | 左下大图警告与右下缩放浮条**视觉重叠**，警告尾部文字被浮条遮住 | 新发现 |
| A3 | P2 | 同一信息两处重复提示（左下 C++ 警告 + 右侧 `pictures.largeMode.notice`），且像素表述不一致 | 新发现 |
| A4 | P2 | 动图截帧警告（帧预算截断）英文界面仍中文 | 新发现 |
| B1 | **P2** | `AppComboBox` 当前值「不推荐」徽标不随语言热切换（列表内徽标却是英文） | 新发现 |
| B2 | P3 | 另 68 处 `i18n.tr` 未绑定 `i18n.locale` 的静态清单（多数当前可刷新，属潜在风险） | 新发现（风险清单） |
| C1 | **P2** | `ImageService` 载入错误（解码失败/格式不符/尺寸超限）英文界面仍中文 | 新发现 |
| C2 | P3 | 大图模式警告文案数字单位混乱（「15000 万像素」「40000 万像素」） | 新发现 |
| C3 | **P2** | `ImageService` 导出临时文件创建失败（队列详情）英文界面仍中文 | 新发现 |
| C4 | **P2** | `DocumentService` PDF 无文本层错误英文界面仍中文 | 新发现 |
| C5 | **P2** | `DocumentService` OFD 加密错误英文界面仍中文，且同一条错误重复两次（原文 + `[Native]` 前缀） | 新发现 |
| C6 | P3 | 队列冲突态实测已英文化（`File Exists`）；`已中断/已跳过/输出路径与输入文件相同…` 等 `TaskQueueManager` 中文串仍为代码核实风险 | 冲突路径通过，其余未触发 |
| C7 | — | CodeShot 打开二进制/超大文件错误**已 i18n 化**（英文正确） | 通过 |
| D10 | P3 | 输出路径框载入后滚动到末尾，开头被裁掉看不见（长路径） | 观察项 |
| D11 | P3 | 「当前格式由内置编码器导出」提示英文过长被**中间省略**成 `by the···in encoder` | 新发现 |
| D12 | P3 | 960 窄窗下字幕轨道「语言」下拉截断为 `Chinese (z…` | 新发现 |
| D13 | — | 深色主题各页对比度/图标可见性正常（A2 重叠在深色同样复现） | 通过（佐证 A2） |
| D14 | P3 | 960×620 图片页底部元数据栏溢出：文件名消失、`Replace` 按钮被裁掉 | 新发现 |
| D15 | — | 960 窄窗编码器长列表下拉**自动向上展开**且左右夹在窗口内 | 通过 |
| D16 | — | 语言/主题重启保持正常 | 通过（附测试夹具陷阱说明） |

---

## A. 大图模式三连问题

### A1（P1）大图模式左下警告在英文界面仍为中文

- 代码：`src/services/ImageService.cpp:1632-1634`
  ```cpp
  m_loadWarning =
      QStringLiteral("超大图片（%1×%2，%3 万像素）：已关闭编辑，仅支持格式转换与输出尺寸调整")
  ```
  该串在 `activateLargeMode()` 里生成后写入 `m_loadWarning`（`ImageService.cpp:96` 附近的 `FFCHAN_ANIM_FRAME_BUDGET_MB` 是另一支），QML 直接展示 `imageService.loadWarning`（`qml/pages/PicturesPage.qml:1764`），**没有任何 i18n 包装**。
- 复现：
  1. 中文界面载入 `assets/huge_15000x10000.png`（150 MP，落在 144–400 MP 的「仅转换」区间）→ 截图 `A1-large-zh.png`；
  2. 设置页把语言切到 English（不重启）→ 回图片页 → 截图 `A1-large-zhWarn-in-enUI.png`；
  3. 英文界面下再 `Replace` 重新载入同一张图 → 截图 `A1-large-en-warning.png`。
- 实际：三步里左下橙色警告条恒为中文 `超大图片（15000×10000，15000 万像素）：已关闭编辑，仅支持格式转换与输出尺…`；同一屏右侧通知却已是英文 `Large image (over 144 MP): …`（见 A3 截图）。说明该串在 load 时生成、既非 i18n 也不随 locale 重算，重新载入也只会得到同一段中文。
- 期望：英文界面显示英文（走 `i18n.tr("pictures.largeMode.warning")` 之类键；或把结构参数（宽高/万像素）留在 C++、文案交给 QML）。
- 截图：`.agents/screenshots/r6/ui/A1-large-zh.png`、`A1-large-zhWarn-in-enUI.png`、`A1-large-en-warning.png`。
- 已知未修：对照 `.agents/archive/round4/FIX_ROUND4.md` / `.agents/archive/round5/FEATURES_ROUND5.md`，Round-5 只把 QML 右栏通知做了 i18n，C++ 侧 `m_loadWarning` 未动 → 属遗留未修。

### A2（P2）左下警告条与右下缩放浮条视觉重叠（文字被遮）

- 代码（同一父容器内两条 `Rectangle`，垂直位置几乎相同）：
  - 缩放浮条：`qml/pages/PicturesPage.qml:1643-1651`，`z: 30`、`anchors.bottomMargin: … : 60`、`height: 36`、右对齐、`rightMargin: 12`；
  - 载入警告条：`qml/pages/PicturesPage.qml:1742-1757`，`z: 6`、`anchors.leftMargin/rightMargin: 18`、`anchors.bottomMargin: … : 62`（`1749`）。
  - 两者底边只差 2 px（62 vs 60+36=96 顶边），且警告条**满宽**、浮条 `z` 更高，必然叠在警告条右端之上。
- 像素实测（1180×730，`A1-large-zh.png`）：警告条橙色区域 `x=221..792, y=621..648`；缩放浮条 `x≈653..800, y≈614..650` → **重叠区约 139 px 宽 × 27 px 高**，被浮条覆盖后警告条可见橙色只剩 `x=225..641`。
- 实际：警告文字被硬切成 `…仅支持格式转换与输出尺`，后半句「寸调整）」完全被浮条遮住（`A1-large-overlap-zh-crop.png` 可见中文字被浮条边缘截断）。
- 960×620 更严重（`A1-large-narrow-overlap.png` / `A1-narrow-crop.png`）：警告换行成两行，第一行尾「已关闭编辑，仅支」被浮条吞掉，第二行开头变成「持格式转换与输出尺寸调整」，读起来是断句错乱。
- 期望：警告条为浮条预留右/下安全区（例如 `anchors.rightMargin: 18 + zoomPill.width + 12`），或把浮条移到警告条下方/上方不重叠处。深色主题同样复现（`D13-dark-pictures2.png`）。
- 截图：`A1-large-overlap-zh-crop.png`、`A1-large-narrow-overlap.png`、`A1-narrow-crop.png`、`D13-dark-pictures2.png`。

### A3（P2）同一信息重复提示 + 数字表述不一致

- C++ 警告（左下，`ImageService.cpp:1632`）：「超大图片（15000×10000，**15000 万像素**）：已关闭编辑，仅支持格式转换与输出尺寸调整」
- QML 通知（右侧，`qml/pages/PicturesPage.qml:1832-1858`，文案 `1851` = `i18n.tr("pictures.largeMode.notice")`）：「超大图片（超过 **1.44 亿像素**）：支持 ±90°/180° 旋转、翻转、格式转换与输出尺寸调整；裁剪、自由角度、抠图、滤镜与调色已关闭，导出由 FFmpeg 加速。」
- 实际：同一屏两处黄色提示条讲同一件事（`A1-large-en-warning.png` 左中文/右英文并排可见），且**单位与阈值表述不同**（「15000 万像素」= 源尺寸；「超过 1.44 亿像素」= 阈值），英文界面下左中文右英文并置更显突兀。
- 期望：二选一（建议保留右侧结构化通知，左下条只在「动图截断/回退解码」这类增量事件时出现），并统一像素/万像素口径。
- 截图：`A1-large-en-warning.png`、`A1-large-zh.png`、`C8-image-toolarge-en.png`（同类单位问题，见 C2）。

### A4（P2）动图帧预算截断警告英文界面仍中文

- 代码：`src/services/ImageService.cpp:1717-1721`
  ```cpp
  const QString warning = framesTruncated ? QStringLiteral("动图帧数过多，仅加载前 %1 帧（共 %2 帧，内存上限 %3 MB）")
  ```
  环境变量名以代码为准：`FFCHAN_ANIM_FRAME_BUDGET_MB`（`ImageService.cpp:96`，单位 MB，>0 生效）。
- 复现（独立会话 `ui2`，Xvfb `:116`，`FFCHAN_ANIM_FRAME_BUDGET_MB=1` 启动）：
  1. 设置页切 English；
  2. 图片页载入 `assets/anim_4f.gif`（480×360×4 帧 ≈ 2.7 MB ARGB，1 MB 预算只够 1 帧）。
- 实际：英文界面出现中文警告 `动图帧数过多，仅加载前 1 帧（共 4 帧，内存上限 1 MB）`；同屏其余文案（`GIF Color & Palette`、`Frame 1/1` 等）均为英文。
- 期望：i18n 化（同 A1）。
- 截图：`.agents/screenshots/r6/ui2/A2-anim-trunc-en.png`。
- 补充：同文件 `ImageService.cpp:1397/1413`「动图单帧过大（%1×%2），超过 %3 MB 的内存预算」也是硬编码中文，同一类问题（未单独触发取证）。

---

## B. i18n 热切换

### B 总览：六页 zh → en 热切换矩阵

- 方法：中文界面逐页截图（`B1-zh-{overview,media,pictures,codeshot,documents,settings}.png`），设置页切 English（不重启）后逐页截图（`B2-en-*.png`），逐图比对文案语言。
- 结果：**除下列已知项外，六页全部即时刷新为英文**（页签、按钮、提示、卡片标题、右栏参数名、下拉当前值、状态栏「FFmpeg command preview will appear here」均正常）：

| 页面 | 热切换结果 |
|------|-----------|
| 概览 Overview | 全英文 ✅ |
| 音视频 Media | 除编码器字段内「不推荐」徽标（B1）外全英文 ✅ |
| 图片 Pictures | 除 C++ 大图警告（A1）外全英文 ✅（右栏 `pictures.largeMode.notice` 正常切换） |
| 代码截图 CodeShot | 全英文 ✅（含「边框样式」模型 `Plain`、`Reset Sample`、预览尺寸） |
| 办公文档 Documents | 全英文 ✅（含 `More Formats (+2)`、目标格式 chips） |
| 设置 Settings | 全英文 ✅（含 `System/Light/Dark`、`English (en)`、`FFmpeg Ready`、引擎列表） |

### B1（P2）`AppComboBox` 当前值「不推荐」徽标不随语言切换

- 代码：`qml/components/AppComboBox.qml:82`（当前值徽标）与 `:172`（弹出列表项徽标）
  ```qml
  text: i18n.tr("common.notRecommended")
  ```
  两处**都没有** `(i18n.locale, …)` 依赖，绑定只求值一次。
- 复现：
  1. 中文界面 → 音视频页 → 容器 MP4 + 视频编码器选 `MPEG-2`（`04-encoder-dropdown-zh.png`，列表里 MPEG-2/MPEG-1 带「不推荐」）→ 截图 `B5-badge-zh.png`；
  2. 设置页切 English（不重启）→ 回音视频页 → 截图 `B5-badge-en.png`。
- 实际：整页英文（`Video Codec`/`Subtitles`/`Target Format`…），编码器字段值 `MPEG-2` 右侧徽标**仍是中文「不推荐」**。两段裁剪图 `B5-badge-zh-crop.png` 与 `B5-badge-en-crop.png` **sha256 完全相同**（`d48e36b5…`），可直接证明像素级未刷新。
- 同屏反证（`D15-narrow-codec-dropdown-open.png`，960×620，英文）：展开的编码器列表里每个「uncommon」项显示英文 `Not recommended`，而同一控件当前值徽标仍是中文「不推荐」——**同一控件内中英并置**；容器下拉（`B5-container-dd-en.png`）列表徽标英文 `Niche` 正常。
- 期望：两处改成 `text: (i18n.locale, i18n.tr("common.notRecommended"))`（与文件内其他 6 处已正确写法一致）。
- 截图：`B5-badge-zh.png`、`B5-badge-en.png`、`B5-badge-zh-crop.png`、`B5-badge-en-crop.png`、`D15-narrow-codec-dropdown-open.png`、`B5-container-dd-en.png`。

### B2（P3）未绑定 `i18n.locale` 的 `i18n.tr` 静态清单（风险面）

统计（当前 commit，`qml/**/*.qml`）：`i18n.tr(` 调用共 1080 行，其中 **70 行未出现 `i18n.locale`**：

| 文件 | 行数 | 说明 |
|------|------|------|
| `qml/pages/ConvertPage.qml` | 58 | 字幕语言名（705-719）、复古规格串（1798-1810）、预设名（2035-2055）、编码器标签（2075-2094）、容器/编码器列表徽标（4182/4189/4286/4293）、`convert.subtitleAddFile`（4571）、模型构建 `231` |
| `qml/pages/CodeShotPage.qml` | 6 | 画布告警映射（54-57）、回落字体标签（1152-1153） |
| `qml/components/AppComboBox.qml` | 2 | **已实测失效**（B1） |
| `qml/pages/PicturesPage.qml` | 1 | 缩放算法模型构建（130） |
| `qml/pages/SettingsPage.qml` | 1 | 同上（32） |
| `qml/Wizard.qml` | 1 | 模式标签（626） |
| `qml/components/LinuxFFmpegWizardDialog.qml` | 1 | 模式标签（797） |

- 实测可刷新（暂不构成缺陷）：字幕轨道语言当前值（英文下显示 `Chinese (zho)`）、`Add file` 按钮（英文）、缩放算法当前值（`Lanczos · Sharp`）、边框样式（`Plain`）、复古规格串（`MPEG-2 Main@High: … 48 kHz audio.`）——这些值在语言切换后均变成英文，原因是它们所在模型/委托在切页或参数变化时被重建，或外层绑定含其它依赖。
- 风险：这些行一旦落在「常驻不被重建」的控件上就会复现 B1 类缺陷（`AppComboBox.qml:82` 就是活样本）。建议统一补 `(i18n.locale, …)`。
- 截图：`B1-zh-*`、`B2-en-*`、`D12-track-visible.png`（语言当前值 `Chinese (zho)` 显示正常）。

### B3 反向 en → zh

- 同一会话内 en → zh 反向切换后，六页与新开控件均回到中文（`06-zh-confirmed.png`、`B1-zh-media2.png`）；`不推荐` 徽标本来就恒中文，反向切换无变化（与 B1 一致：该绑定从不重算）。
- 结论：反向切换正常，未见「英文残留」；残留只在「中文 → 英文」方向暴露（因为唯一失效项本身就是中文串）。

---

## C. C++ 服务层硬编码中文

> 统一环境：英文界面（不重启切换），逐条触发。全部截图均来自 `.agents/screenshots/r6/ui/`。

### C1（P2）`ImageService` 载入类错误在英文界面仍中文

| 触发 | 实际文案（英文界面） | 代码位置 | 截图 |
|------|--------------------|----------|------|
| 载入非图片内容的 `corrupt.png`（20 字节文本） | 「无法解码该图片文件」 | `src/services/ImageService.cpp:1475`（另 1653/1712 同串兜底） | `C8-image-error-en.png` |
| 载入 `clip_a.mp4`（扩展名不在图片白名单） | 「仅支持图片格式，无法导入音视频或文档」 | `src/services/ImageService.cpp:1672` | `C8-wrongtype-en.png` |
| 载入 `absurd_21000x19500.png`（409.5 MP > 400 MP 硬上限） | 「图片尺寸过大（21000×19500），超过 **40000 万像素** 的处理上限」 | `src/services/ImageService.cpp:1689-1692`（`absoluteBudget/10000`） | `C8-image-toolarge-en.png` |
| 载入不存在的路径 `/tmp/nothere.png` | **未确认** — Qt 非原生文件对话框拒绝接受不存在的路径（`gui_pick_file` 返回 `dialog did not accept`），该分支（`ImageService.cpp:1671`「图片文件不存在」）只能由拖入/程序调用触发 | `ImageService.cpp:1671` | — |

- 期望：英文界面显示英文错误（或 C++ 返回 errorKey + 参数，由 QML i18n）。
- 观察：错误条本身排版正常（红色 12 px，居中于空态），只是语言不对。

### C2（P3）大图/超限文案的数字单位可读性问题

- 「15000 万像素」（`ImageService.cpp:1633`，`W*H/10000`）与「超过 40000 万像素的处理上限」（`ImageService.cpp:1692`，`maxSourcePixels()/10000`）都用「万像素」，40000 万 = 4 亿，普通用户无法直观理解；而 QML 侧同一概念写成「144 MP / 1.44 亿像素」（`translations` 的 `pictures.largeMode.notice`）。
- 期望：统一成 `1.5 亿像素` / `4 亿像素` 之类的口语表述，或标注 MP。
- 截图：`C8-image-toolarge-en.png`、`A1-large-en-warning.png`。

### C3（P2）图片导出失败（队列详情）英文界面仍中文

- 复现：图片页载入 `land_1600x1000.png` → 输出路径改为 `/proc/x.png` → `Enqueue & Export`。
- 实际：队列行 `land_…x1000.png → PNG` 状态 `Failed`（英文），点 `Details` 展开的错误正文为中文「无法在目标目录创建临时文件：/proc」。
- 代码：`src/services/ImageService.cpp:2947`
  ```cpp
  *errorMessage = QStringLiteral("无法在目标目录创建临时文件：%1").arg(...)
  ```
- 截图：`C8-export-fail-en.png`（队列浮层）、`C8-export-details-en.png`（详情展开）。

### C4（P2）文档转换失败（PDF 无文本层）英文界面仍中文

- 复现：文档页载入 `scanned.pdf` → 目标格式 `TXT` → `Enqueue & Convert` → 队列 `Failed` → `Details`。
- 实际：错误正文中文「该 PDF 没有文本层（扫描件或纯图片），Word/WPS 也提取不到文字。可先把目标格式改为图片（PNG/JPG）导出页面，再用 OCR 工具识别；或使用带 OCR 的 PDF 软件处理后重试」。
- 代码：`src/services/DocumentService.cpp:5512`（同串在 5512 起的长行内）。
- 截图：`C8-doc-fail-queue-en.png`、`C8-doc-fail-details-en.png`、`C8-doc-fail-details-crop.png`。

### C5（P2）OFD 加密错误英文界面仍中文 + 同一条消息重复两次

- 复现：文档页载入 `encrypted.ofd` → 目标格式 `TXT` → `Enqueue & Convert` → `Details`。
- 实际：先出现「该 OFD 已加密（口令/证书保护），无法读取内容；请先用 OFD 阅读器打开并另存为未加密文件」，紧接着**同样一句**再出现一次，带引擎前缀「[Native] 该 OFD 已加密…」。
- 代码：`src/services/DocumentService.cpp:4453`（文案），重复来自错误文本 + `[Native]` 引擎标记拼接（与 AGENTS.md「外部引擎错误归一化」相关，建议去重）。
- 截图：`C8-ofd-details-en.png`、`C8-ofd-details-crop.png`。

### C6（P3，冲突路径实测通过）`TaskQueueManager` 状态串硬编码中文（部分路径未触发）

- 实测（英文界面，深色）：重复导出同一图片到已存在的 `land_1600x1000.png → ICO`，队列行显示 **英文** 冲突态 `File Exists` + `Replace / Rename / Reselect / Continue`（截图 `C6-conflict-en.png` / `C6-conflict-crop.png`）→ 说明冲突行文案走的是 QML `conflictReason` 映射，未泄露 C++ 中文 `目标文件已存在`。
- 代码核实（`src/core/TaskQueueManager.cpp`）：`182/277`「已中断」、`502-503/606-607`「队列中已有使用同一输出路径的任务」「目标文件已存在」、`538`「已跳过」、`792`「输出路径与输入文件相同，已拒绝执行」、`887/896`「已暂停」、`941/964/1241`「已取消」、`1055`「图片服务不可用」、`1085`「文档服务不可用」。
- 未触发：①「已中断」只能在**开启历史记录 → 入队 → 杀进程 → 重启**的历史恢复路径出现；② 媒体任务 FFmpeg 失败行内错误（本轮把音视频任务输出改到 `/proc/y.mp4` 时，`Enqueue & Run` 后队列未新增行——按钮点击未生效或被 `Copy Command` 覆层吃掉，属**未确认**，不再追究）。两条路径都直接展示 `task.message`，仍建议改成枚举 + QML 映射。

### C7（通过）CodeShot 打开二进制/超大文件已正确 i18n

- 复现：代码截图页 → `Open Code File` → `$GUI_DIR/work/big.bin`（600 000 字节随机数据）。
- 实际：英文界面显示英文「Could not open file: File is larger than 512 KB」，其余 UI 正常。说明 `readCodeFile()` 的 `errorKey` + QML 映射链路有效（`CodeShotService.cpp` 中该路径无硬编码中文）。
- 代码：`qml/pages/CodeShotPage.qml:54-57` 的告警映射同理（本次未单独触发画布告警，但映射函数本身在英文下工作）。
- 截图：`C8-codeshot-binary-en.png`。

### C 其他观察

- 状态栏/提示条：左下状态「FFmpeg command preview will appear here」、右下 `Copy Command`、底部 `FFmpeg Ready` 均随语言切换 ✅。
- 对话框：清空图片确认框（`Clear the current file?` / `Clear`）热切换后为英文 ✅（`C8-cleared-en.png`）。
- 队列浮层标题、`Clear Finished`、`Retry`、`Details` 均英文 ✅；仅**任务错误正文**（C1/C3/C4/C5）为中文。

---

## D. 细节检查

### D10（P3）输出路径框初载滚动位置：滚到末尾、开头不可见

- 复现：文档页载入 `scanned.pdf`（路径 `/media/Coding/.ffchan-tmp/r6/ui/work/assets/scanned_out`）→ 查看右下「Output Path」框。
- 实际：框内显示 `n-tmp/r6/ui/work/assets/scanned_out`（**开头 `/media/Coding/.ffchan-tmp…` 被裁掉**），光标在末尾；960×620 下同样（`D14-narrow-documents.png`）。图片页/音视频页同现象（`C8-image-error-en.png` 右下、`D12-media-loaded.png` 的 `an-tmp/r6/ui/work/assets/clip_a_out`）。
- 期望：可接受（TextBox 光标在末尾的自然行为），但对「确认输出目录」不友好；建议初载时靠左对齐（`cursorPosition: 0`）或在框上方显示完整路径 tooltip。
- 截图：`C8-doc-outbox3.png`、`D14-narrow-documents.png`、`D12-media-loaded.png`。

### D11（P3）编码器提示「中间省略」把单词切坏

- 代码：`qml/pages/PicturesPage.qml:3161`（文案 `pictures.commandPlaceholder`）+ `3165` `elide: Text.ElideMiddle`。
- 实际（1180×730，英文，PNG 格式）：显示 `This format is written by the···in encoder; no FFmpeg command` —— `built-in` 被中间省略切成 `···in`（`D11-hint-png-en.png`，裁剪 `D11-hint-png-en-crop.png`）。中文：`当前格式由内置编码器导出，没有 FFmpeg 命令`（较短，1180 下完整显示）。
- 960×620 下更差：整行右端被窗口边缘硬裁（`D14-narrow-pictures.png` 底部 `…no FFmpeg command` 贴着右边缘）。
- 换格式：HDR 等走 FFmpeg 的格式显示真实命令（`/usr/bin/ffmpeg…00x1000_out.hdr`，同样中间省略，`D11-hint-tiff-en-crop.png`）。
- 期望：`ElideMiddle` 改为 `ElideRight` 或 `WordWrap`（提示短句，右省略更自然），或英文文案缩短。

### D12（P3）字幕轨道「语言」下拉在 960 窄窗截断

- 复现：音视频页载入 `clip_a.mp4` → 字幕模式 `Soft subtitle` → `Add file` 选 `zh.srt` → 轨道卡片出现 → 窗口 960×620 → 打开轨道「语言」下拉。
- 实际：字段显示 `Chinese (z…`（被截断，`D12-track-visible.png` 裁剪 `D12-track-visible-crop.png`）；展开列表本身完整（`Chinese (zho)`/`English (eng)`/… 直到 `Russian (rus)`），列表**向上展开**且左边被夹在窗口内，但弹层最后一行 `Russian (rus)` 被列表底边切一半（可滚动）。
- 期望：语言名在窄窗用更短形式（`Chinese` / `zh`）或加宽该列/允许换行。
- 截图：`D12-track-visible.png`、`D12-lang-dropdown-narrow.png`、`D12-lang-crop.png`。

### D13（通过）浅色/深色主题检查

- 深色下已核对：设置页卡片/色板/引擎绿点（`D13-dark-settings2.png`）、图片页底部条 + 右下浮条 + 右栏通知（`D13-dark-pictures2.png`）、文档页（`D13-dark-documents2.png`）、队列浮层（`D13-dark-queue-media.png` 为浅色主题旧图，深色下行样式随主题正常）。
- 结论：对比度、图标可见性、遮挡均正常；唯一问题是 A2 的重叠在深色下同样出现（`D13-dark-pictures2.png` 左下警告尾部同样被浮条遮住）。
- 截图：`D13-dark-settings2.png`、`D13-dark-pictures2.png`、`D13-dark-documents2.png`。

### D14（P3）960×620 窄窗自适应

逐页结果（截图 `D14-narrow-*.png`）：

| 页面 | 结果 |
|------|------|
| Overview | 正常，快捷入口自动换行 ✅（`D14-narrow-overview.png`） |
| Media | 右栏可滚动（滚轮生效），顶栏页签自动折行；`Target Video Bitrate` 等字段需滚动才可见（非缺陷） ✅（`D14-narrow-media.png`、`D14-media-scrolled.png`） |
| Pictures | **底部元数据条溢出**：文件名标签被挤没、`Replace`（更换）按钮被裁到卡片外不可见，只剩 `Add`/`Clear`（`D14-narrow-pictures.png`，裁剪 `D14-narrow-pics-bar.png`）；右栏「内置编码器」提示右端被窗口裁掉（D11） |
| CodeShot | 顶栏副标题 `Turn any snippet into a polishe…` 右省略、`Reset Sample` 退化为图标（可接受）；编辑器长行被裁（编辑器可横向滚动）；右栏需滚动 ✅（`D14-narrow-codeshot.png`） |
| Documents | 正常；`Output Path` 开头被裁（D10） ✅（`D14-narrow-documents.png`） |
| Settings | 正常，整页可滚动（`D14-narrow-settings-scrolled.png`） ✅ |

- 截图：`D14-narrow-overview.png`、`D14-narrow-media.png`、`D14-narrow-pictures.png`、`D14-narrow-codeshot.png`、`D14-narrow-documents.png`、`D14-narrow-settings.png`、`D14-narrow-settings-scrolled.png`、`D14-narrow-pics-bar.png`。

### D15（通过）`AppComboBox` 弹出边界

- 1180×730：编码器/容器长列表从字段下方展开，列表高约 315 px，窗口内不溢出（`04-encoder-dropdown-zh.png`、`B5-container-dd-en.png`）。
- 960×620：编码器列表**自动向上展开**（弹层 `y≈30..320`，字段在 `y=344`），左右夹在窗口内、未被裁到窗口外；唯一瑕疵是弹层顶部首行（`AV1 · librav1e`）被切掉半行（滚动列表边缘），以及 A2 中已述的「字段内徽标语言不一致」。
- 截图：`D15-narrow-codec-dropdown-open.png`（同时是 B1 的最佳证据）。

### D16（通过）语言/主题重启保持

- 步骤：设置页切 English + Dark → 关闭主窗口（`xdotool windowclose`，触发正常退出，`Settings` 落盘：`ffchan_config.yaml` 出现 `language: en` / `theme.mode: dark`）→ 用同一 `FFCHAN_CONFIG_DIR` 重新启动 → 截图。
- 实际：重启后 UI 为**英文 + 深色**（`D16-restart-dark-en2.png`、`D16-after-attach.png`），配置项生效。
- ⚠️ **测试夹具陷阱（非应用缺陷）**：`.agents/r6-tools/gui_lib.sh` 的 `gui_start` 在每次启动时执行
  `[[ -f "$R6_ROOT/ffchan_config.yaml" ]] && cp -f "$R6_ROOT/ffchan_config.yaml" "$GUI_DIR/work/"`
  ，而仓库根目录**存在**一个被 `.gitignore` 忽略的 `ffchan_config.yaml`（143 字节，`language: zh_CN` / `mode: auto`）。因此用 `gui_start` 重启会**用根目录默认配置覆盖会话配置**，看起来像「语言/主题没保持」。我第一次重启就踩到这一点（`D16-restart-persist.png` 回到中文浅色），改用「kill → 写入目标配置 → 直接 exec 二进制」后验证为正常。建议后续 stream 复测持久化时同样绕开该覆盖，或把根目录 yaml 临时移出（本任务禁止改根目录文件，故未动）。
- 截图：`D16-restart-persist.png`（陷阱现象，中文浅色）、`D16-restart-dark-en2.png`（真实结果，英文深色）、`D16-after-attach.png`。

---

## E. 通过项汇总（可直接作为回归基线）

1. 六页语言热切换（zh↔en）整体生效：页签、按钮、提示、卡片、下拉当前值、状态栏、确认对话框、队列浮层外壳、CodeShot/文档/设置页长文案全部即时刷新。
2. 队列行状态与操作按钮（`Failed`/`Completed`/`Retry`/`Details`/`Clear Finished`）英文正确；仅 C++ 错误正文（C1/C3/C4/C5）为中文。
3. CodeShot 打开二进制/超大文件错误已 i18n（C7）。
4. 深色主题各页对比度/图标可见性正常（D13）。
5. 窄窗下右栏（媒体/代码截图/设置）可滚动，无「内容不可达」问题（D14）。
6. 下拉长列表在窄窗自动向上展开、水平夹在窗口内（D15）。
7. 语言/主题持久化有效（D16，需绕开测试夹具的配置覆盖）。
8. 图片页「Large image」右侧通知热切换正常（A1 对比项），大图模式下裁剪/抠图/滤镜/色彩页签正确禁用（`A1-large-en-warning.png` 中四个页签为禁用态）。

---

## F. 用例覆盖与未测说明

| 用例 | 状态 |
|------|------|
| A1 大图模式中文/英文/重新载入三张证据 | ✅ 3 张截图 |
| A2 重叠（1180 + 960 + 深色） | ✅ 像素实测 + 截图 |
| A3 重复提示/单位不一致 | ✅ |
| A4 动图帧预算（`FFCHAN_ANIM_FRAME_BUDGET_MB=1`，`ui2`） | ✅ |
| B 六页 zh→en 矩阵 | ✅ 12 张截图 |
| B 点名 4 处（`AppComboBox.qml:82,172`、`ConvertPage.qml:4189,4293`） | ✅ 82 实测失效；172/4189/4293 属弹出列表，打开时按当前语言重建（英文下为 `Not recommended`/`Niche`），未观察到残留；剩余 68 处给出静态清单 |
| B en→zh 反向 | ✅ |
| C 图片错误 3 类 + 导出失败 | ✅（「文件不存在」分支**未确认**，见 C1 表） |
| C 文档错误（扫描 PDF / 加密 OFD） | ✅ |
| C CodeShot 二进制错误 | ✅ |
| C 队列状态/详情 | ✅ 冲突态英文（`C6-conflict-en.png`）；「已中断」历史恢复与媒体任务失败行内错误**未触发/未确认**（见 C6） |
| D10–D16 | ✅ 除 D13 仅抽样三页（Overview/Media 深色未单独出图） |
| 主题深色下 Overview/Media 独立截图 | 未出图（深色下已覆盖 Settings/Pictures/Documents/Queue/CodeShot 预览） |
| CodeShot 画布告警（`autoCanvasExpanded` 等）触发取证 | 未触发（需构造 >5120 px 画布输入；属 `CodeShotPage.qml:54-57` 映射表在英文下可用的静态判断） |
| `qml/Wizard.qml` / `LinuxFFmpegWizardDialog.qml` 的模式标签热切换 | 未测（首次向导不出现；向导/下载对话框未在会话中打开） |

> 收尾：`gui_stop` 已执行（`:114`、`:116` 均已关闭）。`git status` 中出现的 7 个 `M` 文件（`AGENTS.md`、`.github/workflows/ci.yml`、`nightly.yml`、`BUILDING.md`、`BUILDING.en.md`、`.agents/archive/reports/BUILD_PACKAGING_NOTES.md`、`tests/unit/tst_codeshot.cpp`，mtime 03:28–03:32）**不是本 stream 的改动**（本 stream 仅写 `.agents/r6-findings/ui.md`、`.agents/screenshots/r6/ui/`、`/media/Coding/.ffchan-tmp/r6/ui/`，前两者被 `.gitignore` 忽略）；未执行任何 build/ctest/make lint。
