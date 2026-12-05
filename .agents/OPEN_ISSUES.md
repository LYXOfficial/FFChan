# FFChan 未决问题台账（OPEN_ISSUES）

> **定位**：FFChan 唯一「活状态」台账。历史报告只读、只作证据；**不要**再去旧报告里改状态。
> **最后核对**：2026-12-05 22:00（Asia/Shanghai），HEAD `80e706c` + 未提交工作树。
> **核对方式**：逐条对当前工作树做 `grep` + 测试实跑 + 决策记录；Windows / 真机项只做代码核对，**不能算已验证**。
> **原始证据在哪**：Round-1/2 → `archive/round1-2/`；Round-3 → `archive/round3/`；Round-4 → `archive/round4/`；Round-5 → `archive/round5/`；重构 → `archive/refactor/`；专题 → `archive/reports/`。旧报告行号按当时工作树，**按符号名定位**。

---

## 0. 本轮核对（2026-12-05 22:00）

**原则：台账是备忘，不是债务。关闭靠代码审查或用户决定即可；测试是夜间批的补充，不阻塞关闭，也不追求清零。**

| 编号 | 结论 | 证据 |
|---|---|---|
| R6-12 | 已修 | `AppTextField.onTextChanged` 光标归零；`tst_qml_smoke::appTextField_cursorResetsOnProgrammaticText`（红 622 → 绿 0） |
| M-8 | 已修 | 字幕模式 ComboBox 新增 `requestedMode`，模型重建后恢复；`convertPage_subtitleModeSurvivesLanguageSwitch`（红 0 → 绿 2） |
| R6-18 | 已修 | Pandoc / LibreOffice stderr 统一走 `cleanEngineOutput()`；helper 单测已存在 |
| R6-21 | 已修 | `ParsedOptions.lineNumberOffset`，分页按 `slice.firstLine` 偏移；`tst_codeshot::paginatedLineNumbersContinueAcrossPages` |
| R6-22 | 已修 | PDF 输入默认目标改为 PNG（原首项 OFD）；`tst_document_service::pdfInputDefaultsToPng` |
| M-6 / DEC-03 | 已修 | 按决定保持硬拦截，`convert.subtitleSoftUnsupported` 改为「请改用烧录或更换容器」 |
| R6-DEC-07 | 按决定保持现状 | 队列浮层入队自动展开不变 |
| R6-09 | 按决定不修（wontfix） | 用户判断越界边带足够显眼，不处理 |
| R6-20 | 按决定保持 Qt 字体合并 | 不引入强制 `NoFontMerging` |

**已拍板待实现**：`R6-DEC-04`（保留 ASS/SSA 样式 + 烧录跟随原样式 + 「跟随原样式」时禁用自定义样式编辑）——按 C 类拆 M0/M1，见 §2。

**已过期、不要再引用的结论**：`archive/refactor/morning-report.md` §5.1 的「R6-05/06 未修」；`REGRESSION_ROUND6.md` §4 的 R6-05/14/16/17/19；`archive/round3/HANDOFF.md` 的 UI3-06；旧 `AGENTS.md` 单实例「仍弹窗」描述。

---

## 1. 状态与维护规则（防止台账变垃圾场）

**状态取值**：`未修` / `未修（部分）` / `待实现（已拍板）` / `仅 Windows 可验证` / `未验证（仅真机）` / `存疑（待复测）` / `已修(轮次/提交)`（只出现在 §5）。
`†` = 提交已修但**还没有全量回归报告**；`[工程]`/`[文档]`/`[工具]` = 非产品缺陷待办。

**状态真源优先级**：HEAD 代码/测试 > 最近一次全量回归 > commit message > 任何旧报告。**旧报告说「未修」不等于现在没修。**

**维护规则**：
1. **单一活状态**：只改本文件；旧报告保持只读，最多在文首加一行「状态见 `OPEN_ISSUES.md`」。
2. **一行一问题**：同根因跨轮次合并，`来源` 列全列；`说明` ≤3 句，详细复现留在原报告。
3. **关闭动作**：状态改 `已修†(轮次/提交)` → 移到 §6，只留「编号 + 一句 + 轮次/提交」，不展开。
4. **新报告落地**：只 append 未决项，并扫一遍在册条目是否被顺手修；更新头部日期。**不复制报告正文**。
5. **容量上限**：§0–§4 合计 ≤40 行；§6 ≤60 行。超过就把 §6 整体移到 `.agents/archive/closed-issues.md`，只留最近两轮。
6. **存疑项**必须写复核条件；连续两轮无进展 → 降为观察或关闭，不长期挂起。
7. **Windows/真机项**只能由 CI/真机关闭；「代码看起来对」不算。
8. **不写 changelog**：每次核对只重写 §0，历史看 git。
9. **编号**：沿用原报告 ID；新问题用 `R{n}-{stream}-{nn}`，决策 `DEC-xx`，Windows `WIN-xx`，真机 `REAL-xx`，工程待办 `TODO-xx`。

