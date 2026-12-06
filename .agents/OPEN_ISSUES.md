# FFChan 未决问题台账（OPEN_ISSUES）

> **定位**：FFChan 唯一「活状态」台账。旧报告与截图已删除（git 历史可查），不要再新建轮次报告。
> **最后核对**：2026-12-06 00:20（Asia/Shanghai），HEAD `da2c21f` + 未提交工作树。
> **核对方式**：对当前工作树 `grep` + 手动验证 + 决策记录；Windows / 真机项只做代码核对，**不能算已验证**。
> **台账是备忘，不是债务**：不追求清零。

---

## 0. 本轮核对（2026-12-05 22:00）

**原则：关闭靠代码审查或用户决定即可；测试不阻塞关闭，也不追求清零。**

| 编号 | 结论 | 证据 |
|---|---|---|
| R6-12 | 已修 | `AppTextField.onTextChanged` 光标归零；曾用单测红 622 → 绿 0（该测试已在瘦身中移除） |
| M-8 | 已修 | 字幕模式 ComboBox `requestedMode`，模型重建后恢复；曾用单测红 0 → 绿 2（测试已移除） |
| R6-18 | 已修 | Pandoc / LibreOffice stderr 统一走 `cleanEngineOutput()` |
| R6-21 | 已修 | `ParsedOptions.lineNumberOffset`，分页按 `slice.firstLine` 偏移 |
| R6-22 | 已修 | PDF 输入默认目标改为 PNG（原首项 OFD） |
| M-6 / DEC-03 | 已修 | 按决定保持硬拦截，`convert.subtitleSoftUnsupported` 改为「请改用烧录或更换容器」 |
| R6-DEC-07 | 按决定保持现状 | 队列浮层入队自动展开不变 |
| R6-09 | 按决定不修（wontfix） | 用户判断越界边带足够显眼，不处理 |
| R6-20 | 按决定保持 Qt 字体合并 | 不引入强制 `NoFontMerging` |

**第二批关闭（2026-12-05）**：D9、R6-DEC-04、R6-10、M-27a、M-27b、R6-13、R6-15、R6-23、M-9、DOC-02、HANDOFF-01（详见 §6）。

**按决定不修**：M-13（FFmpeg 探测同步；实测无感，不再投入线程改造）。

**§2 仅剩**：P2-6 只剩「服务内部同步解析段不可中断」（引擎子进程现在会被整棵树杀掉）。M-13 按决定不修；P2-10 与 M-11 已修。

---

## 1. 维护规则

**状态取值**：`未修` / `未修（部分）` / `待实现（已拍板）` / `仅 Windows 可验证` / `未验证（仅真机）` / `存疑（待复测）` / `已修`（只出现在 §6）。`[工程]`/`[文档]`/`[工具]` = 非产品缺陷待办。

**规则**：
1. **只改本文件**：不新建轮次报告、不存归档截图。
2. **一行一问题**：同根因合并；`说明` ≤3 句。
3. **关闭**：标 `已修` 后移到 §6，一句话即可。
4. **不追求清零**：存疑项写复核条件；连续两轮无进展就降为观察或关闭。
5. **Windows/真机项**只能由 CI/真机关闭；「代码看起来对」不算。
6. **编号**：沿用原报告 ID；新问题 `R{n}-{stream}-{nn}`，决策 `DEC-xx`，Windows `WIN-xx`，真机 `REAL-xx`，工程 `TODO-xx`。

---

## 2. 未修缺陷 / 待办

| 编号 | 标题 | 级别 | 状态 | 来源 | 源码位置（原报告原样） | 说明 |
|---|---|---|---|---|---|---|
| P2-6 | 队列/服务内部长等待不可中断 | P2 | 未修（仅剩服务内部同步解析段；引擎子进程已可整树杀掉） | `archive/round4/FIX_ROUND4.md` §2.3（L124）、§4 第 4 条；`REGRESSION_ROUND6.md` §5.1（L321） | `src/services/document/DocumentEnginesCli.cpp`（`waitForProcessCancellable` / `killEngineTree`） | 取消会 `requestConversionAbort()` 并杀引擎子进程树，worker ~100 ms 返回；纯 CPU 的原生解析段仍无法中断。 |

## 3. 待用户拍板 / 权衡

**暂无。** 原七条（DEC-03/04/07、R6-09、R6-20/21/22）已于 2026-12-05 全部拍板：六条已关闭 / 已实现，`R6-DEC-04` 转为 §2 的实现任务。

