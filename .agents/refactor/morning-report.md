# 早安报告 — FFChan 全自动无人值守：Round-6 回归修复 + 模块化重构

> 执行环境：Linux x86_64（16 核 / 23 GB）、Qt 6.12.1、FFmpeg n9.1、`TMPDIR=/media/Coding/.ffchan-tmp`。
> 分支：`refactor/modularize`（从阶段 0 基线 `54aeb64` 切出）；主分支 `main` 未被本次重构污染。
> 所有构建/测试/lint 均遵守 `JOBS=4` 并发上限并串行执行重型任务。

---

## 0. 一句话结论

- **阶段 0**：接手测试 Session 的 Round-6 报告，修复了本次 feat 相关的 5 类回归并独立提交 `54aeb64`；修复后 ctest 23/23、lint 7/7、离屏冒烟 EXIT=124。
- **阶段 2**：新增「文件长度 lint」（cpp/h ≤600、qml ≤400 + 白名单棘轮 + 内联豁免），最终**白名单为 0 条**。
- **阶段 3**：在独立分支完成 **8 个 C++ 重型服务 + 11 个 QML 巨型页面/对话框**的原子化拆分，共 19 个 refactor commit；每个 commit 都构建+单测+lint 全绿后才提交。
- **阶段 4**：全量回归 **ctest 23/23、make lint 8/8（0 findings）、MinSizeRel 构建成功、离屏冒烟 EXIT=124**；英文界面实测大图警告 / 动图截断警告 / 单实例锁均符合预期。

---

## 1. 阶段 0：与测试 Session 交接 + 回归修复

- **交接时间点**：2026-12-05 06:53（测试 Session 明确「已收尾、可移交」，并停止全部 Xvfb / FFChan 进程）。
- **测试基线**（commit `30bd329`）：离屏冒烟 EXIT=124；ctest **23/23**（296.66 s）；lint **7/7**、0 findings。
- **测试报告**：`.agents/REGRESSION_ROUND6.md`（390 行；P0=0 / P1=1 类 / P2=11 / P3=20）+ `.agents/r6-findings/{lead,img,media,doc,ui}.md` + `.agents/screenshots/r6/` 约 640 张证据。
- **接手修复并提交**（`54aeb64 fix: resolve Round-6 regression findings from the recent feat`）：
  1. **R6-01/02/03（P1/P2）大图模式警告**：C++ 写死中文（英文界面仍是中文）、与右下缩放浮条重叠、与右侧通知重复、单位口径不一致。
     → 大图模式隐藏底部重复警告条（右侧 `pictures.largeMode.notice` 本来就是 i18n，尺寸在底部元数据条）；其余载入警告上移到缩放浮条之上（单文件 bottomMargin 104 / 批量 `strip.top + 44`）；
     动图截帧警告改走 `loadWarningKey` + `loadWarningArgs`（QML 按当前语言渲染），`loadWarning` 保留组合后的诊断串供日志/单测。
  2. **R6-04（P2）** `AppComboBox` 当前值「不推荐」徽标不随语言热切换 → 补 `(i18n.locale, ...)` 依赖（当前值 + delegate 两处）。
  3. **R6-07 / L-01（P2）** 拖入未知扩展名被当媒体处理 → 改为底部 toast（`objectName: dropRejectToast`，4 s 自动隐藏），不弹「清空参数」、不切页；新增 `tst_qml_smoke::routeDroppedUnknownFile_isIgnored`。
  4. **R6-11 / L-03（P2）** 单实例锁随 `TMPDIR` 漂移 → 锁文件移到 `AppPaths::dataDirectory()`（目录只读时回退系统临时目录）；双实例手工验证：不同 `TMPDIR` 下第二个实例只弹 390×164「已在运行」对话框。
  5. 测试同步：`tst_image_service` 增补 `loadWarningKey/Args` 断言；`tst_qml_smoke` 新增未知拖放用例。
- **基线验证**：修复后 ctest **23/23**、`make lint` **7/7**、离屏冒烟 EXIT=124、`build/` 重建成功。

### 1.1 工作区里另一个 Session 的未提交改动
「夜间发版需 CI 质检通过」Session 的 7 个文件（`nightly.yml` 质检门、`ci.yml` fonts-noto-cjk、`tst_codeshot.cpp` 缺字体 QSKIP、AGENTS/BUILDING/BUILD_PACKAGING_NOTES 文档）按用户「不要提交/推送」的指示**未被本 Session 的任何 commit 包含**；它们仍在工作树中（未提交、未推送），不影响编译与测试。

---

## 2. 阶段 2：文件长度 Lint（含豁免机制）