**核对命令（复制即用，按需）**：
```bash
git log --oneline --since="2026-12-05 06:51" -- src qml shaders translations tests
grep -rn "cleanEngineOutput" src/services/document/
grep -rn "lineNumberOffset" src/services/codeshot/
grep -rn "requestedMode" qml/pages/convert/
grep -rn "cropAngle" src/services/image/ImageTransform.cpp
ctest --test-dir build-tests -N   # 只看当前条目数，不跑
```

---

## 2. 未修缺陷 / 待办

| 编号 | 标题 | 级别 | 状态 | 来源 | 源码位置（原报告原样） | 说明 |
|---|---|---|---|---|---|---|
| D9 | PDF→图片仍整册位图驻留内存，未逐页流式落盘 | P1（原评） | 未修（部分） | `archive/round4/FIX_ROUND4.md` §2.1 D9、§4 第 4 条；`REGRESSION_ROUND6.md` §5.1（L320）；`archive/round3/review/docs.md` D9 | `src/services/document/DocumentPdf.cpp` PDF→image 路径 | Round-4 已加渲染前像素预算与 100 MP 硬上限；`QList<QImage> pages` 仍把整册留在内存。R6 复核「未变」。 |
| R6-DEC-04 | [功能] MKV 软字幕保留 ASS/SSA 样式；烧录跟随原样式；勾选「跟随原样式」时禁用自定义样式编辑 | P2 | 待实现（已拍板） | 2026-12-05 用户决策；`REGRESSION_ROUND6.md` §6 第 4 条；`archive/round5/FEATURES_ROUND5.md` §7 | `src/services/ffmpeg/FfmpegSubtitles.cpp`、`FfmpegSubtitleStyle.cpp`、`qml/pages/convert/ConvertSubtitleStyleEditor.qml` | 拆 M0 探测 mkvmerge/libass → M1 软字幕保留样式 → M2 烧录沿用源样式 → M3「跟随原样式」开关与样式编辑禁用态。 |
| R6-06 | OFD 加密错误仍重复显示两次 | P2 | 未修（部分：i18n 已修 `8593d8f`） | `REGRESSION_ROUND6.md` §4 P2（L265–271）；`r6-findings/doc.md` DOC-01；提交 `8593d8f` | 重复根因 `src/core/TaskQueueManager.cpp:1246-1252` + `document/DocumentServiceCore.cpp`/`QueueJobs.cpp:214-215` | 失败日志带 `[Native]`/`[LibreOffice]` 前缀，`reason.contains(tail.left(40))` 判重失败 → 同一句再拼一遍。 |
| R6-10（IMG-Q3） | 大裁剪框 + cropAngle 15°/45° 时旋转框角柄越出预览画布，无法拖角缩放 | P2（存疑） | 未修 | `REGRESSION_ROUND6.md` §4 P3 表（L292，条目行标 **P2**）；`r6-findings/img.md` §6 IMG-Q3 | `qml/pages/pictures/PicturesCropOverlay.qml` | 四角仅 2 个可见且被边缘裁切。需先真复现再决定。 |
| M-27a | 模糊预览与导出强度严重不一致 | P2 | 未修 | `REGRESSION_ROUND6.md` §3.2（L144）、§5.1（L319）；`r6-findings/media.md` 一 | `qml/pages/convert/ConvertVideoStage.qml` + `shaders/video_fx.frag:63-95` vs `src/services/ffmpeg/FfmpegFilters.cpp`（`gblur=sigma`） | 同半径 11：预览 checker 区 Laplacian 方差 79.4、导出 3.2（约 25× 更糊）；着色器仍是 13-tap 高斯近似。 |
| M-13 | `probeMedia/refreshVersion` 仍在 GUI 线程同步执行 | P2 | 未修 | `archive/round4/FIX_ROUND4.md` §2.2（L93）、§4 第 2 条（L197）；`REGRESSION_ROUND6.md` §5.1（L318） | `src/app/Loader.cpp:186`/`:226` → `FFmpegService::refreshVersion()` | 56 MB 1080p30s 实测 0.13/0.28/0.18 s 无可感知卡顿；冷启动/慢 PATH 仍有风险，需异步 API + QML loading 态。 |
| P2-6 | 队列/服务内部长等待不可中断 | P2 | 未修（部分） | `archive/round4/FIX_ROUND4.md` §2.3（L124）、§4 第 4 条；`REGRESSION_ROUND6.md` §5.1（L321） | `src/core/TaskQueueManager.cpp:80`（`waitForDone(2000)` 循环）；`document/DocumentServiceCore.cpp:104`（`waitForDone(120000)`） | 软取消后同步服务内部无法中断。 |
| P2-10 | `previewDocument()` 仍在 GUI 线程同步调用 | P2 | 未修（部分） | `archive/round4/FIX_ROUND4.md` §2.4（L152）、§4 第 5 条；`REGRESSION_ROUND6.md` §5.1（L323） | `qml/pages/documents/DocPreviewApi.js:104` | 已有 90 ms 防抖 + loading + 解析缓存；注释仍写「still synchronous」。 |
| HANDOFF-01 | [工程] 常驻/托盘/悬浮控件改动未跑 lint / 全量 ctest | P2 | 未修（部分：构建 + 冒烟已过） | `HANDOFF_RESIDENT_TRAY.md` §2（L42–47）、§3 第 1–3 步（L49–57） | 工作树未提交：`src/app/AppShell.*`、`src/core/ShellIntegration.*`、`src/core/shell/*`、`src/shell/*`、`qml/components/Floating*` 等 | 2026-12-05 22:00 已补跑 `cmake --build build -j4` 与 `EXIT=124` 冒烟；lint / 全量 ctest 留最终收口。 |
| R6-13 | 英文提示被中间省略切词（`by the···in encoder`） | P3 | 未修 | `REGRESSION_ROUND6.md` §4（L296）；提交 `054c4fc` | `qml/pages/pictures/PicturesExportFooter.qml:80`（`ElideMiddle`） | `ElideMiddle` 未改，静止观感仍切词；hover 已有 `HelpToolTip`。 |
| R6-15 | 960×620 图片页底部元数据栏溢出：文件名消失、Replace 被裁 | P3 | 未修 | `REGRESSION_ROUND6.md` §4（L298）；提交 `054c4fc` | `qml/pages/pictures/PicturesMetadataBar.qml` | 标签截断时可 hover 看全文；窄窗布局本身仍溢出。 |
| R6-23（IMG-Q4） | 覆盖警告默认开启，同路径重复导出积压冲突任务 | P3 | 未修 | `REGRESSION_ROUND6.md` §4（L293）；`r6-findings/img.md` IMG-Q4 | `qml/pages/SettingsPage.qml:831`；`src/core/TaskQueueManager.cpp:428-438` | 默认仍是 `overwrite/warn=true`；连续导出每次手选「替换」。注：`img.md` O-2「开关不生效」为误报（嵌套键）。 |
| M-27b | 方框/均值模糊预览映射同一着色器分支，导出却区分 boxblur/avgblur | P3 | 未修 | `REGRESSION_ROUND6.md` §3.2（L145）；`r6-findings/media.md` 一 | `ConvertVideoStage.qml`；`shaders/video_fx.frag:68-83`；`FfmpegFilters.cpp` | 着色器 `mode >= 0.5` 仍是同一 9-tap 分支，两张预览逐像素相同；导出分别走 boxblur/avgblur。 |
| M-7 | FLV 下拖入字幕文件只给通用「不支持类型」提示，没有容器专项提示 | P3 | 未修（部分） | `REGRESSION_ROUND6.md` §3.2（L147）；`r6-findings/media.md` 一 | `qml/components/MainWindowDropRouter.qml:29` | 新路由器先试 `appendSubtitleFile()`，失败后落到 `drop.unsupportedType`，不再换片；缺「该容器不支持软字幕」提示。 |
| M-9 | 960×620 顶栏「队列」按钮盖住「更换」，「清除」被裁 | P3 | 存疑（重构后未复测） | `REGRESSION_ROUND6.md` §3.2（L149）；`r6-findings/media.md` 一 | `qml/pages/convert/ConvertModeBar.qml` | R6 在 `30bd329` 复现；重构后顶栏已拆组件，需 960×620 截图复测。 |
| M-11 | 多文件 XDND 偶发整批丢失或只进 1 个 | P3 | 存疑（待复测） | `REGRESSION_ROUND6.md` §3.2（L151）；`r6-findings/media.md` 一 | `qml/MainWindow.qml:244` 调 `sysfetch.urlToLocalPath(drop.urls[i])` | 已加空过滤；单文件 100% 成功，多文件疑注入器问题，非确证产品缺陷。 |
| DOC-02 | [工具] `glyph_only.ofd` 素材不是真纯字形包 | P3 | 未修（工具） | `REGRESSION_ROUND6.md` §4 注（L307）；`r6-findings/doc.md` DOC-02 | `.agents/r6-tools/make_assets.py:331-336` | `TextCode` 写成 `&#x45;`（合法 'E'），产品判据正确；应改素材生成器。 |
| FIX4-07 | [工程] clang-format 未做全仓库格式化 | P3 | 未修（任务） | `archive/round4/FIX_ROUND4.md` §4 第 7 条（L201） | `.clang-format` | 会产生数千行噪音 diff，建议单独 formatting-only 提交。 |