## 4. Linux 环境无法验证（Windows 专项）

| 编号 | 标题 | 级别 | 状态 | 来源 | 源码位置（原报告原样） | 说明 |
|---|---|---|---|---|---|---|
| WIN-01 | Windows 注册表右键菜单（经典 + Win11）与开机自启动 | P1 | 仅 Windows 可验证（修复未提交） | `HANDOFF_RESIDENT_TRAY.md` §1（L36）、§4（L68-72）、§5（L80）；`REGRESSION_ROUND6.md` §7 | `src/shell/FFChanShellInterfaces.h`、`src/core/shell/ShellRegistry`、`qml/pages/settings/SettingsResidentCards.qml` | 原 IID/常量错误会让 Win11 菜单完全不可用，已修并提交（`d231075`）；Wine 74/74 + 本地化 2/2 仅在仓库外副本验证。2026-12-06 实机确认经典动词全线报「无法访问指定设备、路径或文件」，根因是注册表里写入了 `QCoreApplication::applicationFilePath()` 的正斜杠路径；已在 `ShellRegistry::nativeExePath()` 统一转原生反斜杠（经典动词 / `Icon` / `Run` 自启），用户手改注册表后文件与文件夹均可打开，源码修复待 Windows 重新构建复验。 |
| WIN-02 | Windows FFmpeg 下载 / 安装向导 | P2 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §7 第 1 条；`archive/round5/FEATURES_ROUND5.md` §7 | `qml/components/FFmpegDownloadDialog.qml`、`src/services/linuxsetup/DownloadWindows*` | 后端纯函数单测 + Linux Xvfb 截图通过；未真机执行 winget、下载、解压与 `-version` 校验。 |
| WIN-03 | AMF / QSV / NVENC 硬编探测与参数、DXGI 厂商过滤 | P2 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §7 第 2 条；`archive/round4/FIX_ROUND4.md` §4 第 6 条 | `src/services/ffmpeg/FfmpegHwAccel.cpp`、`FfmpegCapabilityProbe.cpp` | 纯 AMD 机器不得暴露 NVENC；AMF/QSV 需真机空编码验证；Linux 仅验 VA-API。 |
| WIN-04 | Office/WPS COM、PowerShell CLIXML 清洗与 LO/Pandoc 回退链 | P2 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §7 第 3/7 条；`archive/round4/FIX_ROUND4.md` §4 第 6 条 | `document/DocumentEnginesCli.cpp:325`（COM 分支 `cleanEngineOutput`）、Pandoc/LO 分支 | Linux 无 COM；Windows 路径、超时、回退链也未真机验证。 |
| WIN-05 | 非 ASCII 路径：YAML 往返、QLockFile/临时文件、moveToTrash | P2 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §7 第 5 条；`archive/round4/FIX_ROUND4.md` §4 第 6 条 | `src/app/settings/SettingsYaml.cpp`、`src/core/AppPaths.cpp`、`src/core/Sysfetch.cpp` | 已改 `QFile` 读字节 + `YAML::Load(std::string)` + UTF-8 `QSaveFile`，但只在 Linux 测过非 ASCII 路径往返。 |
| WIN-06 | 单实例 `raiseMainWindow()` 真实 z 序 | P3 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §7 第 4 条 | `src/main.cpp` / `AppShell::showMainWindow` | 本环境无 WM，只验证了 `requestActivate` 焦点落在主窗。 |
| WIN-07 | CodeShot 字体回落 Windows/macOS `NoFontMerging` 行为 | P3 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §7 第 8 条；提交 `3269738` | `src/services/codeshot/CodeFonts.cpp` | 依赖 Qt 平台字体合并策略；仍需 Windows 真机看 `中/简/们`。 |
| WIN-08 | Windows 构建矩阵回归（Qt 6.8.3 CI 兼容修复后） | P3 | 仅 Windows 可验证 | `REGRESSION_ROUND6.md` §0.1（L25-33）、§7 第 9 条 | `src/services/image/ImageService.cpp` `flippedImage()` | `30bd329` 修了 CI 编译；建议 CI 通过后在 Windows 矩阵再回归一次。 |

### 4b. 其他真机 / 真实桌面无法验证（非 Windows 专项）

