# Round-6 只读巡检 · doc 流（文档 / CodeShot / 单实例 / 同步调用卡顿）

- 测试员：doc-tester（stream `doc`，独立 Xvfb `:113`，无窗口管理器）
- 仓库：`/media/Coding/FFChan` @ `30bd329`（= `a4a5e09` + Qt 6.8 CI 兼容修复）
  - 说明：A/B 阶段（02:26–02:54）运行于 `a4a5e09` 时构建的 `build/src/FFChan`；C/D/E/F 阶段（02:56 起）运行于 02:50 重建的 `30bd329` 二进制。该提交只影响 Qt 6.8 CI（`QImage::flipped`），Qt 6.12 下行为不变；未观察到阶段间行为差异。
- 测试方式：`gui_lib.sh` + `xdotool` + ImageMagick 像素轮询；全部隔离在 Xvfb `:113`，未接触用户桌面。
- 截图根目录：`.agents/screenshots/r6/doc/`（下文路径均相对此目录；C/D/E/F 阶段截图已从 `doc2/` 归并到 `doc/`）。

## 0. 结论矩阵（通过 / 未通过 / 未测）

| 用例组 | 覆盖 | 结果 |
|---|---|---|
| A. 原生 OFD | A1 四目标 + A2 加密 + A3 字形 + A4 计时 | A1/A2/A4 通过；A3 素材与测试计划期望不符（详见 DOC-02），产品 GlyphOnly 分支实际可用 |
| B. 扫描件/加密 PDF 拦截 | B5 扫描件 + B6 加密 + B7 文本层对照 | 3/3 通过（均为 <0.25s 快速明确提示/成功） |
| C. cleanEngineOutput 日志 | C8 假 soffice 输出 CLIXML | **未通过**：任务详情展示原始 `<Objs …>` XML（DOC-04） |
| D. CodeShot fallbackFontFamily | Auto / None / 指定拉丁 / 导出对比 / nowrap / 分页 | 全部执行通过；「指定拉丁字体→方框」的预期不成立（DOC-08），其余通过 |
| E. 单实例 | E14 同配置 + E15 异配置 + E16 stale 锁 | 通过（同 TMPDIR 时同配置正确拦截并弹窗）；发现 TMPDIR 不同即绕过锁（DOC-05） |
| F. 同步调用卡顿 | F17 大媒体 + 文档预览 | 媒体 56MB 1080p：UI 恢复/预览 ≤0.3s（可接受）；文档预览定性 <0.5s，精确像素计时受限未取到独立数值 |

## 1. 发现条目