## 3. 待用户拍板 / 权衡

**暂无。** 原七条（DEC-03/04/07、R6-09、R6-20/21/22）已于 2026-12-05 全部拍板：六条已关闭 / 已实现，`R6-DEC-04` 转为 §2 的实现任务。

## 4. Linux 环境无法验证（Windows 专项）

| 编号 | 标题 | 级别 | 状态 | 来源 | 源码位置（原报告原样） | 说明 |
|---|---|---|---|---|---|---|
| WIN-01 | Windows 注册表右键菜单（经典 + Win11）与开机自启动 | P1 | 仅 Windows 可验证（修复未提交） | `HANDOFF_RESIDENT_TRAY.md` §1（L36）、§4（L68-72）、§5（L80）；`REGRESSION_ROUND6.md` §7 | `src/shell/FFChanShellInterfaces.h`、`src/core/shell/ShellRegistry`、`qml/pages/settings/SettingsResidentCards.qml` | 原 IID/常量错误会让 Win11 菜单完全不可用，已修但文件仍为 `??` 未提交；Wine 74/74 + 本地化 2/2 仅在仓库外副本验证。 |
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
| REAL-01 | KDE Wayland 悬浮控件置顶 / 去任务栏（KWin 脚本）、展开与移动 | P1（按需求重要性） | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L76-77、L81）、§3 第 4 步（L58-62） | `src/app/AppShell.cpp`、`qml/components/FloatingDropWidget.qml` | Qt 6.12 Wayland 无 layer-shell / keep-above / skip-taskbar，只能靠 KWin 脚本；非 KDE 合成器无等价手段。 |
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
| 当前工作树 | 构建通过；`tst_codeshot` / `tst_document_service` / `tst_qml_smoke` 新用例通过 | 2026-12-05 22:00 | lint / 全量 ctest 未跑（HANDOFF-01 部分） |
| i18n 键 | **1063**（2026-12-05 22:00 实测，`en.json` 与 `zh_CN.json` 键集相等） | 本轮 | 另有 `translations/services_en.json` 178 条服务层英文目录 |
| 构建产物 | ~3.85 MB（MinSizeRel + LTO，`build/src/FFChan`） | 2026-12-05 22:00 | 以实际打包为准 |