| 编号 | 标题 | 级别 | 状态 | 来源 | 源码位置（原报告原样） | 说明 |
|---|---|---|---|---|---|---|
| REAL-01 | KDE Wayland 悬浮控件置顶 / 去任务栏（KWin 脚本）、展开与移动 | P1（按需求重要性） | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L76-77、L81）、§3 第 4 步（L58-62） | `src/app/AppShell.cpp`、`qml/components/FloatingDropWidget.qml` | Qt 6.12 Wayland 无 layer-shell / keep-above / skip-taskbar，只能靠 KWin 脚本；非 KDE 合成器无等价手段。2026-12-05 深夜重写拖拽/展开/收起的两阶段几何与阴影（见 `docs/arch/shell.md`），待用户在真实桌面复测拖拽、松手、收起动画。 |
| REAL-02 | 拖文件到悬浮控件（XDND / Wayland DnD） | P2 | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L78） | `FloatingDropWidget.qml` DropArea → `appShell.openFiles()` | 下游路由由 GUI 测试覆盖，控件入口未实测。 |
| REAL-03 | 真实桌面系统托盘 | P2 | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L79） | `src/app/AppShell` 托盘 / DBus StatusNotifier | Xvfb 无托盘宿主；关闭到托盘、`--tray` 隐藏启动只在 Xvfb 验证。 |
| REAL-04 | 真实 GPU 预览/着色器/HDR/10-bit、真实声卡混音；M-pause 黑屏复测 | P2 | 未验证（仅真实硬件） | `REGRESSION_ROUND6.md` §7 第 6 条、§3.2 M-pause（L138） | `qml/pages/convert/ConvertVideoStage.qml`、`ConvertPlayback.qml`；`AudioPreviewEngine`；`shaders/video_fx.frag` | llvmpipe/null sink 下无法判断；M-pause 疑环境，需原生 GPU 复测。 |
| REAL-05 | 首次向导 6 步完整走查 | P3 | 未验证（仅真实桌面） | `REGRESSION_ROUND6.md` §3.5（L213）、§5.2 | `qml/Wizard.qml` + `qml/wizard/` | 无 WM 的 Xvfb 鼠标点击不生效（键盘可操作），只验证第 1 步渲染。 |

## 5. 自动化基线现状（快照）

> `AGENTS.md` 明确不要写死「N/N 全绿」；下表只是**时间点快照**，交付前以自己实跑的 `ctest -N` / `ctest` / `run_lint.py` 为准。

| 项 | 最近一次数字 | 时间 / 出处 | 备注 |
|---|---|---|---|
| 离屏冒烟 | `EXIT=124`、stderr 仅 VDPAU 环境噪音 | 2026-12-05 22:00 本轮修改后 | 已过 |
| 全量 ctest | 未跑（本轮只跑了受影响单测） | — | 最终收口时跑一次 |
| 严格 lint | 未跑（本轮只跑了 i18n 键一致性，1063 键） | — | 最终收口时跑一次 |
| 当前工作树 | 构建通过；保留的 5 个纯逻辑单测未跑（按新流程不强制） | 2026-12-05 22:00 | 测试瘦身后只留 5 个纯逻辑用例 |
| i18n 键 | **1063**（2026-12-05 22:00 实测，`en.json` 与 `zh_CN.json` 键集相等） | 本轮 | 另有 `translations/services_en.json` 178 条服务层英文目录 |
| 构建产物 | ~3.85 MB（MinSizeRel + LTO，`build/src/FFChan`） | 2026-12-05 22:00 | 以实际打包为准 |

## 6. 已修 / 已关闭索引