提交 `2cb8e73 lint: add a file-length budget check with a ratcheting baseline`：
- 阈值：`.cpp/.cc/.cxx/.h/.hpp` ≤ **600** 行，`.qml` ≤ **400** 行；只扫 `src/` 与 `qml/`（第三方/构建目录天然排除）。
- 豁免：文件前 12 行内 `// lint:allow-long-file: <原因>`，或过渡白名单 `tools/lint/long-file-baseline.txt`（棘轮：拆完即删条目）。
- `run_lint.py --size` 可单独运行；`--all`（`make lint`）已包含；最终 **baseline 0 条、0 exemptions**。

---

## 3. 阶段 3：模块化重构（分支 `refactor/modularize`）

### 3.1 Commit 列表（共 19 个 refactor/lint commit + 1 个阶段 0 修复）

```
54aeb64 fix: resolve Round-6 regression findings from the recent feat      # 阶段0基线（main 上）
2cb8e73 lint: add a file-length budget check with a ratcheting baseline
90baf3f refactor(queue): split TaskQueueManager into api/output/jobs/history units
d60c138 refactor(sysfetch): split FFmpeg discovery, naming and desktop appearance out
3b5f0fe refactor(settings): split YAML codec out of Settings.cpp
2bf45e9 refactor(docs): split the 5.8k-line DocumentService into 19 domain units
aeb6e31 refactor(documents): split the 1.7k-line DocumentsPage into page components
28b85af refactor(settings): split SettingsPage cards into components
969d643 refactor(codeshot): split CodeShotPage into editor/preview/option components
eadff6a refactor(documents): keep the page shell under the 400-line budget
f03d581 refactor(pictures): split the 3.2k-line PicturesPage into components
22f2f00 refactor(mainwindow): split the shell, queue flyout and drop overlays
4d13570 refactor(wizard): split the first-run wizard and the Linux FFmpeg dialog
c060fb7 refactor(docs-wizard): split the document engine install dialog cards
3804a32 refactor(ffmpeg-dialog): move the download dialog body into a component
549b8af refactor(ffmpeg): split the 4.6k-line FFmpegService into focused units
89be3f0 refactor(image): split the 3.4k-line ImageService into focused units
33a8251 refactor(codeshot): split CodeShotService into lexer/layout/render units
1687afe refactor(linuxsetup): split the FFmpeg installer into per-track units
f75a538 refactor(convert): split the 6.8k-line ConvertPage into a component tree
```

（`eadff6a` 是紧随 `aeb6e31` 的体积修正：把导出预设从 DocumentsPage 外壳移入导出卡片，使页面回到 400 行内。）

### 3.2 目录树（新增模块）

```
src/core/queue/              QueueApi QueueHistory QueueJobs QueueLimits.h QueueOutput
src/core/sysfetch/           FFmpegDiscovery OutputNaming SystemAppearance
src/app/settings/            SettingsInternals.h SettingsYaml.cpp
src/services/document/       19 个领域 TU + DocumentInternals.h
src/services/ffmpeg/         24 个 TU + 4 个内部头
src/services/image/          10 个 TU + ImageInternal.h
src/services/codeshot/       10 个 TU + CodeShotInternal.h
src/services/linuxsetup/     7 个 TU + SetupInternal.h
qml/pages/convert/           44 个文件（35 UI + 4 .js + 5 QML 逻辑/派生状态）
qml/pages/pictures/          31 个文件（28 UI + 3 .js）
qml/pages/documents/         12 个文件（10 UI + 2 .js）
qml/pages/settings/          8 张卡片组件
qml/pages/codeshot/          7 个组件
qml/wizard/                  7 个步骤组件
qml/components/docengine/    2 个卡片组
qml/components/queue/        QueueTaskRow
qml/components/linuxffmpeg/  3 个步骤组件
qml/components/ffmpegdl/     FFmpegDownloadBody
qml/components/              SidebarRail QueueTriggerButton DropToast DropHintOverlay
```

### 3.3 主要文件行数（重构前 → 后）

