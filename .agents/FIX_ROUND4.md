# FFChan Round-4 修复报告（`.agents/review` 100 条 + `round3/HANDOFF` P0/P1）

> 修复时间：2026-12-03 21:30 – 22:45（Asia/Shanghai）
> 基线：工作树 `04c7da3` + 约 8000 行未提交改动（**未 revert、未 commit**，保持用户当前工作基线）
> 结论：`build/`（MinSizeRel）构建成功；**ctest 20/20 全绿**；**lint 7/7 通过、0 findings**；离屏冒烟 `EXIT=124`；`build/src/FFChan` 2.47 MiB（2,590,960 B）。
> 本轮由 5 个并行修复流按文件写域拆分完成，Lead 负责 ZIP 基建、集成构建、全量测试与文档收口。

---

## 0. 一句话结论

`.agents/review` 的 **1 个 P0 + 20 个 P1 全部修复**（其中 2 条由设计层换实现解决），P2/P3 修复约 90%；`round3/HANDOFF` 的 P0 与全部 P1 修复（仅 D9 改为预算上限而非流式）。ZIP 解析按用户决定换成 vendored miniz，去掉了自研 inflate 的整类越界风险。剩余未做项集中在**必须由用户拍板的产品决策**（`HANDOFF.md` §5 U-01…U-17）与 3 条明确记录的技术债。

---

## 1. ZIP：按用户决定改用成熟库（vendored miniz 3.0.2）

用户 2026-12-03 21:40 决定：**可以用轮子，只要不显著增加构建难度与体积**。

| 项 | 结果 |
|---|---|
| 选型 | **miniz 3.0.2**（MIT，RAD Game Tools / Rich Geldreich） |
| 位置 | `third_party/miniz/`（9 个上游文件 + `LICENSE` + `README.md`） |
| 集成 | `src/CMakeLists.txt` 把 4 个 `.c` 编进 `ffchan_core`；根 CMake `enable_language(C)`；`-DMINIZ_NO_STDIO`（只允许内存 API） |
| 构建/离线 | **不新增系统依赖、不新增 configure 期网络**，`OFFLINE=1` 不变；Windows x64/ARM64 静态编译 |
| 体积 | 目标文件合计 ~118 KB（strip/LTO 后约 1 个数量级更小）；`build/src/FFChan` 2.47 MiB（Round-3 基线 2.34 MiB，+~130 KB，含本轮全部其他改动） |
| 许可证 | MIT，兼容本项目 MIT；`third_party/miniz/LICENSE` 随仓库分发 |
| 适配层 | `ZipMini` 公共 API 不变；`DocumentService` 6 处调用零改动 |

实现要点（`src/core/ZipMini.h`）：

- **P0 根治**：删除自研 inflate/deflate/CRC/UTF-8 名逻辑，改走 `mz_zip_reader_init_mem` → `file_stat` → `extract_to_heap` → `mz_zip_end`；miniz 负责中央目录/本地头校验、zip64、CRC32 校验、UTF-8 名标志。
- **业务预算保留**：条目数 ≤10000、归档 ≤1 GiB、单条目解压 ≤64 MiB、总解压 ≤256 MiB、deflate 压缩比 ≤1000:1（+64 KiB 余量）；任何越界 **fail closed**。
- **Windows 路径安全**：文件字节由 `QFile` 读写，绝不走 miniz 的 `fopen`（`MINIZ_NO_STDIO` 直接禁掉）。
- **写入原子化**：`mz_zip_writer_init_heap` → `add_mem` → `finalize_heap_archive` → `QSaveFile::commit()`；失败不破坏既有目标。
- **测试**：新增 `tests/unit/tst_zipmini.cpp`（15 例），覆盖声明尺寸 `0xFFFFFFFF`/`0x80000000`/`0x7FFFFFFF`/2 GiB、坏 CRC、坏本地头、截断 EOCD、压缩比炸弹、写入失败保留原目标、非 ASCII 条目名往返。P0 证据中「伪造 `uncompressed size=0xFFFFFFFF` 崩溃」现在稳定返回失败。

---

## 2. `.agents/review` 逐条结果

### 2.1 docs.md（DocumentService / ZipMini / ImageService，30 条）