| ID | 严重度 | 标题 | 文件:行号（grep 核实） | 截图 | 新发现/已知未修 |
|---|---|---|---|---|---|
| DOC-01 | P3 | 外部引擎失败详情重复显示（同一错误出现两遍，第二遍带 `[Native]`/`[LibreOffice]` 前缀） | `src/core/TaskQueueManager.cpp:1246-1252` + `src/services/DocumentService.cpp:5581` / `5685` | `11b-encrypted-ofd-detail.png`、`15b-true-glyph-detail.png`、`21b-ofd-pdf-fail-detail.png`、`C8-engine-log-RAW-XML.png` | 新发现 |
| DOC-02 | P3（素材/计划问题，非产品缺陷） | `glyph_only.ofd` 素材不是真正的纯字形包：`TextCode` 为 `&#x45;`（= U+0045 'E'），预览/转换均成功输出「E」，未按计划报错 | 素材：`.agents/r6-tools/make_assets.py:331-336`；实现判据：`src/services/DocumentService.cpp:1352-1353`（仅「有 TextObject 且无 TextCode」判 GlyphOnly） | `13-glyph-ofd-result.png`（实际成功）、`15b-true-glyph-detail.png`（自造真实纯字形包的正确报错） | 新发现；重新造包后 GlyphOnly 错误路径验证通过 |
| DOC-03 | P3 | OFD 目标格式仍展示 `PDF`（及隐藏项），但原生 OFD 分支必然拒绝 PDF，点击转换 100% 失败 | `src/services/DocumentService.cpp:3545-3549`（目标列表含 pdf）、`:4437-4451`（OFD 原生分支对 pdf 直接报「暂不支持」） | `20-ofd-pdf-target.png`、`21b-ofd-pdf-fail-detail.png` | 新发现（UX 建议：隐藏/禁用，或提示改用 WPS） |
| DOC-04 | P3（矩阵 C8 未通过） | `cleanEngineOutput()` 只覆盖 Windows Office COM 与 ImageService；Pandoc/LibreOffice 的 stderr 未清洗，任务详情原样显示 CLIXML/长 stderr | 唯一调用点：`src/services/DocumentService.cpp:4941`（Office COM）；Pandoc 未清洗：`:4729-4730`；LibreOffice 未清洗：`:4791-4792` | `C8-engine-log-RAW-XML.png`（+zoom）、`36-engine-log-detail.png`（真实 LO stderr 噪声/临时路径泄漏） | 新发现；与 AGENTS.md 中「外部引擎错误归一化」的测试计划期望不符（文档仅承诺 COM） |
| DOC-05 | P2（边界环境） | 单实例锁放在 `QDir::temp()` 下，**TMPDIR 不同的两个启动进程会同时起完整主窗口**（同 `FFCHAN_CONFIG_DIR` 也不拦），无「FFChan 已在运行」对话框 | `src/main.cpp:52-53`（锁路径 `QDir::temp()/ffchan_instance_<hash>.lock`）、`:49-62` | `E14b-tmpdir-bypass-two-windows.png`（两个 1180×730 主窗口并存） | 新发现；正常同 TMPDIR 时单实例工作正常（见 E14） |
| DOC-06 | P3（观察，未确认） | PDF 输入的默认目标格式是 `XPS`（`compatibleTargets` 首项），输出扩展名自动变 `.xps`；默认路径耗时未测 | `src/services/DocumentService.cpp:3569` | `24-encrypted-pdf-loaded.png`（加载后扩展名 `.xps`） | 新发现/未确认（可能是刻意把 pdf→xps 放首位，但用户默认目标直觉上不是 XPS） |
| DOC-07 | P3（观察，规范未明确） | 分页导出第 2 页起行号从 1 重新计数（而非延续源码行号）；页宽/标题栏行为符合文档 | `qml/pages/CodeShotPage.qml`（分页 UI）、`src/services/CodeShotService.cpp`（PagePlan，见构建日志）；导出证据：`D13b-page2-top.png` | `D13b-page1-top.png`、`D13b-page2-top.png` | 未确认是否为预期设计；仅记录 |
| DOC-08 | P3（计划期望不成立，待拍板） | 回落字体指定纯拉丁字体（Liberation Sans）时中文**仍正常渲染**（Qt 字体合并继续回落到系统 CJK），只有切到「None」才显示方框；与「指定拉丁字体应显示方框」的测试预期不符 | `src/services/CodeShotService.cpp:1812-1827`（none→NoFontMerging；指定字体仅作为 fallback family，仍允许 Qt 合并） | `D11b-fallback-latin.png`、`D12-latin-zh-crop.png`、`D12-export-latin.png` | 新发现；若产品意图是「指定字体即唯一回落源」，需绘制时强制 NoFontMerging；否则可视为合理行为 |

### DOC-01 详情（重复错误文案）
- 复现：文档页加载 `encrypted.ofd` → 目标 TXT → 转换 → 队列「详情」。
- 实际：详情显示两行同一错误，第二行形如 `[Native] 该 OFD 已加密（口令/证书保护）…`（`LibreOffice` 引擎时同理，见 C8 证据）。
- 原因：`finishJob()` 在失败时追加 `lastLogLines(task.log, 3)`（`TaskQueueManager.cpp:1246-1252`），而服务端 traceLog 的引擎前缀（`[Native]`/`[LibreOffice]` 等，`DocumentService.cpp:5581` 等）使 `reason.contains(tail.left(40))` 不成立，于是同一句话被再次拼上。
- 期望：同一错误只显示一次；或服务端 `res["message"]` 与日志去重。