| 文件 | 前 | 后 |
|---|---:|---:|
| `src/services/DocumentService.cpp` | 5844 | 176（+19 个 TU，最大 546） |
| `src/services/FFmpegService.cpp` | 4611 | 286（+24 个 TU，最大 525） |
| `src/services/ImageService.cpp` | 3390 | 455（+10 个 TU，最大 542） |
| `src/services/CodeShotService.cpp` | 3089 | 270（+10 个 TU，最大 474） |
| `src/core/TaskQueueManager.cpp` | 1586 | 333（+4 个 TU） |
| `src/services/LinuxFFmpegSetup.cpp` | 1348 | 17（+7 个 TU） |
| `src/core/Sysfetch.cpp` | 799 | 251（+3 个 TU） |
| `src/app/Settings.cpp` | 638 | 256（+1 个 TU + 内部头） |
| `qml/pages/ConvertPage.qml` | 6814 | 273（+44 个文件） |
| `qml/pages/PicturesPage.qml` | 3238 | 391（+31 个文件） |
| `qml/pages/DocumentsPage.qml` | 1703 | 395（+12 个文件） |
| `qml/pages/CodeShotPage.qml` | 1573 | 400（+7 个文件） |
| `qml/pages/SettingsPage.qml` | 1198 | 191（+8 个文件） |
| `qml/components/LinuxFFmpegWizardDialog.qml` | 907 | 250（+3 个文件） |
| `qml/components/DocEngineWizardDialog.qml` | 775 | 264（+2 个文件） |
| `qml/MainWindow.qml` | 739 | 385（+4 个文件） |
| `qml/Wizard.qml` | 735 | 287（+7 个文件） |
| `qml/components/FFmpegDownloadDialog.qml` | 653 | 277（+1 个文件） |
| `qml/components/QueueFlyout.qml` | 575 | 246（+1 个文件） |

> 分支整体：`229 files changed, +40617 / −35387`（相对 `54aeb64`）；QML 源码总量从 1,074,324 B 降到 952,065 B。

### 3.4 解耦的历史包袱

- **DocumentService（5844 行上帝类）**：2550 行匿名 namespace 的 43 个无状态工具提升为 `FFChan::document`（`DocumentInternals.h` 单一声明、定义唯一），按后端拆出 OOXML/ODF/EPUB/RTF/遗留 OLE/XPS/OFD/PDF/Pandoc/LibreOffice/Office COM/Wine-WPS/探测/安装/预览/原生调度/转换编排/暂存安全。
- **FFmpegService（4611）**：探测、能力矩阵、编码器元数据、校验、硬解、路径解析、字幕样式、复古调参、兼容代理、预览切片全部独立；769 行 `buildTranscodeArgs` 抽 `TranscodeContext` + `appendVideo/Audio/MuxArguments`，参数追加顺序/数值格式逐字保持（39/14/12 条）。
- **ImageService（3390）**：解码/几何变换/调色滤镜/抠图/画笔/缩放/管线/导出规划/导出/ICO 分离；`applyMotionBlur` 收回内部链接（nm 验证），Qt 6.8/6.9 `flipped/mirrored` 分支原样保留。
- **CodeShotService（3089）**：15 个 TU 私有结构体提升到 `CodeShotInternal.h`；主题/语言/词法器/高亮库桥/字体/布局/分页/渲染各自成文件。
- **TaskQueueManager（1586）**：公开查询与入队、输出安全与冲突、QProcess 执行与日志解析、历史 JSON 分别成文件；日志预算常量集中 `QueueLimits.h`。
- **Sysfetch（799）**：FFmpeg 发现与 `-version` 缓存、序号命名、桌面外观探测（GTK/GNOME/KDE）分离。
- **Settings（638）**：YAML 编解码/键表规范化独立；共享 helper 经 `SettingsInternals.h`（定义仍单份）。
- **LinuxFFmpegSetup（1348）**：源/发行版探测/环境探测/便携下载（Linux+Windows）/winget/安装控制分离；两套发行版检测保持独立、状态字符串原样。
- **QML**：所有巨型页面拆到 ≤400 行；页面只留状态、一行转发、装配骨架。逻辑用「page 门面 + `*Ref` 单例桥 + `with(page)` 逐字包裹」保持函数体不变；测试依赖的 objectName、根属性、可调用函数、几何断言（`cropFrameBox.rotation === cropAngle`、`subtitleStyleEditor` 在 delegate 内、`-60..20` 音量条等）全部保留。

### 3.5 长文件豁免 / 回滚

- **豁免：0 条**。`tools/lint/long-file-baseline.txt` 现在只剩说明注释（0 entries），也没有任何 `lint:allow-long-file` 标记。
- **回滚：0 个模块**。没有任何模块在 3 次修复后仍不通过；全部 19 个拆分步骤一次通过（个别步骤做了 1–2 轮边界/import 修正，均属机械性问题）。
- 已知偏差（均已核实非行为回归）：
  1. `smoke-10-wizard-finished-mainwindow` 截图在「窗口刚创建的首帧」上相差 1 px（同一次构建两次运行之间也存在 72–213 级差异，属首帧时序）；正常 HomePage 截图与基线逐字节一致（28/45 张截图完全相同，其余 max 通道差 ≤2）。
  2. `smoke-10b-subtitle-font-picker` 截图里「Recently used」列表内容不同：该列表由测试会话中实际点选的字体累积（有状态数据），功能断言（`choose()` 记录、`font/recent` 持久化）通过。
  3. MinSizeRel 二进制 3,275,504 → 3,431,152 B：QML 资源从 35 个文件变 143 个（rcc 逐文件开销/压缩率下降）；QML 源码本身反而减少 122 KB。