## 6. 已修 / 已关闭索引

| 编号 | 一句话 | 轮次 / 提交 |
|---|---|---|
| R6-12 | 输出路径框初载滚到末尾 → `AppTextField` 非聚焦时 `cursorPosition = 0` | 2026-12-05 工作树 + 新单测 |
| M-8 | 切语言后字幕模式重置 → ComboBox `requestedMode` 跨模型重建恢复 | 2026-12-05 工作树 + 新单测 |
| R6-18 | Pandoc/LO 错误输出未清洗 → 统一 `cleanEngineOutput()` | 2026-12-05 工作树 |
| R6-21 | CodeShot 分页行号从 1 重计 → `lineNumberOffset` 按页偏移 | 2026-12-05 工作树 + 新单测 |
| R6-22 | PDF 默认目标 OFD → PNG | 2026-12-05 工作树 + 新单测 |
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
| WIN-09 | `tests/win` 未接入 CTest → 按设计保持独立宿主（MinGW + Wine） | 设计如此（AGENTS §3） |
| D1 / R3-P0-01 | ZipMini 解压越界 → 换 vendored miniz + 预算 | Round-4 |
| Round-3 P0/P1（21 条） | 文档/编解码/队列 P0-P1 全部修复并验证 | Round-4（`archive/round4/FIX_ROUND4.md` §3） |
| Round-4 review 100 条 | 94 条全修；D9/P2-6/P3-7/P2-10 部分、M-13/M-27 未做（见 §2） | Round-4 |
| Round-5 功能 | 字幕多轨/双语、CodeShot 高亮/分页、序号命名/批量冲突、失败原因全文 | Round-5（R6 §5.2 复核通过） |
| Round-3 U-01…U-17 | 产品决策：U-09（引擎优先级）、U-12（PDF→Word）保持现状，其余已实现 | Round-5（`archive/round5/FEATURES_ROUND5.md` §0） |
| R2-01 / R2-02 / R2-03 / R2-04 / R2-05 / R2-10 | 反向预览、小 GIF 硬编、1×1 GIF、进度估算等 | Round-2 |
| Round-1 ISSUES 全部 P1/P2/主要 P3 | 修复后 `make test` 10/10、lint 7/7 | Round-1（`archive/round1-2/FIX_REPORT.md`） |

> **未入册、不再追溯**：Round-2 的 `R2-06`～`R2-11` 后续轮次未见复核记录；Round-3 的 P2/P3 明细大多已被 Round-4 的 review 100 条覆盖。**不再逐条搬进本表**——只有复发或用户再次遇到时才重新入册。