### DOC-02 详情（glyph_only.ofd）
- 复现：文档页加载 `glyph_only.ofd` → 目标 TXT → 转换。
- 实际：0.21s 成功，输出文件 2 字节「E\n」；预览也显示「E」。没有报错。
- 原因：素材 `Content.xml` 的 `TextCode` 为 `&#x45;`，QXmlStreamReader 解析为合法 Unicode 字符 'E'，故 `allPlain` 非空，走 Ok 分支；只有「TextObject 存在但没有任何 TextCode」才会命中 `GlyphOnly`（`DocumentService.cpp:1352-1353`）。
- 补充验证：在 `/media/Coding/.ffchan-tmp/r6/doc2/work/assets/true_glyph_only.ofd` 现场构造「TextObject 无 TextCode」真实纯字形包 → 转换正确报「该 OFD 的文字以字形索引存储（不含 Unicode 文本），暂无法提取文字」（仍受 DOC-01 重复显示影响）。
- 期望（按巡检计划）：`glyph_only.ofd` 应报明确错误。→ 建议修素材生成器（写无 TextCode 或 CID 数字）而不是改产品判据，否则真实 Unicode 文本会被误杀。

### DOC-04 详情（C8 cleanEngineOutput）
- 复现：`$GUI_DIR/work/fakebin/` 放 `soffice` 假脚本，向 stderr 输出 `#< CLIXML` + `<Objs …><S S="Error">boom 中文错误</S>…` 并 `exit 1`；以 `PATH="$GUI_DIR/work/fakebin:$PATH"` 重启会话（doc2 @ :113）→ 文档页 `doc_sample.docx` → 目标 ODT → 转换 → 队列「详情」。
- 实际：详情 = `LibreOffice 转换失败 (exit=1): #< CLIXML <Objs Version="1.1.0.1" …><S S="Error">boom 中文错误</S><S S="Error">LibreOffice fake failure</S></Objs>`，即 XML 原文；另一次真实 LibreOffice 失败还暴露多行 Mesa 警告与临时路径 `/media/Coding/.ffchan-tmp/FFchan-NIC1pt/doc_sample.epub`（`36-engine-log-detail.png`）。
- 期望（按巡检计划）：展示干净的 `boom 中文错误`，不出现 `<Objs …>` 原文。
- 原因：`cleanEngineOutput()` 仅在 `tryWindowsOfficeComConvert` 的 stdout 路径调用（`DocumentService.cpp:4941`）及 `ImageService.cpp:1589`；`tryPandocConvert`（`:4729-4730`）与 `tryLibreOfficeConvert`（`:4791-4792`）直接用原始 stderr 拼错误串。Linux 无 Office COM，故本机必现。
- 严重度判断：仅影响「任务详情」可读性，不影响转换结果 → P3；但它是本轮 C 组唯一未通过项，修复成本低（两个调用点套 `cleanEngineOutput()` 即可）。

## 2. A 组：原生 OFD 实测

| 用例 | 操作 | 实际 | 判定 |
|---|---|---|---|
| A1 TXT | 载入 `sample.ofd` → TXT → 转换 | 0.206s，输出「第一页中文文本 OFD 巡检」，`file` = UTF-8 Unicode text | 通过（`A1-ofd-txt.png`、`05-ofd-txt-result.png`） |
| A1 Markdown | 同上 → MD | 0.207s，中文正确 | 通过（`07-ofd-md-result.png`） |
| A1 HTML | 同上 → HTML | 0.206s，`<p>第一页中文文本 OFD 巡检</p>`，UTF-8 | 通过（`08-ofd-html-result.png`） |
| A1 DOCX | 同上 → DOCX | 0.206s，`file` = Microsoft Word 2007+，`word/document.xml` 中文正确；zip 3 条目 | 通过（`09-ofd-docx-result.png`） |
| A2 加密 OFD | `encrypted.ofd` → TXT | ≤0.13s（像素轮询首帧即见「处理失败」），提示「该 OFD 已加密（口令/证书保护），无法读取内容；请先用 OFD 阅读器打开并另存为未加密文件」（重复一遍，DOC-01）；无输出文件 | 通过（文案明确、快速）；`11b-encrypted-ofd-detail.png` |
| A3 纯字形 OFD | `glyph_only.ofd` → TXT | 0.206s **成功**输出「E」；未报错（DOC-02）。自造真实纯字形包 → 正确报错，≤1.5s | 素材不符计划；自造包通过（`13-glyph-ofd-result.png`、`15b-true-glyph-detail.png`） |
| A4 耗时 | 四次 OFD 转换 | 均 0.206–0.207s，远低于 2s；`app.log` 无 Office/WPS/LibreOffice 调用痕迹，未走长超时 | 通过 |

## 3. B 组：扫描件 / 加密 PDF 拦截与对照组