| ID | 状态 | 修复要点 |
|---|---|---|
| D1 (P0) | ✅ | ZipMini 换 miniz + 预算；畸形归档不再越界写 |
| D2 | ✅ | 总量/条目数/压缩比预算，archive ≤1 GiB |
| D3 | ✅ | xlsx 列号 qint64 饱和到 16384、行号 ≤1048576、收集行数上限，主线程不再长循环 |
| D4 | ✅ | LibreOffice 每次调用独立 `-env:UserInstallation`，`--norestore/--nolockcheck/--nofirststartwizard` |
| D5 | ✅ | 富预览改用专属 1 线程池 + `QPointer` + 析构 `waitForDone`，退出 UAF 消除 |
| D6 | ✅ | 文档各引擎统一「同目录 staging → 类型校验 → rename」；旧目标只在验证通过后替换 |
| D7 | ✅ | 安装/转换进程接 `errorOccurred`，失败清理 `m_installProc`、`installFinished(false)` |
| D8 | ✅ | 动图解码 512 MB 保留帧预算（`FFCHAN_ANIM_FRAME_BUDGET_MB` 可测），超限截断并给 warning |
| D9 | ⚠️ 部分 | PDF→图片改为渲染前像素预算 + 100 MP 硬上限与明确报错；仍是内存内拼图，未做逐页流式落盘 |
| D10 | ✅ | RTF `\ansicpg` + `\'hh` 解码（GB18030/Big5/Shift_JIS/EUC-KR/windows-1252），`\uN`；rtf 移出 pandocFriendly |
| D11 | ✅ | xlsx 读取全部工作表（csv 合并、html/md 分节、json/yaml 分表） |
| D12 | ✅ | docx/pptx/xlsx/odf/xps/epub 全部 XML 循环检查 `hasError()`，畸形文档不再「静默成功」 |
| D13 | ✅ | EPUB/HTML 片段白名单清洗（去 script/iframe/object/on* /javascript: 等） |
| D14 | ✅ | 预览临时文件迁入会话级 `QTemporaryDir`，旧 `ffchan_pdf_preview_*` 不再产生 |
| D15 | ✅ | 文本类整文件读取 64 MiB 上限并报错 |
| D16 | ✅ | 输出校验魔数/最小尺寸/可解析，0 字节/垃圾内容不再判成功 |
| D17 | ✅ | 长图拼接像素预算 + `isNull` 检查 + 明确错误 |
| D18 | ✅ | 构造期只探 LO/Pandoc；Wine 注册表扫描与 pywpsrpc 探针延迟到启动后单次检测 |
| D19 | ✅ | 安装脚本 shell 单引号转义 + 变量传入，路径不再拼接进 `sh -c` 字面量 |
| D20 | ✅ | 图片导出（ICO/FFmpeg/Qt 各编码器）同目录临时文件 + 原子 rename，失败清理并报错 |
| D21 | ✅ | 抠图逐笔 bbox + seen 数组、扫描线 flood fill、可分离 O(w·h) 模糊（与原输出逐像素一致） |
| D22 | ✅ | 分配上限只设一次（线程安全 static）+ 解码前 160 MP 预算（保留 12000² 夹具） |
| D23 | ✅ | `loadImage` 解码到局部后原子提交，失败保留上一份一致状态 |
| D24 | ✅ | docx/xlsx 写入过滤 XML 非法控制字符 |
| D25 | ✅ | CSV/JSON 往返边界（最宽行列、引号/换行）修正 |
| D26 | ✅ | 删除 `tryNativeConvert` 重复不可达分支 |
| D27 | ✅ | ZIP 写入 UTF-8 名标志 + 写失败检查 + QSaveFile 原子提交 |
| D28 | ✅ | WebP 回退 `waitForStarted` + 半写文件清理 |
| D29 | ✅ | 手动引擎路径要求 `isFile()` + 可执行（目录不再显示「已就绪」） |
| D30 | ✅ | 导出 API 自校验目标尺寸（100 MP，超限明确拒绝） |

### 2.2 media.md（FFmpegService / AudioPreviewEngine，28 条）