| 编号 | 一句话 | 轮次 / 提交 |
|---|---|---|
| R7-CODE-01 | 分页代码截图「复制图片」只得到第一页 → `renderWithPreviewLimit` 的 `maxDimension <= 0` 分支先返回整张长图 | 2026-12-06 工作树 |
| R6-SCROLL-01 | 自定义 `WheelHandler` 直接改 `contentY`（216px 瞬移、无缓动）且默认 blocking 吞事件 → 删除 `AppScrollView`，13 处恢复原生 `ScrollView` | 2026-12-05 工作树 |
| R6-12 | 输出路径框初载滚到末尾 → `AppTextField` 非聚焦时 `cursorPosition = 0` | 2026-12-05 工作树（测试已随瘦身删除） |
| M-8 | 切语言后字幕模式重置 → ComboBox `requestedMode` 跨模型重建恢复 | 2026-12-05 工作树（测试已随瘦身删除） |
| R6-18 | Pandoc/LO 错误输出未清洗 → 统一 `cleanEngineOutput()` | 2026-12-05 工作树 |
| R6-21 | CodeShot 分页行号从 1 重计 → `lineNumberOffset` 按页偏移 | 2026-12-05 工作树（测试已随瘦身删除） |
| R6-22 | PDF 默认目标 OFD → PNG | 2026-12-05 工作树（测试已随瘦身删除） |
| M-6 / R6-DEC-03 | 软字幕不支持文案承诺「自动改烧录」→「请改用烧录或更换容器」；保持硬拦截 | 2026-12-05 决策 + 文案 |
| R6-DEC-07 | 队列浮层入队自动展开 → 按用户决定保持现状 | 2026-12-05 决策 |
| R6-09 | cropAngle 越界边带 → 按用户决定不修（wontfix） | 2026-12-05 决策 |
| R6-20 | CodeShot 指定回落字体 → 保持 Qt 系统合并，不强制 `NoFontMerging` | 2026-12-05 决策 |
| R6-01 | 大图/动图截帧警告由 C++ 写死中文 → `loadWarningKey/Args` + QML i18n | Round-6（`54aeb64`） |
| R6-02 | 大图警告条与缩放浮条重叠 → 警告上移/大图模式隐藏重复条 | Round-6（`54aeb64`） |
| R6-03 | 大图双提示 + 「15000 万像素」单位 → 去重、保留右侧结构化通知 | Round-6（`54aeb64`） |
| R6-04 | `AppComboBox` 当前值「不推荐」徽标不随语言切换 → 补 `i18n.locale` | Round-6（`54aeb64`） |
| R6-05 | ImageService/DocumentService 用户错误文案硬编码中文 → `localizeText()` | Round-6†（`8593d8f`） |
| R6-07 | 未知扩展名拖放被当媒体 → 底部 toast，不弹替换、不切页 | Round-6（`54aeb64`） |
| R6-11 | 单实例锁随 `TMPDIR` 漂移 → 锁文件移至 `AppPaths::dataDirectory()` | Round-6（`54aeb64`） |
| R6-14 + M-10 | 960 窄窗字幕语言下拉截断 → 常用短码 + hover 全文 | Round-6†（`054c4fc`） |
| R6-16 | 70 处未绑定 `i18n.locale` → 全部显式绑定 | Round-6†（`054c4fc`） |
| R6-17 | TaskQueueManager 中文状态串 → 服务层 i18n | Round-6†（`8593d8f`） |
| R6-19 | OFD 目标 PDF 必然失败 → 原生 OFD 渲染 + PDF/图片导出 | Round-6†（`f99a625`） |
| R6-DEC-02 | 单实例双动作 → 带文件投递成功不弹窗，无参数重复启动弹提示 | Round-6（HANDOFF + AGENTS） |
| R6-§6-1 | 大图双提示条去留 → 随 R6-01/02/03 关闭 | Round-6 |
| R6-§6-6 | 未知文件拖放：忽略 vs toast → 按 toast 实现 | Round-6 |
| R6-§6-8 | 单实例锁路径是否改 `dataDirectory()` → 已改 | Round-6 |
| UI3-06 | 「清除」按钮无二次确认 → `requestClearLoadedFile()` 接 `globalConfirm` | Round-4（`eeaa31b`） |
| HANDOFF-02 | `AGENTS.md` 缺常驻/托盘/悬浮控件/右键菜单章节 → 已补整节并改写单实例 | Round-6（未提交） |
| R6-06 | OFD 错误重复显示 → 日志尾部按「去标签 + 空白归一」逐行判重 | 2026-12-05 工作树 |
| M-7 | FLV 拖字幕只给通用提示 → 容器不支持软字幕时给专项提示 | 2026-12-05 工作树 |
| D9 | PDF→图片改为逐页渲染→写盘→释放；仅拼图路径整册驻留 | 2026-12-05 |
| R6-DEC-04 | ASS/SSA 保留样式：MKV 软字幕 `-c:s copy`；烧录「跟随原样式」时不下发 force_style，编辑器禁用 | 2026-12-05 |
| R6-10 | 裁剪角柄移到画布坐标系并夹紧边界，大角度也能抓 | 2026-12-05 |
| M-27a | 预览模糊改 5×5 高斯（σ=radius），贴近 `gblur=sigma` | 2026-12-05 |
| M-27b | 预览区分 box / avg 模糊分支 | 2026-12-05 |
| R6-13 | 命令提示中间省略切词 → 右省略 | 2026-12-05 |
| R6-15 | 窄窗元数据栏：隐藏信息块、按钮改图标态、文件名保最小宽 | 2026-12-05 |
| R6-23 | 覆盖确认默认关闭（新装），设置里可再开 | 2026-12-05 |
| M-9 | 窄窗顶栏：隐藏标题、动作按钮改图标态 | 2026-12-05 |
| DOC-02 | 素材生成器已随 `.agents/r6-tools` 删除，条目作废 | 2026-12-05 |
| HANDOFF-01 | 常驻/托盘改动已提交并跑构建+冒烟；lint/全量测试按新流程不强制 | 2026-12-05 |
| FIX4-07 | 全仓库 clang-format → 50 文件纯格式提交 `5334d21`，并加 `.git-blame-ignore-revs` | 2026-12-05 |
| M-13 | FFmpeg 探测在 GUI 线程同步执行 → 按用户决定不修（实测 0.13–0.28 s 无可感知卡顿） | 2026-12-05 |
| DOC-BIG-01 | 超大正文文档全引擎失败：26 MB docx 的 `document.xml` 解压后 304 MB，LibreOffice 要分钟级，60 s 超时被掐断，原生解析 >64 MiB 预算后报「文件可能损坏/加密」 | `documentBodyBytes()`（只读 zip 目录）+ `engineTimeoutMs()`（正文 ≤32 MiB 60 s，之后 2 s/MiB，媒体另加 0.5 s/MiB，上限 10 min）；引擎链不精简；原生解析改报「内容过大」 | 2026-12-05 工作树 |
| DOC-BIG-02 | 引擎超时/取消只 kill 直接子进程 → `oosplash` fork 的 `soffice.bin`、WPS 自动化服务器变成 100 % CPU 孤儿，越积越多拖死整机 | `FFCHAN_ENGINE_TOKEN` 环境戳 + `killEngineTree()`（`/proc/*/environ` 扫杀，Windows `taskkill /T`）；取消即时生效 | 2026-12-05 工作树 |
| QUEUE-90 | 文档任务取消后队列徽标仍停在取消前的百分比 | `running()/runningCount()/currentProgress()/runningStats()` 跳过 `cancelRequested` 任务；占位进度改 90 % 上限（10 s 常数，89.5 % 吸附） | 2026-12-05 工作树 |
| R7-SCROLL-01 | 纯文本预览滚轮定位错乱：自定义 `WheelHandler` 每格 `flick(0, ±1200)` 约跳 13 行，回顶后再往下滚「蹦到下面一点」 | 删除 `DocTextPreview` 的 `WheelHandler`，ListView 改 `interactive: true` 走原生滚轮（每格约 3 行；文本拖选不受影响） | 2026-12-06 工作树 |
| P2-10 | 文档预览改为预览池异步解析 + `textPreviewReady` 回调，GUI 线程不再同步解析 | 2026-12-05 |
| M-11 | 拖放 URL 批量在 C++ 转换（单条坏 URL 不再中断整批）；混合类型给 toast；`.md/.txt` 默认进文档页 | 2026-12-05 |
| WIN-09 | `tests/win` 未接入 CTest → 按设计保持独立宿主（MinGW + Wine） | 设计如此（AGENTS §3） |
| D1 / R3-P0-01 | ZipMini 解压越界 → 换 vendored miniz + 预算 | Round-4 |
| Round-3 P0/P1（21 条） | 文档/编解码/队列 P0-P1 全部修复并验证 | Round-4（`archive/round4/FIX_ROUND4.md` §3） |
| Round-4 review 100 条 | 94 条全修；D9/P2-6/P3-7/P2-10 部分、M-13/M-27 未做（见 §2） | Round-4 |
| Round-5 功能 | 字幕多轨/双语、CodeShot 高亮/分页、序号命名/批量冲突、失败原因全文 | Round-5（R6 §5.2 复核通过） |
| Round-3 U-01…U-17 | 产品决策：U-09（引擎优先级）、U-12（PDF→Word）保持现状，其余已实现 | Round-5（`archive/round5/FEATURES_ROUND5.md` §0） |
| R2-01 / R2-02 / R2-03 / R2-04 / R2-05 / R2-10 | 反向预览、小 GIF 硬编、1×1 GIF、进度估算等 | Round-2 |
| Round-1 ISSUES 全部 P1/P2/主要 P3 | 修复后 `make test` 10/10、lint 7/7 | Round-1（`archive/round1-2/FIX_REPORT.md`） |

> **未入册、不再追溯**：Round-2 的 `R2-06`～`R2-11` 后续轮次未见复核记录；Round-3 的 P2/P3 明细大多已被 Round-4 的 review 100 条覆盖。**不再逐条搬进本表**——只有复发或用户再次遇到时才重新入册。