| 用例 | 操作 | 实际 | 判定 |
|---|---|---|---|
| B5 扫描件 | `scanned.pdf` → TXT | 0.22s 返回「该 PDF 没有文本层（扫描件或纯图片），Word/WPS 也提取不到文字。可先把目标格式改为图片（PNG/JPG）导出页面，再用 OCR 工具识别；或使用带 OCR 的 PDF 软件处理后重试」；无 60–180s 空转 | 通过（`B5-scanned-reject.png`、`23b-scanned-reject-detail.png`） |
| B6 加密 PDF | `encrypted.pdf` → TXT | 0.15s 返回「该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试」 | 通过（`25b-encrypted-pdf-detail.png`） |
| B7 文本层对照 | `doc_sample.pdf` → TXT | 0.207s 成功；文本含「巡检测试文档 / 这是第一段中文，包含 English mixed … 列表项 A/B … 文本。」，中文完整无乱码 | 通过（`26-pdf-txt-success.png`） |

> 附带观察（DOC-06）：PDF 输入默认目标为 `XPS`（目标列表首项），加载 `encrypted.pdf` 后右下角输出扩展名自动显示 `.xps`（`24-encrypted-pdf-loaded.png`）。未实测该默认转换耗时（可能走 LibreOffice）。

<!-- 增量追加：D/E/F 部分见下 -->

## 4. D 组：CodeShot `fallbackFontFamily`

素材：`demo.py`（中文注释 + 英文代码）、`long_code.py`（776 行）、`long_line.py`（现场生成，单行 411 字符）。
操作环境：CodeShot 页右侧参数栏需向下滚动；字体控件实测位置（窗口坐标）：字体「选择」`(1131,504)`、回落字体开关 `(1153,542)`、自动解析行 +「选择/自动」`(1131,574)/(1100,574)`。

| 用例 | 操作 | 实际 | 判定 |
|---|---|---|---|
| D10 控件 | 找到字体回落控件 | 存在：主字体 `JetBrainsMono Nerd Font`；「回落字体」开关默认 ON，自动解析显示 `自动 · Noto Sans Mono CJK SC`；「选择」打开应用内「选择字体」弹窗（搜索框 + 常用字体 chips + 全字体列表）；指定后出现「自动」按钮可重置 | 通过（`D11-auto-resolved.png`、`52-codeshot-scroll1.png`） |
| D11 Auto | 回落开关 ON（自动） | 预览与导出中文全部正常（`中文注释: 计算阶乘`、`输出` 等）；导出 PNG 423×412 | 通过（`D11-auto-resolved.png`、`D12-auto-zh-crop.png`、`D12-export-auto.png`） |
| D11 None | 回落开关 OFF | 中文字形变为方框（`# □□□□□□□□`）；预览尺寸 411×385；导出 PNG 411×385 | 通过（`D11-fallback-none.png`、`D12-none-zh-crop.png`、`D12-export-none.png`） |
| D11 指定拉丁字体 | 选择 `Liberation Sans` | 中文**仍正常显示**，无方框（Qt 系统字体合并继续生效）；导出 PNG 423×385；弹窗显示「Liberation Sans」+ 选择/自动按钮 | 与计划预期不符（DOC-08）；`D11b-fallback-latin.png`、`D12-latin-zh-crop.png`、`D12-export-latin.png` |
| D12 预览=导出 | 对比三种设置的尺寸与像素 | 三种设置导出尺寸分别等于界面「预览」右上角尺寸（423×412 / 411×385 / 423×385）；Auto vs None 导出图（按 411×385 共同区域）RMSE=21.41、最大通道差 184、14.99% 像素差（通道差总和 >12 视为不同），差异与预览中方框现象一致 → 预览与导出同一渲染路径 | 通过 |
| D13 nowrap | 关闭「长行自动换行」，行宽上限 400px | 长行被截断并显示省略号「…」（导出图第三行 `… 长…`），画布宽 492px（400 内容 + 内边距），不再软换行 | 通过（`D13-nowrap-ellipsis.png`、`D13-nowrap-export.png`）；参数变更后约 1s 内尺寸徽标会短暂显示旧值（1698→492），随后更新，属预览防抖，非缺陷 |
| D13 分页（按行数） | 分页=按行数，每页行数=100，`long_code.py`（776 行） | 预览徽标「8 页」、尺寸 429×2844；导出实际生成 **8 个文件** `long_code_1.png … long_code_8.png`（262 KB/263 KB/…/211 KB；尺寸 429×2844、429×2810、…、429×2155）；第 1 页有窗口标题栏（红绿灯 + long_code.py），第 2 页起为独立卡片、无标题栏，行号/分隔线保留；状态栏「已导出 8 页 · 429×2844」 | 通过（`D13b-pagination-8pages.png`、`D13b-page1-top.png`、`D13b-page2-top.png`） |
| D13 分页（按高度） | — | 未测（仅按行数） | 未测 |