| ID | 状态 | 修复要点 |
|---|---|---|
| M-01 | ✅ | 所有 `mxf` 输出强制 `-ar 48000`；44.1 kHz 源回归通过 |
| M-02 | ✅（原为误报） | 静态审阅误报，未改 |
| M-03 | ✅ | 字幕路径按 filtergraph 规则转义 `\` `:` `'`；含撇号/控制字符时复制到安全临时文件并缓存、析构清理 |
| M-04 | ✅ | poster/proxy/preview 进程接 `errorOccurred`，`busy=false`、清理、失败信号，stderr 4 KiB 环缓冲作为失败原因 |
| M-05 | ✅ | burn + copy 按容器选软件编码器（webm→libvpx-vp9、ogv→libtheora、m1v→mpeg1video、amv→amv、rm→rv10、wmv→wmv2、mpg→mpeg2video），带可用性回退 |
| M-06 | ✅ | 软字幕输入独立 `-ss`；烧录用 `setpts` 偏移；均有像素/包 PTS 回归 |
| M-07 | ✅（原为误报） | 未改 |
| M-08 | ⏸ 待用户 | Sidecar「入队即写」属 U-01（用户要求移除 sidecar 模式）决策项 |
| M-09 | ✅ | 批量 `buildBatchArgsForEntry()` 补齐 subtitle*/HLS 参数（QML 侧） |
| M-10 | ✅ | DNxHR profile 按像素格式：yuv422p10le→hqx、444→444、其余→hq；真实 444 10-bit 出片验证 |
| M-11 | ✅ | MXF 视频列表移除 vc2 |
| M-12 | ✅ | 自定义 ffmpeg 路径校验（存在/文件/可执行/`-version` 探针，按路径+size+mtime 缓存），失效回退 PATH |
| M-13 | ⏸ 未做 | probeMedia/refreshVersion 仍在 GUI 线程同步跑（启动/切路径卡顿），留待异步化重构 |
| M-14 | ✅ | 越界 crop 钳制到源尺寸；显式 subsampled pixfmt / yuv420 系 / 非 VAAPI 硬编时偶数对齐；VAAPI 行为不变 |
| M-15/16/17 | ✅ | 音频格式协商（48k/2ch/Int16 → 设备首选 → 校验回退，u8/s16le/s32le/f32le 端序正确）；`liveMixError` 信号接通；`QAudioSink` StoppedState → 失败停表；5 s 泵停看门狗 |
| M-18 | ✅ | 复制命令 POSIX 单引号 / Windows 双引号转义，`sh` 往返测试（含 `$(...)`、反引号、CJK） |
| M-19 | ✅ | `-version` 失败清空能力缓存并通知 |
| M-20 | ✅ | 空能力缓存只放行 copy/none，不再退回全量列表 |
| M-21 | ✅ | APV 探测与编码改用 `yuv422p10le` |
| M-22 | ✅（Round-3 已修） | 未改 |
| M-23 | ✅ | proxy/preview stderr 持续消费 |
| M-24 | ✅ | 批量抽帧 prefix 净化（`%`/分隔符/控制符/`..`/前导点）并校验模板在输出目录内 |
| M-25 | ✅ | 日志截断按 UTF-8 边界（40k emoji 回归） |
| M-26 | ✅ | 探测 `-filters` 得 `subtitleBurnAvailable`；缺 libass 时 burn 自动降级 soft→none，UI 显示提示 |
| M-27 | ⏸ 未做 | 预览着色器与导出滤镜顺序的像素级一致性仍未对齐（需要渲染管线对比测试） |
| M-28 | ✅ | `hwaccel=none` 真正禁用，不再等同 auto |

### 2.3 infra.md（TaskQueueManager / Settings / Loader / AppPaths / Sysfetch / ThemeManager，24 条）