---

## 4. 阶段 4：最终全量回归（对照阶段 0 基线）

| 项 | 阶段 0 基线 | 重构后最终 |
|---|---|---|
| 测试构建（Debug、JOBS=4） | 通过 | **通过、无告警** |
| 用户侧构建 `build/`（MinSizeRel+LTO） | 3,275,504 B | **3,431,152 B，通过** |
| 离屏冒烟 `QT_QPA_PLATFORM=offscreen timeout 2s` | EXIT=124、无输出 | **EXIT=124、无输出** |
| 完整 ctest（unit+gui+e2e+fixtures） | 23/23 | **23/23（280.71 s）** |
| `make lint`（qml/i18n/qrc/shell/**size**/cpp 告警/clang-tidy/format） | 7/7、0 findings | **8/8、0 findings**（新增 size 检查） |
| 长文件预算 | — | **259 文件全部达标，0 豁免** |
| 单元测试明细 | — | 19 unit + 2 gui + 1 e2e 全绿（含 `tst_document_service`、`tst_codec_matrix`、`tst_hw_params`、`tst_retro_extreme`、`tst_qml_smoke` 34 用例、`tst_codeshot_ui`） |

**UI 手工回归（重构后的 MinSizeRel 二进制，英文界面 + Xvfb）**：
- 图片页正常渲染（含 `Auto RGBA` 下拉正确显示，验证了拆分后 `page.<local>` 引用修复）。
- 大图模式（15000×10000）：右侧英文通知正常、底部重复警告不再出现、右下缩放浮条无遮挡、编辑页签禁用。
- 动图截帧警告（`FFCHAN_ANIM_FRAME_BUDGET_MB=1` + 4 帧 GIF）：显示英文「Too many animation frames: only the first 1 of 4 frames were loaded (memory limit 1 MB)」，且不与浮条重叠。
- 单实例：同 `FFCHAN_CONFIG_DIR`、不同 `TMPDIR` 启动两个实例，第二个只出现 390×164「已在运行」对话框（锁已随数据目录固定）。
- 应用日志无 QML warning / TypeError / 「not a type」。

---

## 5. 遗留事项与建议

1. **R6-05/06（P2，未修）**：`ImageService`/`DocumentService` 的载入/导出错误文案仍是硬编码中文（OFD 加密错误还会重复一次）。属服务层 i18n 架构债：需要 key/args 或 translator 注入贯穿 3 个服务与队列详情，建议单独立项（本轮已把相关 UI 警告迁到 i18n，架构未扩大）。
2. **R6-08（P3，未修）**：队列浮层每次入队自动展开、遮挡右侧参数面板、Esc 关不掉。已确认是 `b22795a`（v0.2）引入的既有交互、非本轮 feat 回归，留给产品决策。
3. **R6-09（P3，未修）**：`cropAngle` ±90° 时旋转裁剪框超出源图会产生透明竖带（界面无提示）。修法需产品定夺（自动约束裁剪框 vs 允许越界+警告）。
4. **R6-12…R6-17（P3 观感）**：输出路径框滚动位置、英文提示 elide、窄窗字幕语言截断、960 窄窗元数据栏溢出、56 处未绑定 `i18n.locale` 的静态清单——均属低优先级 polish。
5. **夜间质检门 Session 的 7 个文件仍未提交**（用户明确要求），需要时由用户决定提交/推送。
6. **R6-05 之外的 Windows 专有路径**（AMF/QSV/COM/单实例 raise/非 ASCII YAML）本机无法验证，依赖 CI Windows job；本轮拆分未改任何 `#ifdef Q_OS_WIN` 分支内容。
7. 性能/稳定性观察项保持：M-13（`probeMedia`/`refreshVersion` 同步跑 GUI 线程）、M-27（预览着色器与导出滤镜不一致）为本轮之前已记录的既有项，重构未触碰。

---

## 附：证据与可复用产物

- 拆分方案（只读分析，供后续参考）：`.agents/refactor/plan-{document-service,ffmpeg-service,image-codeshot,core,qml}.md`
- 阶段 0 修复设计：`.agents/refactor/phase0-fixes.md`
- 拆分辅助脚本：`.agents/refactor/{extract_tu.py,extract_qml_block.py,verify_move.py,gen_decls.py}`（未跟踪）
- 回归基线截图：`.agents/refactor/baseline-screenshots/`（45 张，重构前）
- 测试 Session 报告：`.agents/REGRESSION_ROUND6.md`、`.agents/r6-findings/`、`.agents/screenshots/r6/`