补充：第 2 页起行号从 1 重新计数（`D13b-page2-top.png`）。规范未明确行号是否应延续源码行号，列为观察项 DOC-07。

## 5. E 组：单实例

| 用例 | 操作 | 实际 | 判定 |
|---|---|---|---|
| E14 同配置目录 + 同 TMPDIR | 已运行实例（PID 2331695，`FFCHAN_CONFIG_DIR=<doc2>/work`，`TMPDIR=/media/Coding/.ffchan-tmp`）在用；同环境下 `(cd "$work" && "$R6_BIN" &)` 启动第二进程 | 第二进程**不创建主窗口**，弹出「FFChan 已在运行」对话框 390×164 @ (0,0)（无 WM），文案「一次只能运行一个 FFChan 进程，请切换到已打开的窗口。」+「我知道了」；焦点保持在首实例主窗口（`xdotool getwindowfocus=4194318`，即首实例窗口）；点击「我知道了」后对话框关闭、第二进程退出，仅剩首实例窗口且工作正常 | 通过（`E14-single-instance-dialog.png`） |
| E14 双动作体感（需用户拍板） | 观察「唤起 + 弹窗」 | 唤起（activateRunningInstance）在无 WM 的 Xvfb 中无法验证 z-order/最小化恢复（受限）；实际可确认的是：弹窗出现、首实例窗口保持/焦点未丢。体感：单按钮对话框 + 不静默退出，打扰低；但对话框非模态（焦点仍在主窗口），且「唤起 + 弹窗」双动作对已明确知道要开第二个窗口的用户略冗余。保留/精简属产品取舍，写此供拍板 | 待拍板 |
| E15 异配置目录 | 新实例 `FFCHAN_CONFIG_DIR=<doc2>/work-other`（同 TMPDIR） | 正常启动完整主窗口；新目录首次启动进入 6 步欢迎向导（620×600），复制已有 `ffchan_config.yaml` 后重启直接进主窗口；两个实例并行运行（`xdotool windowmove` 将第二个移到 (360,190) 后同屏可见） | 通过（`E15-two-instances-parallel.png`） |
| E16 stale 锁 | `kill -9` 一个实例后立即同配置重启 | 新主窗口 **1.67s** 出现（以窗口 `_NET_WM_PID` 轮询确认新进程；无 30s 阻塞、无「已在运行」误报） | 通过；方法说明：X11 window id 会复用（两次都为 `0x20000e`），最初按窗口 id 判断误判为 0.01s，改用进程 PID 判定得 1.67s |
| E14b TMPDIR 不同（新发现） | 同 `FFCHAN_CONFIG_DIR`，但第二进程未设置 `TMPDIR`（与首实例不同） | **直接起完整第二主窗口**，无「已在运行」对话框、无拦截；两窗口并存 | 不符合单实例承诺（DOC-05，P2 边界） |

## 6. F 组：同步调用卡顿（M-13 / P2-10）

- 素材：`ffmpeg` 现场生成 `big_1080p_30s.mp4`（1920×1080、30fps、H.264+AAC、56MB，生成耗时 1.89s）。
- 方法：`xdotool` 输入路径 + 回车后，以 ImageMagick 每 ~50ms 采样截图像素（对话框存活、元数据行变化、预览区标准差）计时；非人工秒表。
- 结果（接受文件→UI 恢复）：
  - 对话框关闭：**0.13s**
  - 元数据行更新（MP4 · 55.95 MB · 00:30.0 · H.264 1920×1080 …）：**0.28s**
  - 预览首帧出现（像素标准差 26→118）：**0.18s**
  - 体感：可接受，**无秒级卡顿**；点击「浏览/添加」到文件对话框弹出亦即时。