| ID | 状态 | 修复要点 |
|---|---|---|
| P1-1 | ✅ | 设置对象 + YAML 写入由 `QRecursiveMutex` 串行化；媒体任务入队时快照 ffmpeg 路径，worker 不再读全局 QSettings |
| P1-2 | ✅ | DocumentService 引擎成员由 `m_engineMutex` 保护（getter / detectEngines 提交 / convertDocument 快照）；富预览池 QPointer + 析构等待 |
| P1-3 | ✅ | 入队记录目标「运行前状态」；单文件媒体输出写同目录临时文件，成功后原子 rename；失败/取消只删本次临时文件 |
| P1-4 | ✅ | `output == input`（规范化、Windows 大小写不敏感）入队即拒绝为可见失败行，源文件不动 |
| P1-5 | ✅ | `outputIsDirectory(id)`；`Sysfetch::deleteFile(目录)` 返回 false 拒绝整目录进回收站；QML 隐藏该按钮 |
| P1-6 | ✅ | 旧版 `config.yaml`/`history.json` 仅在含 FFChan 标记/结构时迁移；只选可写目录；目录同名文件不再误判 |
| P1-7 | ✅ | YAML 改 `QFile` 读字节 + `YAML::Load(std::string)`，保存 `QSaveFile` UTF-8；非 ASCII 路径往返测试 |
| P2-1 | ✅ | 媒体并发槽位仅媒体任务占用；image/doc 单线程池串行且状态真实；`canPause/canCancel/taskCategory` 暴露给 QML |
| P2-2 | ✅ | `setMaxConcurrency` 改 `Q_INVOKABLE`（1..8 clamp）；同路径排队任务冲突检测 + 候选名预留 |
| P2-3 | ✅ | `QSaveFile` 原子写 + commit 校验；损坏配置备份 `.bad-<ts>` 后重建默认 |
| P2-4 | ✅ | 加载前清空 QSettings，YAML 为唯一真源；全局对象泄漏修复（`qAddPostRoutine`） |
| P2-5 | ✅ | 类型化读取 `getSettingBool/Int`；布尔规范化；并发 1..8、主题/语言白名单校验 |
| P2-6 | ⚠️ 部分 | 队列析构先停定时器/杀子进程/等待池（带告警）；ImageService/DocumentService 内部长等待仍不可中断 |
| P2-7 | ✅ | 历史 ≤200 行 / ≤2 MB 日志 / 每任务 8 KB；`tasks()` 不再逐 tick 拷贝整段日志 |
| P2-8 | ✅ | 历史解析校验、损坏文件备份后才重写、加载期不自动保存 |
| P2-9 | ✅ | 正常退出（NormalExit/0）优先于迟到取消；已完成任务不会被标取消或删成品 |
| P3-1 | ✅ | `QSettings`/`Sysfetch` 全局对象释放 |
| P3-2 | ✅ | `cpuPriority` 持久化 + 白名单；未知 category/status 归为 failed/可重试 |
| P3-3 | ✅ | 日志按 UTF-8 字节截断；stderr 跨 chunk 增量 `QStringDecoder`；`taskLogTail` 不劈代理对 |
| P3-4 | ✅ | 关闭覆盖提示时释放磁盘冲突任务（同队列重复冲突保留） |
| P3-5 | ✅ | 候选名预留，不再重复 `X (1)` |
| P3-6 | ✅ | 引擎对象先于服务析构（UAF 修复）；删除死代码；单实例对话框注册 appVersion/sysfetch |
| P3-7 | ⚠️ 部分 | `verifyFFmpeg` 按路径+size+mtime 缓存；其余 UI 线程探针未下沉 |
| P3-8 | ✅ | `AppPaths` 健壮性（相对路径归一化、mkpath 失败告警回退、目录同名不误判） |
| FEAT3-06 | ✅ | 单实例锁按 `AppPaths::dataDirectory()` 哈希隔离（不同 `FFCHAN_CONFIG_DIR` 可并行）；`QLocalServer` 激活已有窗口，失败回退提示对话框（需两进程人工验证） |

### 2.4 ui.md（QML 界面层，18 条）