- 文档页：`doc_sample.docx` / `doc_sample.pdf` 预览目视 <0.5–0.7s，无可感冻结；PDF「高保真页面预览」为异步渲染（界面显示「正在渲染高保真页面预览…」spinner，期间 UI 可操作）→ 属异步路径，不构成同步卡顿。
- 受限未测：文档预览的精确独立像素计时（本 headless 环境 QFileDialog 键盘输入/焦点不稳定，多次尝试未获得可信时间戳）；未测 4K/批量/超长文档场景。结论按「媒体实测 + 文档定性观察」记录，不夸大。

## 7. 未测 / 受限项（及原因）

1. **Windows Office COM 的 CLIXML 清洗路径**：本机 Linux，无 PowerShell/Office COM，无法实机验证 `cleanEngineOutput()` 在 COM 分支的效果（代码层面已接入，`DocumentService.cpp:4941`）。
2. **E14 的「唤起/置前」z-order**：Xvfb `:113` 无窗口管理器，`_NET_ACTIVE_WINDOW` 不可用，无法验证首实例是否被真正置前；仅确认弹窗与焦点状态。
3. **C8 假 pandoc 单独失败的最终错误**：md→epub 时假 pandoc 失败后 LibreOffice 兜底再次失败并覆盖 `err`，故改用假 `soffice` 触发 CLIXML 证据；代码确认 pandoc 路径同样未清洗（`DocumentService.cpp:4729-4730`）。
4. **OFD 隐藏格式 DOC/RTF**：未单独跑（代码 `writeMinimalRtfDoc` 支持，未实测）；OFD→PDF 已测为明确失败（DOC-03）。
5. **分页「按高度」模式**：只测「按行数」。
6. **F 文档预览精确耗时**：见上；另未测大 PDF（数百页）/批量导入。
7. **指定拉丁字体的字体度量是否有其他副作用**：仅比对中文渲染与画布尺寸，未做逐字宽度/换行一致性校验。

## 8. 关键截图索引（均在 `.agents/screenshots/r6/doc/`）

- `A1-ofd-txt.png` — OFD→TXT 成功（中文正确）
- `B5-scanned-reject.png` — 扫描件 PDF 快速拒绝（可操作提示）
- `C8-engine-log-RAW-XML.png` / `C8-engine-log-RAW-XML-zoom.png` — **C8 未通过证据**：任务详情原样显示 CLIXML（预期应为干净 `boom 中文错误`）
- `D11-auto-resolved.png` — 字体回落 Auto 设置 + 预览
- `D11-fallback-none.png` / `D12-none-zh-crop.png` — 回落 None：中文方框
- `D11b-fallback-latin.png` / `D12-latin-zh-crop.png` — 指定 Liberation Sans：中文仍正常（与预期不符）
- `D12-auto-zh-crop.png` / `D12-export-auto.png` / `D12-export-none.png` / `D12-export-latin.png` — 三种设置导出 PNG
- `D13-nowrap-ellipsis.png` / `D13-nowrap-export.png` — nowrap + 400px 省略号
- `D13b-pagination-8pages.png` / `D13b-page1-top.png` / `D13b-page2-top.png` — 分页 8 页徽标、导出文件与逐页卡片
- `E14-single-instance-dialog.png` — 同配置第二实例弹「FFChan 已在运行」
- `E14b-tmpdir-bypass-two-windows.png` — TMPDIR 不同 → 两主窗口并存（DOC-05）
- `E15-two-instances-parallel.png` — 异配置目录两实例并行
- `F17-media-ui.png` — 56MB 1080p 媒体载入后界面
- 过程证据：`05/07/08/09-ofd-*.png`、`11b/15b/21b-*-detail.png`、`23b/25b/26-pdf-*.png`、`36/41-engine-log*.png`、`59/63/82/93/94-*.png`、`70/71/72/73-single-instance*.png`

## 9. 备注

- 所有测试在隔离 Xvfb `:113`（无 WM）中进行；对话框位置 (0,0)、窗口不居中、z-order 语义等属无 WM 环境现象，不作为产品缺陷。
- 若需复测：`source .agents/r6-tools/gui_lib.sh && gui_start <stream> :113`，素材在 `/media/Coding/.ffchan-tmp/r6/assets/`；本流会话语料与导出物保留在 `/media/Coding/.ffchan-tmp/r6/doc2/`（含 `work/fakebin/` 假引擎脚本、`work/exports/` 导出 PNG、`work/assets/true_glyph_only.ofd`、`work/media/big_1080p_30s.mp4`）。