| ID | 状态 | 修复要点 |
|---|---|---|
| P1-1 | ✅ | 删除重复的 `sequence: "Space"`；保留带 `cursorPosition` 守卫的那份，并在聚焦 PillButton 时让位；回归测试断言唯一 Space 快捷键 |
| P2-1 | ✅ | image/doc 任务按 `canPause/canCancel` 隐藏死按钮；目录输出隐藏垃圾桶 |
| P2-2 | ✅ | 直接调用 Q_INVOKABLE `setMaxConcurrency()`，不再 TypeError |
| P2-3 | ✅ | 日志按钮用 `taskLogTail(id,1)` 700 ms 轻量轮询；展开日志 4 Hz `taskLogTail(id,8192)` |
| P2-4 | ✅ | `pendingResumeMs`：切硬解后首帧回到原播放位置 |
| P2-5 | ✅ | 「返回原片」同样恢复播放位置，仅真正换片才归零 |
| P2-6 | ✅（Round-3 已修） | 未改 |
| P2-7 | ✅ | 起止时间钳制（负数/超时长/start≥end），`DoubleValidator`，入队阻断并本地化报错 |
| P2-8 | ✅ | 批量删除到剩 1 个时用 `preserveParams=true` 重载，参数与 dirty 保留 |
| P2-9 | ✅ | 棋盘 Canvas 迁到视口层并裁剪到图像矩形，16× 缩放不再按图片尺寸分配 |
| P2-10 | ⚠️ 部分 | 90 ms 防抖 + loading pill + 解析缓存；`previewDocument()` 仍同步，需 C++ 异步 API |
| P2-11 | ✅ | CodeShot 输入统一 120 ms 防抖高亮 |
| P2-12 | ✅ | 图片批量实际串行；内存预算由 ImageService（D8/D21）兜底 |
| P3-1 | ✅ | 并行数下拉 1..8 与后端一致 |
| P3-2 | ✅ | 命名规则恢复默认同时回写两个输入框 |
| P3-3 | ✅ | PillButton/侧边导航 `activeFocusOnTab`、Space/Enter 激活、Accessible 角色/名称、焦点环 |
| P3-4 | ✅ | 预设编码器缺失时回退默认编码器并显示 validationError，不再静默选第 0 项 |
| P3-5 | ✅ | 容器/编码器/码率/CRF/帧率/分辨率/像素格式/HLS/字幕/线程均置脏；新文件加载清脏，替换/拖入弹确认 |
| UI3-01 | ✅ | QML 硬编码中文全部迁移 i18n（~90 新键，仅语言原名胜保留）；C++ 中「（硬件）」改为中性 `· HW` |
| 拖入清空参数 | ✅ | `loadInputFile(preserveParams=false)` 补齐容器/编码器/码率/HLS/字幕等全部参数重置 |

---

## 3. `round3/HANDOFF` P0 / P1 结果

| ID | 状态 | 备注 |
|---|---|---|
| R3-P0-01 ZipMini | ✅ | 换 miniz（见 §1） |
| R3-P1-01 Markdown `<…>` 剥离 | ✅ | 围栏/行内代码占位保护 + HTML 白名单 |
| R3-P1-02 OOXML 前缀属性 | ✅ | 按 localName 匹配，`w:val`/`r:embed` 生效；带/不带前缀双测 |
| R3-P1-03 GBK RTF | ✅ | `\ansicpg` 解码；rtf 移出 pandocFriendly |
| R3-P1-04 引擎「存在即成功」 | ✅ | staging + 校验 + 原子发布 |
| R3-P1-05 LO profile/超时/表格结尾 | ✅ | 独占 profile、超时 kill、docx 尾补 `w:p`、txt 目标 native 优先 |
| R3-P1-06 Pandoc 外部资源 | ✅ | `--extract-media` + `--resource-path` |
| R3-P1-07 docx→pdf 无提示 | ✅ | pdf 目标计入 `missingEngineFor` 的 office 提示 |
| R3-P1-08 引擎进程生命周期 | ✅ | errorOccurred + 超时 kill + 退出码日志 |
| R3-P1-09 富预览 UAF | ✅ | 专属池 + QPointer + 析构等待 |
| R3-P1-10 动图/长 PDF 内存 | ✅/⚠️ | 动图预算已加；PDF 为 100 MP 上限（D9 同上） |
| R3-P1-11 字幕路径转义 | ✅ | |
| R3-P1-12 burn + copy 容器不兼容 | ✅ | 容器兼容编码器自动选择 |
| R3-P1-13 MXF 44.1 kHz | ✅ | 强制 48 kHz |
| R3-P1-14 代理进程无 errorOccurred | ✅ | |
| R3-P1-15 RV10/RV20 | ✅ | 码率联动：≤2000k 1280×720，>2000k（含默认 4000k）960×544 |
| R3-P1-16 重复 Space | ✅ | |
| R3-P1-17 失败清理删用户文件 | ✅ | 运行前快照 + 临时文件 |
| R3-P1-18 output == input | ✅ | 入队拒绝 |
| R3-P1-19 批量目录进回收站 | ✅ | C++ 拒绝 + QML 隐藏 |
| R3-P1-20 Windows 非 ASCII YAML | ✅ | 代码路径已修（Windows 真机仍待 CI 覆盖） |
| R3-P1-21 服务线程安全 | ✅ | DocumentService 互斥 + 快照；设置侧独立互斥 |

---

## 4. 未完成 / 需用户决定（明确记录，不静默）

1. **U-01…U-17 产品决策项**（`round3/HANDOFF.md` §5）：字幕 sidecar 模式去留（M-08）、字幕字号/字体/双语/样式、CodeShot 字体选择、引擎优先级策略、APV 输出、RV 上限策略、PDF→Word 定位、并发范围、单实例细节、批量命名、UX 反馈清单、ZIP 换库（**本轮已按用户决定完成**）。这些是需求取舍，未自行实现。
2. **M-13**：`probeMedia/refreshVersion` 仍在 GUI 线程同步执行（启动/切换路径可能卡顿）。下沉需要异步 API + QML loading 状态，属独立重构。
3. **M-27**：预览着色器与导出滤镜的像素级一致性未验证/未对齐。
4. **D9 / P2-6 / P3-7** 为「部分」：PDF 长图为预算上限而非流式；服务内部长等待不可中断；少数 UI 线程探针仍同步。
5. **P2-10**：文档预览仍同步，QML 已防抖/加 loading，真正修复需 C++ 异步预览 API。
6. **Windows 真机验证**：YAML 非 ASCII、AMF/QSV、单实例激活、路径转义、COM/WPS 分支需 Windows CI/真机（本机仅 Linux）。
7. **`.clang-format`**：已新增与 lint 一致的最小配置；**未**对全仓库做格式化（会产生数千行噪音 diff，建议单独 formatting-only 提交）。

---

## 5. 验证记录（本轮实际执行）

| 检查 | 命令 | 结果 |
|---|---|---|
| 发布构建 | `TMPDIR=/media/Coding/.ffchan-tmp make OFFLINE=1` | ✅ `build/src/FFChan` 2.47 MiB（MinSizeRel + LTO） |
| 离屏冒烟 | `env -u DISPLAY -u XAUTHORITY -u DBUS_SESSION_BUS_ADDRESS QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan` | ✅ `EXIT=124`，stderr 0 行 |
| 测试构建 | `TMPDIR=/media/Coding/.ffchan-tmp tools/test/build_tests.sh` | ✅ 0 错误 |
| 全量 ctest | `TMPDIR=/media/Coding/.ffchan-tmp ctest --test-dir build-tests -j6` | ✅ **20/20 通过**（17 unit + 1 gui + 1 e2e + fixtures，284.9 s） |
| 严格 lint | `python3 tools/lint/run_lint.py --all --jobs 12` | ✅ **7/7 段通过、0 findings**（format 段仍为 15 个文件的非阻断漂移，见 §5.1） |
| i18n | AGENTS.md §3 脚本 | ✅ 635 键，en/zh 一致，引用齐全 |
| ZIP 专项 | `ctest -R tst_zipmini` | ✅ 15/15 |

关键单测规模：`tst_ffmpeg_service` 139+1skip、`tst_hw_params` 76、`tst_image_service` 80、`tst_document_service` 53+1skip、`tst_codeshot` 22、`tst_qml_smoke` 23、`tst_task_queue` 18、`tst_app_paths` 15、`tst_core_utils` 18、`tst_zipmini` 15。

### 5.1 lint 实测

```
[PASS] qml         26 QML files parsed cleanly
[PASS] i18n        635 keys, 594 referenced by QML
[PASS] qrc         29 resources, 26 QML files
[PASS] shell       7 scripts
[PASS] cpp:warnings      15 translation units clean
[PASS] cpp:clang-tidy    15 translation units clean
[PASS] format      15 file(s) would be reformatted (non-blocking)
7 checks, 0 failed, 0 finding(s)
```

- 本轮 4 个 C++ 修复流新引入的 20 条 clang-tidy finding 已全部清零（`std::move`、signed bitwise、dead store、branch clone、throwing static init、no-automatic-move）。
- `format` 段按仓库既有策略「仅报告」：新增 `.clang-format`（与 lint 内联风格一致）供 IDE/后续格式化提交使用，本轮**没有**对全仓库做格式化，避免数千行噪音 diff 与并发冲突。
- 顺带：`.gitignore` 增加 `xvfb.pid`（review OVERVIEW §5 仓库卫生项）。

---

## 6. 复现与证据

- ZIP：`tests/unit/tst_zipmini.cpp`（伪造中央目录/坏 CRC/炸弹/往返）。
- 引擎原子写：`tests/unit/tst_document_service.cpp` 新增 12 个回归（假 pandoc/soffice 写垃圾、预置 SENTINEL 目标、LO 隔离 profile、GBK RTF、OOXML 前缀属性、多工作表、EPUB 清洗等）。
- 媒体：`tests/unit/tst_ffmpeg_service.cpp` / `tst_hw_params.cpp` / `tst_retro_extreme.cpp`（路径转义、MXF 48k、burn+copy、trim 字幕偏移、RV 码率联动、1×1 对齐边界）。
- 队列：`tests/unit/tst_task_queue.cpp`（output==input、预存输出保护、目录输出拒绝、临时文件 rename、取消/完成竞态）。
- 图片/CodeShot：`tests/unit/tst_image_service.cpp` / `tst_codeshot.cpp`（原子导出、帧预算、像素预算、CSS/TOML/CMake 词法、长文件画布）。
- GUI：`tests/gui/tst_qml_smoke.cpp`（Space 唯一性、trim 拦截、批量删除保参、CodeShot 画布回写等 4 个新回归）。

---

## 7. 交付说明

- **构建目录**：`build/`（MinSizeRel + LTO），产物 `build/src/FFChan`，2,590,960 字节。
- **测试目录**：`build-tests/`（Debug + ccache）。
- **未提交**：本轮所有改动仍在工作树（`git status` 74 项），未 commit、未 revert 用户改动。
- **新增依赖**：仅 vendored `third_party/miniz`（MIT，无系统依赖、无 configure 期网络）。

---

## 8. 追加修复（2026-12-03 23:10）：代码文件拖入 → 代码截图

**问题**：把代码文件（`.py` / `.cpp` / `.js` 等）拖进窗口不会生成截图，而是落到「媒体工作台」并加载失败。

**根因**：`qml/MainWindow.qml` 的 `routeDroppedFile()/routeDroppedFiles()` 只识别媒体/图片/文档三类，没有任何代码文件分支；`CodeShotPage` 也只提供弹出文件对话框的 `openCodeFile()`，没有可被路由复用的按路径加载入口。

**修复**：
- `CodeShotService` 新增 `Q_INVOKABLE bool isCodeFile(path)`：只要 `languageForPath()` 命中词法器（不是 `plain`）即为代码文件。
- `CodeShotPage.qml` 拆出 `openCodePath(path)`（对话框与拖入共用，返回是否成功），`openCodeFile()` 仅负责选文件。
- `MainWindow.qml`：新增 `openInCodeShot(path)`；单文件/多文件拖入都增加代码分类，并**在文档分支之前**判断——Markdown/HTML/XML/JSON/YAML 等「既是办公文档又能代码高亮」的格式按用户要求优先进入代码截图 UI；`confirmThenLoad` 增加 `codeshot` 页面状态，替换已打开文件时仍弹确认。
- `HomePage` 的「智能拖放」文件对话框过滤器补齐代码扩展名（不影响全局拖放）。
- 回归：`tst_codeshot::isCodeFileDetectsDualPurposeFormats`（纯代码/双用途/文档媒体未知三类）与 `tst_qml_smoke::routeDroppedCodeFile_opensCodeShotPage`（拖 `.py` → tab 3；拖 `.md` → tab 3；拖 `.csv` → 仍进文档页）。

**验证**：`ctest` 20/20（298.8 s）、`lint --strict-format` 7/7、`build/src/FFChan` 离屏冒烟 `EXIT=124`。
