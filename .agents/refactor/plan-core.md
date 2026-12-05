# FFChan core/app 模块「行为完全不变」拆解方案

> 范围：`src/core/TaskQueueManager.cpp/.h`、`src/services/LinuxFFmpegSetup.cpp/.h`、`src/core/Sysfetch.cpp/.h`、
> `src/app/Settings.cpp/.h`、`src/app/SettingsBridge.cpp/.h`、`src/core/ToolOutputCleanup.h`。
> 约束：只读不改；本文件是唯一产出。所有行号基于当前工作树实测（`wc -l` + `grep -n` 校验）。
> 目标：**外部行为、QML/测试可见符号、文件格式、信号顺序、错误文案全部不变**，仅调整翻译单元（TU）边界。

## 0. 结论先行

1. **第一阶段不做任何头文件改名、不做任何函数签名变更**，只把 4 个大 `.cpp` 的成员函数实现按职责搬到新 `.cpp`。
   C++ 允许同一个类的成员函数定义分散在多个 TU（`TaskQueueManager::foo()`、`LinuxFFmpegSetup::bar()`、
   `Sysfetch::baz()`），因此这一步是**可证明的行为不变**（无 ODR 问题、无 moc 变化、无 include 变化）。
2. 只有在**第二阶段**才把「只依赖参数」的函数提升为自由函数（`QueueNaming`、`PathUtils`、`SetupSources`、
   `SettingsSchema`），并且每个提取都单独一个 commit + 单测守护。
3. **公开头文件路径冻结**（`core/TaskQueueManager.h`、`services/LinuxFFmpegSetup.h`、`core/Sysfetch.h`、
   `app/Settings.h`、`app/SettingsBridge.h`、`core/ToolOutputCleanup.h`），因为测试与 QML 直接按这些路径 `#include`
   （见 §4），改名会破坏 40+ 处 `#include` 点（`grep -rn` 实测 42 行）。
4. `src/CMakeLists.txt` 的 `FFCHAN_CORE_SOURCES` 是**显式列表、无 glob**（`src/CMakeLists.txt:1-31`），
   每个新增 `.cpp/.h` 必须在同一 commit 内登记；`tests/CMakeLists.txt` 用 `file(GLOB ... CONFIGURE_DEPENDS)`
   （`tests/CMakeLists.txt:46-47` 为 unit、`80-81` 为 gui），测试侧无需改动。
5. 现状里有两处**必须原样保留的历史 quirk**（一旦"顺手修好"就是行为变更）：
   - `TaskQueueManager::loadHistory()` 第 281 行用 JSON 里的 `message` 覆盖了第 267/277 行刚写入的提示文案；
   - 安装状态机在三条路径上用了**不同的状态字符串**（`startPackageInstall` 用 `error`/`done`，
     便携/ winget 用 `failed`/`success`），QML 依赖这些字面量。
6. 任务描述里提到的 "venv/pywpsrpc 混杂在 LinuxFFmpegSetup" **与实际代码不符**：venv / pywpsrpc 的安装逻辑在
   `services/DocumentService.cpp:2980-3260` 与 `qml/components/DocEngineWizardDialog.qml`；
   `LinuxFFmpegSetup.cpp` 里只有 distro 检测、包管理器命令、便携二进制下载、winget 三条轨道。详见 §3.3。

### 目标文件规模总览（全部 < 600 行）

| 目标文件 | 预计行数 | 来源行号 | 方式 |
|---|---|---:|---|---|
| `src/core/TaskQueueManager.cpp`（保留，收缩为调度核心） | ~385 | 1-35, 39-120, 702-775, 875-988, 990-1038, 1123-1148 | 纯移动出其余 4 块 |
| `src/core/queue/QueueApi.cpp` | ~300 | 574-758, 777-873 | 纯移动 |
| `src/core/queue/QueueOutput.cpp` | ~355 | 299-572, 1275-1336 | 纯移动 |
| `src/core/queue/QueueJobs.cpp` | ~475 | 1040-1121, 1150-1273, 1338-1584 | 纯移动 |
| `src/core/queue/QueueHistory.cpp` | ~200 | 21-27, 122-297 | 纯移动 |
| `src/services/linuxsetup/SetupSources.cpp` | ~110 | 30-67, 359-422 | 纯移动 |
| `src/services/linuxsetup/SetupDistro.cpp` | ~210 | 153-349 | 纯移动（保留 `#if Q_OS_LINUX`） |
| `src/services/linuxsetup/SetupDetect.cpp` | ~205 | 71-147, 600-703, 788-796 | 纯移动 |
| `src/services/linuxsetup/SetupDownloadLinux.cpp` | ~130 | 783-786, 798-904 | 纯移动 |
| `src/services/linuxsetup/SetupDownloadWindows.cpp` | ~250 | 504-584, 910-1064 | 纯移动 |
| `src/services/linuxsetup/SetupWinget.cpp` | ~285 | 424-502, 1068-1262 | 纯移动 |
| `src/services/linuxsetup/SetupInstall.cpp` | ~180 | 593-598, 705-781, 1264-1346 | 纯移动 |
| `src/core/Sysfetch.cpp`（保留，收缩为对话框 + 文件操作） | ~200 | 1-28, 410-458, 654-706, 730-799 | 纯移动出其余 4 块 |
| `src/core/sysfetch/OutputNaming.cpp` | ~100 | 564-652, 710-728 | 纯移动 |
| `src/core/sysfetch/FFmpegDiscovery.cpp` | ~175 | 30-47, 259-408 | 纯移动 |
| `src/core/sysfetch/SystemAppearance.cpp` | ~285 | 49-257, 460-523 | 纯移动（保留 3 平台分支） |
| `src/core/PathUtils.h/.cpp` | 40 + 90 | 542-562, 525-540, 708（第二阶段提取） | 需内部头 |
| `src/app/settings/SettingsSchema.h/.cpp` | 45 + 95 | 32-141（第二阶段提取） | 需内部头 |
| `src/app/settings/SettingsYaml.cpp` | ~395 | 154-522 | 纯移动 |
| `src/app/Settings.cpp`（保留，收缩为全局存储） | ~130 | 24-28, 143-150, 524-638 | 纯移动 |
| `src/app/SettingsBridge.cpp` | 48（不变） | — | 不动 |
| `src/core/ToolOutputCleanup.h` | 108（不变） | — | 不动 |

---

## 1. 依赖与体量基线

| 文件 | 行数 | 直接依赖的 FFChan 模块 |
|---|---:|---|
| `core/TaskQueueManager.cpp` | 1586 | `services/FFmpegService.h`、`services/ImageService.h`、`services/DocumentService.h`（三者在 ctor/dispatchTask/finishJob 用到） |
| `core/TaskQueueManager.h` | 249 | 仅前向声明三个 service；`QProcess`/`QThreadPool`/`QTimer`/`QStringDecoder` |
| `services/LinuxFFmpegSetup.cpp` | 1348 | `app/Settings.h`（`setSetting`，2 处）、`core/AppPaths.h`（`dataDirectory`，4 处） |
| `services/LinuxFFmpegSetup.h` | 121 | 仅 Qt Core |
| `core/Sysfetch.cpp` | 799 | `app/Settings.h`（`getSetting`，4 处）、`core/AppPaths.h`（`appImageDirectory`，1 处） |
| `core/Sysfetch.h` | 73 | 仅 Qt |
| `app/Settings.cpp` | 638 | `core/AppPaths.h`（`configFilePath`）、`core/Sysfetch.h`（`getFFmpegPath`、`getSystemThemeColor`）、yaml-cpp |
| `app/Settings.h` | 35 | `QSettings` |
| `app/SettingsBridge.cpp/.h` | 48 / 34 | `app/Settings.h` |
| `core/ToolOutputCleanup.h` | 108 | header-only，`inline` 两函数 |

> 注意 **`Settings.cpp` 与 `Sysfetch.cpp` 互相 include 对方头文件**（`Settings.cpp:5`、`Sysfetch.cpp:2`）。
> 这是文件级循环、头文件级不循环（两个头都不 include 对方），所以现在能编译。
> 拆分时若让新的 `PathUtils.h` include `app/Settings.h`，就会形成真正的头文件环 —— **禁止**。

---

## 2. 逐文件结构地图

### 2.1 `src/core/TaskQueueManager.cpp`（1586 行）+ `.h`（249 行）

#### 2.1.1 头文件分块

| 行号 | 内容 | 职责 |
|---|---|---|
| 1-19 | includes | `QProcess`/`QThreadPool`/`QStringDecoder`/`<atomic>`/`<memory>` |
| 21 | `namespace FFChan` | — |
| 27-56 | `struct QueueTask` | 队列行数据：id/title/category/inputPath/outputPath/status/progress/duration/message/log/createdAt/ffmpegArgs/cpuPriority/payloadOpts/ffmpegBin/writePath/conflictReason/outputExistedBefore/outputSizeBefore/outputMtimeBefore |
| 58-247 | `class TaskQueueManager` | — |
| 60-73 | 15 个 `Q_PROPERTY` | QML 绑定面：tasks/activeCount/running/paused/runningTaskId/runningCount/maxConcurrency/runningProgress/currentProgress/runningStats/runningEta/logRevision/currentTitle/lastCompletedOutput |
| 76-77 | ctor/dtor | 注入三个 service 指针 |
| 79-92 | 只读 getter | tasks/activeCount/running/paused/runningTaskId/runningCount/maxConcurrency/currentProgress/runningStats/runningEta/logRevision/currentTitle/lastCompletedOutput |
| 93-96 | 日志读取 | `taskLog`、`taskLogTail`（避免逐 tick 全量拷贝） |
| 98-101 | 并发行轮询 | `taskProgress`/`taskStats`/`taskEta` |
| 103-112 | 能力查询 | `taskCategory`/`canPause`/`canCancel`/`outputIsDirectory` |
| 114-125 | 四个入队口 | FFmpeg / Image / ImageFfmpeg / Document |
| 127-132 | 生命周期控制 | pause/resume/cancel/remove/clearFinished/rerun |
| 134-137 | 历史 | `initHistory` / `setHistoryEnabled` / `historyEnabled` |
| 139-150 | 冲突 | setOverwriteWarnEnabled / resolveConflict / resolveAllConflicts / conflictCount / taskErrorMessage |
| 152-159 | 7 个 signal | tasksChanged / runningProgressChanged / logRevisionChanged / maxConcurrencyChanged / taskEnqueued / taskCompleted / conflictsResolved |
| 162-182 | `struct Job` | 一个并发槽：taskId/process/cancelRequested/paused/stdoutBuffer/stats/eta/lastFrame/lastOutSec/lastFps/lastSpeed/timer/placebo/pausedAccumMs/pauseStartMs/stderrDecoder |
| 184-188 | 索引辅助 | findTaskIndex / taskAt / jobFor / primaryJob / primaryTaskId |
| 190-204 | 输出安全辅助 | normalizePath / tailUtf8 / isDirectoryOutput / isSingleFileOutput / computeWritePath / resetOutputState / reserveOutputPath / releaseOutputPath / commitOutput / cleanupRunArtifacts / hasFileConflict / makeUniqueOutputPath / updateTaskOutputPath / scheduleNewTask |
| 206-221 | 历史与调度辅助 | scheduleSaveHistory / saveHistory / loadHistory / backupCorruptHistory / processNext / dispatchTask / updatePlaceboProgress / startProcess / finishJob / handleJobStdout / handleJobStderr / handleJobFinished / handleJobError / lastLogLines / setProcessSuspended / applyProcessPriority |
| 223-247 | 成员 | 三 service、m_tasks、m_nextId、m_jobs、m_maxConcurrency、m_lastCompletedOutput、m_logRevision、m_reservedPaths、m_scheduling、m_loadingHistory、m_historyPath、m_historyEnabled、m_overwriteWarnEnabled、m_saveTimer、m_placeboTimer、m_workerPool、m_shuttingDown |

> 头文件**不需要改动**即可完成第一阶段的 TU 拆分；只需要在第二阶段把 `QueueTask` 提到内部头时才动。

#### 2.1.2 实现文件逐块（行号 / 职责 / 状态依赖）

| 行号 | 符号 | 一句话职责 | 依赖 |
|---|---|---|---|
| 1-19 | includes | Qt + 三 service | — |
| 21-27 | 匿名 namespace 常量 | `kMaxHistoryTasks=200`、`kMaxHistoryLogBytes=2MiB`、`kMaxTaskLogBytes=8192` | 纯常量 |
| 29-35 | 平台 includes | Win: `windows.h`+`tlhelp32.h`；其他: `csignal`+`sys/resource.h` | `#ifdef` |
| 39-53 | ctor | 单线程 workerPool、400ms 防抖保存定时器、`tasksChanged→scheduleSaveHistory`、200ms placebo 定时器 | QObject 状态 |
| 55-88 | dtor | 先杀子进程再等 workerPool（`waitForDone(2000)` 循环告警）、最后存历史 | QObject 状态 + 平台 |
| 90-120 | `setProcessSuspended` | Win: 遍历线程 `SuspendThread`；POSIX: `kill(SIGSTOP/SIGCONT)` | 纯 pid + 平台 |
| 122-127 | `initHistory` | 记录路径/开关，启用则立即 load | 状态 |
| 129-134 | `scheduleSaveHistory` | `m_loadingHistory` 期间不保存（避免载入即重写） | 状态 |
| 136-148 | `setHistoryEnabled` | 打开即存盘；关闭则停定时器并删文件 | 状态 + 文件 I/O |
| 150-207 | `saveHistory` | 200 行上限 + 2MiB 日志预算（从新到旧分配）、未完成状态转 `cancelled`/`已中断`、`QSaveFile` 原子写、根对象 `{version:1,tasks:[...]}` | 状态 + 文件 I/O |
| 209-224 | `backupCorruptHistory` | 重命名/复制成 `.bad-yyyyMMdd-HHmmss`，全部失败则返回 false 保留原文件 | 文件 I/O |
| 226-297 | `loadHistory` | JSON 解析 → 类别/状态/优先级白名单校验 → 未完成转 cancelled → 追加到 `m_tasks` → `m_nextId` 推进 → `tasksChanged` | 状态 + 文件 I/O |
| 299-323 | `setOverwriteWarnEnabled` | 关闭告警时把 `file` 冲突放回 queued（`queue` 冲突保留） | 状态 + 信号 |
| 325-338 | `normalizePath` | 存在则 canonical，否则 cleanPath；**仅 Windows 转小写** | 纯参数 |
| 340-355 | `tailUtf8` | 按字节截尾，跳过 UTF-8 续字节 | 纯参数 |
| 357-369 | `isDirectoryOutput` | 目录，或 media 任务 `ffmpegArgs.last()!=outputPath`（批量抽帧） | 纯参数 |
| 371-387 | `isSingleFileOutput` | media / process-backed image 且非 HLS 后缀且末参数==输出 | 纯参数 |
| 389-398 | `computeWritePath` | 同目录 `.<base>.ffchan-tmp-<id>.<ext>` | 纯参数 |
| 400-406 | `resetOutputState` | 记录运行前 exists/size/mtime + 计算 writePath | 纯参数（改 task 字段） |
| 408-415 | `reserveOutputPath` | 引用计数 +1 | `m_reservedPaths` |
| 417-426 | `releaseOutputPath` | 引用计数 -1，归零擦除 | `m_reservedPaths` |
| 428-438 | `hasFileConflict` | 先看保留表（队列冲突），再看磁盘文件（仅 `overwriteWarn` 开启时） | `m_reservedPaths` + `m_overwriteWarnEnabled` |
| 440-458 | `makeUniqueOutputPath` | `name (i).ext` 递增 1..9999，同时避开磁盘与保留表 | `m_reservedPaths` |
| 460-468 | `updateTaskOutputPath` | 同步改 `ffmpegArgs.last()` 或 `payloadOpts["outputPath"]` 并重置输出状态 | 纯参数（改 task） |
| 470-516 | `resolveConflict` | 4 种动作：overwrite|continue / rename / reselect / 其他 no-op；`tasksChanged`+`processNext` | 状态 + 信号 |
| 518-563 | `resolveAllConflicts` | replace / rename / skip 批量；**一次** `tasksChanged` + `conflictsResolved(n)` + `processNext` | 状态 + 信号 |
| 565-572 | `conflictCount` | 统计 conflict 行 | 状态 |
| 574-577 | `taskErrorMessage` | 未截断 message | 状态 |
| 579-616 | `rerunTask` | 终态才可重跑；源文件缺失拒绝；重拍 ffmpeg 路径快照；重算冲突 | 状态 + 信号 |
| 618-637 | `tasks()` | **逆序**输出 QVariantMap，**故意不含 log** | 状态 |
| 639-642 | `taskCategory` | id→category | 状态 |
| 644-655 | `canPause` | 有 Job 看是否进程型；无 Job 看 queued/conflict | 状态 |
| 657-669 | `canCancel` | 有 Job 看 `!cancelRequested`；无 Job 看 queued/paused/conflict | 状态 |
| 671-674 | `outputIsDirectory` | 委派 `isDirectoryOutput` | 状态 |
| 676-691 | `taskLogTail` | 按 UTF-16 截尾并避开代理对 | 状态 |
| 693-700 | `activeCount` | queued/running/paused/conflict 计数 | 状态 |
| 702 | `jobFor` | map 查找 | 状态 |
| 704-708 | `primaryJob`/`primaryTaskId` | `m_jobs` 首元素（= 最早启动） | 状态 |
| 710-716 | `paused` | 任一 Job 暂停即为真 | 状态 |
| 718-723 | `runningTaskId`/`currentProgress` | 主行 id / 进度 | 状态 |
| 725-738 | `runningStats`/`runningEta`/`currentTitle` | 主行统计/ETA/标题 | 状态 |
| 740-758 | `taskAt`/`taskProgress`/`taskStats`/`taskEta` | 单行查询 | 状态 |
| 760-767 | `setMaxConcurrency` | `qBound(1,v,8)`，变化则发信号并 `processNext` | 状态 + 信号 |
| 769-775 | `findTaskIndex` | 线性查找 | 状态 |
| 777-816 | `scheduleNewTask` | 补 id/时间戳/ffmpegBin；**output==input 拒绝**（failed + `taskEnqueued` + `taskCompleted(false)`，不 processNext）；算冲突、保留、入表、发信号、`processNext` | 状态 + 信号 |
| 818-832 | `enqueueFFmpegTask` | args 空返回 -1；`m_nextId++` | 状态 |
| 834-844 | `enqueueImageTask` | payloadOpts = imageOpts | 状态 |
| 846-861 | `enqueueImageFfmpegTask` | 进程型图片任务，duration=0 | 状态 |
| 863-873 | `enqueueDocumentTask` | docOpts 入 payload | 状态 |
| 875-899 | `pauseTask` | 进程型 → 挂起；worker 型忽略；queued → paused | 状态 + 信号 + 平台 |
| 901-924 | `resumeTask` | 进程型恢复并累计暂停时长；否则回 queued + `processNext` | 状态 + 信号 + 平台 |
| 926-968 | `cancelTask` | 进程型：`cancelRequested`→（必要时先 resume）→`kill`；worker 型：立刻标 cancelled 等 `finishJob` 丢弃；queued 型：直接 cancelled + 释放保留 | 状态 + 信号 |
| 970-977 | `removeTask` | 有 Job 则拒绝；否则释放保留并移除 | 状态 + 信号 |
| 979-988 | `clearFinished` | 清除终态行并释放保留 | 状态 + 信号 |
| 990-1038 | `processNext` | `m_scheduling` 重入锁；媒体占 `m_maxConcurrency` 槽，图片/文档只占 1 个串行槽；建 Job、发信号、`dispatchTask` | 状态 + 信号 |
| 1040-1121 | `dispatchTask` | media→`startProcess`；image 有 args→`startProcess`，否则 workerPool + `captureExportSnapshot`；doc→workerPool + placebo 定时器；未知类型→failed | 状态 + 服务 + 线程 |
| 1123-1148 | `updatePlaceboProgress` | `0.2*(1-exp(-t/1.6))` 渐近 20%，无 placebo 时停表 | 状态 + 信号 |
| 1150-1205 | `startProcess` | 重置 Job 字段；`new QProcess(this)` + 4 个 connect；**把 `ffmpegArgs.last()` 换成 writePath**；前置 `-progress pipe:1 -nostats`；low/idle 在 `started` 后设优先级；日志首行 `> cmd` | 状态 + QProcess + 平台 |
| 1207-1273 | `finishJob` | cancel 优先；成功先 `commitOutput`；成功/取消/失败三分支（失败附 `lastLogLines(...,3)`）；释放保留；disconnect+`deleteLater`+`delete job`；发 3 个信号 + `processNext` | 状态 + 信号 + QProcess |
| 1275-1314 | `commitOutput` | writePath 空直接成功；临时文件不存在/空→失败；`rename`→（Windows 回退：删旧再 rename）→`copy` 兜底 | 文件 I/O |
| 1316-1336 | `cleanupRunArtifacts` | 先删自己的 writePath；否则只删本次新建的最终文件，目录/多文件/运行前已存在的文件一律不动 | 文件 I/O + 纯参数 |
| 1338-1352 | `applyProcessPriority` | Win: `SetPriorityClass`(idle/below normal)；POSIX: `setpriority`(19/10) | 平台 |
| 1354-1357 | `taskLog` | 全量日志 | 状态 |
| 1359-1370 | **`static double parseHmsToSec`** | `HH:MM:SS[.xx]` → 秒；非法 -1 | **TU 内 static** |
| 1372-1490 | `handleJobStdout` | 逐行解析 `frame=/fps=/speed=/out_time_us=/out_time_ms=/out_time=/progress=`；拼 stats（` · ` 分隔）；ETA 优先用 speed，其次用进度速率；`progress=end`→1.0；进度**严格单调**（`>progress+0.0005`）；只有主行才发 `runningProgressChanged` | 状态 + 信号 |
| 1492-1524 | `handleJobStderr` | 增量 UTF-8 解码（`stderrDecoder`）避免半个字符变 U+FFFD；日志超 16KB 截尾；duration 缺失时用 `Duration: HH:MM:SS.xx` 兜底；每次 `++m_logRevision` + `logRevisionChanged` | 状态 + 信号 |
| 1526-1538 | `lastLogLines` | 取尾部 N 行，跳过空行与 `> ` 开头的命令行 | 纯参数（静态成员） |
| 1540-1571 | `handleJobFinished` | 正常退出 0 → 成功（**成功优先于迟到的取消**）；`cancelRequested`→cancelled；否则拼 `FFmpeg 执行失败（退出码 N）` + 6 行 stderr | 状态 + 信号 |
| 1573-1584 | `handleJobError` | 只处理 `FailedToStart`；kill 引发的 Crashed 交给 finished | 状态 + 信号 |
| 1586 | namespace 结束 | — | — |

### 2.2 `src/services/LinuxFFmpegSetup.cpp`（1348 行）+ `.h`（121 行）

#### 2.2.1 头文件分块

| 行号 | 内容 | 职责 |
|---|---|---|
| 11-19 | 类文档 | 说明 Linux/Windows/其他平台三态 |
| 22-25 | 4 个 `Q_PROPERTY` | supported(CONSTANT) / installing / installStatus / installLog |
| 28-29 | ctor/dtor | dtor 里 `cancelInstall()` + 删临时目录 |
| 31-34 | getter | 三个状态读取 |
| 36 | `inspectEnvironment` | 环境诊断（distro/ffmpeg/ffprobe/DRM/winget） |
| 38-47 | 安装轨道入口 | `binarySources`、`wingetAvailable`、`startBinaryInstallFrom`、`startWingetInstall` |
| 49-85 | **20 个 `static` 纯函数** | URL/架构/目录/脚本/winget 文本解析（单测全覆盖，见 §4.2） |
| 86-91 | 其他安装控制 | startPackageInstall / startBinaryInstall / cancelInstall / openInstallInTerminal / copyToClipboard / clearLog |
| 93-97 | 4 个 signal | installingChanged / installStatusChanged / installLogChanged / installFinished(bool, QString) |
| 99-106 | 私有 | `startWindowsBinaryInstallFrom` / `startWingetInstallForPackage` / `locateWingetFfmpeg` / `removeInstallTempDir` / 三个 setter |
| 108-118 | 成员 | m_installProc、mutable 的 winget 缓存、m_installSource/TempDir/TargetDir、m_installPortableTarget、m_installing、m_cancelRequested、m_installStatus、m_installLog |

#### 2.2.2 实现文件逐块

| 行号 | 符号 | 职责 | 依赖 |
|---|---|---|---|
| 1-20 | includes | `app/Settings.h`、`core/AppPaths.h`；Linux 额外 `unistd.h`（`::access`） | — |
| 24-41 | `normalizedSourceId`（匿名） | source id 别名归一（official/btbn→github、gh-proxy→ghproxy…） | 纯参数 |
| 43-60 | `jellyfinPortableUrl`（匿名） | 兰大镜像 Jellyfin 8.1.3-2 的 Linux tar.xz / Windows zip URL | 纯参数 |
| 62-67 | `btbNOriginUrl`（匿名） | BtbN `latest` 官方 URL（zip/tar.xz） | 纯参数 |
| 71-96 | `probeBinaryVersion` | 起子进程跑 `-version`（600ms 启动 / 2000ms 完成），首行含期望 token 才返回 | QProcess |
| 98-120 | `resolveCompanionFFprobe` | 同目录找 ffprobe（Win 只看文件存在），否则 `findExecutable` | 文件系统 |
| 122-149 | `scanWindowsFFmpegCandidates` | `where` + PATH + appDir/ffmpeg + appDir + dataDir/ffmpeg | `#if Q_OS_WIN` |
| 153-161 | `struct DistroInfo` | prettyName/id/idLike/pkgMgr/installCommand/hwDriverCommand/extraNote | Linux only |
| 163-170 | `stripQuotes` | 去 `/etc/os-release` 值两侧引号 | 纯参数 |
| 172-238 | `detectDistroAndPackageManager` | 解析 os-release；按 pacman→apt→dnf→zypper→apk→xbps→emerge→nix-env 顺序探测并给命令表 | 文件 + PATH |
| 240-251 | `detectTerminalEmulator` | 10 个终端模拟器按序探测 | PATH |
| 253-284 | `scanLinuxFFmpegCandidates` | `findExecutable` + 6 个常见路径 + PATH 逐目录 | 文件系统 |
| 286-307 | `detectDrmRenderNodes` | 扫 `/dev/dri/renderD*` 并用 `access(R|W)` 判可访问 | Linux only |
| 309-349 | `buildPkexecInstallCommand` | pkgMgr → (program,args) 表；apt 走 `sh -c "apt-get update && ..."`；nix-env 不用 pkexec | 纯参数 |
| 359-365 | `binaryArchPart` | x86_64→win64/linux64，arm64/aarch64→winarm64/linuxarm64 | 纯参数 |
| 367-370 | `binaryDownloadUrl` | `useChinaMirror` → ghproxy，否则 github | 纯参数 |
| 372-390 | `binaryDownloadUrlForSource` | jellyfin/gyan/ghproxy/ghfast/github 分派；gyan 在 arm64 或非 Windows 回退 github | 纯参数 |
| 392-398 | `binarySourceIds` | Windows 多一个 `gyan`；**故意不含 winget** | 纯参数 |
| 400-413 | `sourceAvailable` | github/ghproxy/ghfast/jellyfin 恒真；gyan 仅 win 非 arm64；winget 仅 win；system/package 仅非 win | 纯参数 |
| 415-422 | `sourceTrack` | winget→"winget"，system/package→"system"，其余→"binary" | 纯参数 |
| 424-432 | `wingetInstallArgs` | `install --id <pkg> -e --accept-source-agreements --accept-package-agreements --disable-interactivity` | 纯参数 |
| 434-436 | `wingetExecutableLookupProgram/Args` | `where` + 参数 | 纯参数 |
| 438-450 | `parseWingetAvailability` | 跳过 `INFO:`，任一行含 winget → true | 纯参数 |
| 452-463 | `wingetPackageMissing` | 5 个中英/退出码特征串（`0x8A150014`、`找不到`…） | 纯参数 |
| 465-479 | `parseWhereExecutable` | 逐行找以指定 exe 名结尾者（大小写不敏感） | 纯参数 |
| 481-487 | `wingetFfmpegSearchRoots` | `%LOCALAPPDATA%/Microsoft/WinGet/{Links,Packages}`，缺省回退 `~/AppData/Local` | 纯参数 |
| 489-502 | `isPathUnderDirectory` | cleanPath 前缀比较；Windows 大小写不敏感 | 纯参数 + 平台常量 |
| 504-509 | `chooseInstallDir` | appDir 可写→`<app>/ffmpeg`，否则 `<data>/ffmpeg` | 纯参数 |
| 511-515 | `isPortableTarget` | installDir 是否等于 `<app>/ffmpeg` | 纯参数 |
| 517-519 | `installedFfmpegPath` | `ffmpeg.exe` / `ffmpeg` | 纯参数 |
| 521-524 | `windowsPowerShellArgs` | `-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command -` | 纯参数 |
| 526-584 | `windowsInstallScript` | 巨型 PowerShell 脚本：curl.exe 优先 / IWR 回退、tar.exe 优先 / Expand-Archive 回退、找 `ffmpeg.exe`（优先 `*\bin`）、拷 ffmpeg+ffprobe+DLL、`-version` 校验、finally 清临时文件；`__URL__` 等占位符做单引号转义替换 | 纯参数（字符串） |
| 586 | ctor | — | — |
| 588-591 | dtor | `cancelInstall()` + `removeInstallTempDir()` | 状态 |
| 593-598 | `removeInstallTempDir` | 递归删临时目录并清空字段 | 状态 + 文件 I/O |
| 600-606 | `supported` | Linux/Windows true，其他 false | 平台 |
| 608-703 | `inspectEnvironment` | 三分支（Linux / Windows / stub）；输出 20+ 字段（arch/diskEst/portableDir/binarySources/distro*/installCommand/hwDriverCommand/extraNote/hasPkexec/canDirectInstall/terminalName/ffmpeg*/ffprobe*/scannedPaths/drmDevices/hasInaccessibleDrm/drmFixCommand，Windows 额外 wingetAvailable） | OS 探测，const |
| 705-781 | `startPackageInstall` | 仅 Linux；distro→pkexec 命令；MergedChannels；三态回调；状态用 `running`/`done`/`error`/`cancelled` | QProcess + 信号 |
| 783-786 | `startBinaryInstall` | 兼容旧布尔：true→ghproxy | 委派 |
| 788-796 | `binarySources` | 按平台返回 `binarySourceIds` | 纯委派 |
| 798-904 | `startBinaryInstallFrom` | winget 分支（非 Win 打印中文并 `failed`）；`#if !Q_OS_LINUX` stub；Linux：gyan 回退、拼 `set -e` shell 脚本（curl/wget + tar -xJf + chmod）、状态用 `running`/`success`/`failed`/`cancelled` | QProcess + 信号 |
| 906-1064 | `startWindowsBinaryInstallFrom` | 非 Win 返回 false；计算 appDir 可写性→chooseInstallDir→mkpath 失败回退 dataDir；临时目录 `ffchan_ffmpeg_install_<pid>`；PowerShell 脚本走 stdin（`-Command -`）；完成后校验两个 exe + `-version`，非便携目标写 `ffmpeg-path` + `ffmpeg/use-bundled=false` | QProcess + Settings + 信号 |
| 1068-1087 | `wingetAvailable` | mutable 缓存；`findExecutable` 失败再 `where` | QProcess + 缓存 |
| 1089-1138 | `locateWingetFfmpeg` | `where` → 进程 PATH → WinGet Links → 递归扫 Packages（优先 `/bin`） | QProcess + 文件系统 |
| 1140-1156 | `startWingetInstall` | 探测失败打印中文；否则 `Gyan.FFmpeg` | 委派 |
| 1158-1262 | `startWingetInstallForPackage` | 找不到 winget→failed；`retried` 控制是否清日志；失败且输出含"未找到"时自动重试 `BtbN.FFmpeg`；成功后 locate + probe，非 appDir 下则持久化设置；状态 `success`/`failed`/`cancelled` | QProcess + Settings + 信号 |
| 1264-1277 | `cancelInstall` | 无进程时只清临时目录；否则 `terminate`→1200ms→`kill`→400ms | QProcess |
| 1279-1306 | `openInstallInTerminal` | 按终端类型拼 `-e/-x/--` 参数，`startDetached` | 进程 + `#if Q_OS_LINUX` |
| 1308-1312 | `copyToClipboard` | QGuiApplication clipboard | GUI |
| 1314-1322 | `clearLog` | 清日志；非安装中且非 idle 则回 idle | 状态 + 信号 |
| 1324-1329 | `setInstalling` | 幂等 + `installingChanged` | 状态 + 信号 |
| 1331-1336 | `setInstallStatus` | 幂等 + `installStatusChanged` | 状态 + 信号 |
| 1338-1346 | `appendLog` | 32KiB 截断（保留右侧）+ `installLogChanged` | 状态 + 信号 |

### 2.3 `src/core/Sysfetch.cpp`（799 行）+ `.h`（73 行）

| 行号 | 符号 | 一句话职责 | 依赖 |
|---|---|---|---|
| 1-27 | includes | Settings / AppPaths / 大量 Qt GUI | — |
| 35-45 | `isFfmpegExecutable`（匿名） | 必须是常规可执行文件且 basename 恰为 ffmpeg(.exe)，排除同名目录 | 纯参数 |
| 51-61 | `runGsettings`（匿名，`#if !WIN && !MAC`） | 300ms 超时跑 gsettings，去引号 | 进程 |
| 64-80 | `gtkDefinedColor`（同上） | 从 gtk-{4,3}.0/{gtk,colors}.css 抓 `@define-color <name> #rrggbb` | 文件 |
| 83-110 | `gtkThemeMode`（同上） | `GTK_THEME` → 3 个 gsettings → `settings.ini`（prefer-dark / gtk-theme-name） | 进程 + 文件 |
| 112-118 | `gnomeAccent`（同上） | 9 个 GNOME accent 名 → 十六进制表 | 进程 |
| 122-222 | `getSystemThemeColor` | Win: palette Accent→AccentColorMenu(0xAABBGGRR)→DWM(0xAARRGGBB)→Highlight；mac: `defaults`+码表；Linux: kdeglobals AccentColor→palette(排除 `#308cc6`)→gnomeAccent→gtk css→`Colors:Selection`→Highlight；兜底 `#39c5bb` | GUI + 平台 |
| 224-257 | `getSystemLanguage` | 扫 `:/translations/*.json`；Linux 用 `$LANG` 否则 `QLocale`；精确→语言前缀→en→首个 | 资源 + locale |
| 259-361 | `getFFmpegPath` | 0) appDir/ffmpeg、appDir、appDir/bin、appDir/ffmpeg/bin、AppImage 目录；1) which/where；2) PATH 逐目录；3) 平台常见路径；按 canonical（Win 小写）去重且保持 bundled 优先 | 进程 + 文件系统 |
| 363-408 | `verifyFFmpeg` | 按 path+size+mtime 缓存在**函数内 static QHash**（>64 清空），加 QMutex；跑 `-version` 判含 "ffmpeg" | 进程 + 静态缓存 |
| 410-413 | `openFile(filter)` | 从 Home 打开单文件 | 对话框 |
| 415-418 | `openFile(filter,title)` | 同上带标题 | 对话框 |
| 420-423 | `openFile(filter,title,defaultPath)` | 空路径回退 Home | 对话框 |
| 425-428 | `openFiles` | 多选 | 对话框 |
| 430-434 | `openFolder(filter)` | `getExistingDirectory`（filter 未用） | 对话框 |
| 436-440 | `openFolder(filter,title)` | 同上 | 对话框 |
| 442-446 | `openFolder(filter,title,defaultPath)` | 同上 | 对话框 |
| 448-451 | `saveFile` | `getSaveFileName` | 对话框 |
| 453-458 | `picturesDir` | Pictures 位置，空则 Home | QStandardPaths |
| 460-523 | `getSystemThemeMode` | `QStyleHints::colorScheme()`(≥6.5) → Win 注册表 / mac `defaults` / Linux gsettings+gtk+亮度推断；末尾 `"auto"` | GUI + 平台 |
| 525-534 | `urlToLocalPath` | localFile 或 `file://` 前缀 → 本地路径并 `fromNativeSeparators` | 纯参数 |
| 536-540 | `localPathToUrl` | 空→空 QUrl | 纯参数 |
| 542 | `fileName` | `QFileInfo::fileName` | 纯参数 |
| 544 | `baseName` | `completeBaseName` | 纯参数 |
| 546-548 | `dirPath` | `absolutePath` + fromNative | 纯参数 |
| 550 | `fileExtension` | suffix().toLower() | 纯参数 |
| 552-556 | `joinPath` | 空 dir 直接返回 file | 纯参数 |
| 558-562 | `isValidRegex` | 空视为合法 | 纯参数 |
| 567-585 | `expandIndexToken`（匿名） | `{n}` / `{n:0Nd}`（宽度 1..12）替换 | 纯参数 |
| 589-611 | `formatIndexedStem` | **读 `output/index-regex`/`index-replace`**；默认 `(.+)`/`\1_{n}`；非法正则回退 `stem_index`；去 `/`、`\`、trim；空则回退 | **全局 Settings** |
| 613 | `previewIndexedStem` | 委派 | 同上 |
| 615-635 | `formatOutputStem` | 读 `output/name-regex`/`name-replace`；`!pattern.isEmpty()` 时用调用方给的 rep（注意此分支语义）；同样去分隔符 | **全局 Settings** |
| 637-652 | `suggestOutputPath` | 由 input 推输出；与 input 同名时加 `_out` | Settings（经 formatOutputStem） |
| 654-706 | `deleteFile` | 目录直接拒绝；存在的文件→回收站→remove；不存在则按 `_p\d+` 多页族 + `formatIndexedStem` 1..999 批量删（仍逐个 moveToTrash/remove） | 文件系统 + Settings |
| 708 | `pathExists` | 空→false | 纯参数 |
| 710-728 | `resolveOutputPath` | 原路径存在直接返回；否则 `_p01` → `formatIndexedStem(base,1)` | Settings |
| 730-735 | `openInDefaultApp` | 解析后 `QDesktopServices::openUrl` | 桌面集成 |
| 737-743 | `copyToClipboard` | 剪贴板非空则写入 | GUI |
| 745-754 | `disableStyleTextContextMenu` | 遍历子对象，按类名含 `QQuickContextMenu` 清 `menu` 属性 | QtQuick 内部 |
| 756-797 | `revealInFileManager` | Win `explorer /select,`；mac `open -R`；Linux 先试 `dbus-send` FileManager1.ShowItems，再 openUrl 父目录；文件不存在则开父目录 | 平台 + 桌面 |
| 799 | namespace 结束 | — | — |

### 2.4 `src/app/Settings.cpp`（638 行）+ `.h`（35 行）

| 行号 | 符号 | 一句话职责 | 依赖 |
|---|---|---|---|
| 1-20 | includes | QSettings/QSaveFile/yaml-cpp | — |
| 26-28 | `g_mutex`/`g_settings`/`g_configPath` | 全局单例状态（**匿名 namespace**） | 全局 |
| 32-34 | `kBoolSettingKeys` | 5 个布尔键：history/enabled、overwrite/warn、open/clear-params、open/confirm-clear、ffmpeg/use-bundled | 纯常量 |
| 38-47 | `CheckerColorDefault` + `kCheckerColorDefaults` | 4 个棋盘格默认色 | 纯常量 |
| 49-54 | `normalizedCheckerColor` | 合法色→`#rrggbb`，否则 fallback | 纯参数 |
| 56-62 | `isBoolSettingKey` | 键表查找 | 纯参数 |
| 64 | `boolToString` | "true"/"false" | 纯参数 |
| 67-78 | `parseBoolSetting` | true/1/yes/on 与 false/0/no/off，大小写不敏感，空回默认 | 纯参数 |
| 80-88 | `sanitizedYamlScalar` | YAML scalar → QString，异常返回空 | 纯参数（yaml-cpp） |
| 90-92 | `writeBoolSetting` | 规范化后写回 | 纯参数 |
| 96-141 | `normalizeSettings` | 5 个布尔规范化（除 history 外默认 true）、concurrency 钳 1..8、language 默认 zh_CN、theme/mode 三值校验、4 个 checker 色校验、**ffmpeg-path 失效则删并回退发现** | 全局存储 + Sysfetch |
| 143-150 | `cleanupGlobalSettings` | sync + delete + `qAddPostRoutine` 回调 | 全局 |
| 154-202 | `isLegacyFFChanConfig` | 用 `app: FFChan` 标记或 6 类结构化键判定"这是 FFChan 的 config.yaml" | 文件 + yaml-cpp |
| 204-226 | `isLegacyFFChanHistory` | JSON 数组，或对象含 version/tasks | 文件 + JSON |
| 228-383 | `SettingsManager::loadYaml` | QFile 读（**不用 YAML::LoadFile**，非 ASCII 路径）→ 默认值注入（250-263）→ ffmpeg-path/theme/language/checker/history/overwrite/queue/open/ffmpeg/output/font/doc 逐段读取并校验（265-380） | 文件 + yaml-cpp |
| 385-522 | `SettingsManager::saveYaml` | Emitter 输出 `app: FFChan` + 12 个段；**全量重写**（不在列表的键重启即丢）；`QSaveFile` 原子写 | yaml-cpp + 文件 |
| 524-576 | `initializeSettings` | 幂等；IniFormat + org/app 兜底；`qAddPostRoutine`；**`clear()` 后灌默认值**；loadYaml 失败则把坏文件改名 `.bad-<ts>`；`normalizeSettings`；未成功加载则立即 `saveYaml` | 全局 + 文件 |
| 578-583 | `globalSettings` | 懒初始化 `AppPaths::configFilePath()` | 全局 |
| 585-589 | `getSetting` | 带默认值读取 | 全局 |
| 591-598 | `getSettingBool` | 无效值→默认；否则 parseBoolSetting | 全局 |
| 600-608 | `getSettingInt` | 解析失败→钳默认值；成功→钳值 | 全局 |
| 610-636 | `setSetting` | 按 isBool/queue-concurrency/language 规范化后写；**每次都同步 saveYaml** | 全局 + 文件 |

### 2.5 `app/SettingsBridge.cpp/.h` 与 `core/ToolOutputCleanup.h`

| 文件 | 行号 | 符号 | 职责 |
|---|---|---|---|
| `SettingsBridge.h` | 12-15 | 4 个 `Q_PROPERTY` | checkerLightBase/Alt、checkerDarkBase/Alt（QML 可读写） |
| `SettingsBridge.h` | 19-20 | `get`/`set` | QML 通用读写（`set` 后发 `settingChanged`） |
| `SettingsBridge.h` | 31-33 | 2 个 signal | settingChanged / checkerColorsChanged |
| `SettingsBridge.cpp` | 5 | ctor | 空 |
| `SettingsBridge.cpp` | 7-9 | `get` | 委派 `FFChan::getSetting` |
| `SettingsBridge.cpp` | 11-14 | `set` | 委派 + 发信号 |
| `SettingsBridge.cpp` | 18-21 | `readCheckerColor`（匿名） | 读 + `QColor::fromString` 兜底 |
| `SettingsBridge.cpp` | 25-28 | 四个 getter | 各自带硬编码默认色 |
| `SettingsBridge.cpp` | 30-47 | 四个 setter | 写 `#rrggbb` + `checkerColorsChanged` |
| `ToolOutputCleanup.h` | 23-83 | `decodePowerShellClixml` | 抽 `<S S="Error|Warning">` 文本、解码 `_xHHHH_`、解码 5 类 XML 实体、按行 trim |
| `ToolOutputCleanup.h` | 85-106 | `cleanEngineOutput` | 含 CLIXML/<Objs 才解码；去空行；按 maxChars 截断加 `…` |

---

## 3. 历史包袱与耦合点

### 3.1 每个文件混杂了什么

**`TaskQueueManager.cpp`（1586 行 = 6 种职责）**
- ① 调度器（`processNext` 990-1038、`m_scheduling` 重入锁、媒体槽 vs 单 worker 槽）；
- ② 进程生命周期（`startProcess` 1150-1205、`finishJob` 1207-1273、`pause/resume/cancel` 875-968、
  平台挂起/优先级 90-120 / 1338-1352）；
- ③ **FFmpeg 语义**：队列知道「`ffmpegArgs` 最后一项是输出路径」（1181-1183 替换成临时文件、
  462-463 冲突改名时回写、364-366 批量抽帧判定、380-386 HLS 后缀白名单）、还负责追加
  `-progress pipe:1 -nostats`（1185-1186）；
- ④ 输出文件事务（临时文件命名 389-398、原子提交 1275-1314、失败清理 1316-1336、保留表 408-438）；
- ⑤ 冲突 UX（470-563 的 4+3 种动作、中文提示 `目标文件已存在` / `队列中已有使用同一输出路径的任务`）；
- ⑥ 历史 JSON 持久化（122-297，schema + 白名单 + 预算 + 损坏备份）；
- ⑦ 进度/ETA 解析与中文格式化（1372-1490）。

**`LinuxFFmpegSetup.cpp`（1348 行 = 4 平台分支 × 3 轨道 + 纯函数目录）**
- 22 个 `static` 纯函数（359-584）本质是自由函数，被塞进 QObject 只为"测试可直接调"；
- Windows 安装脚本是 47 行 `R"PS1(...)"` 字符串（532-578），与 QProcess 启动逻辑同 TU；
- `startBinaryInstallFrom`（798-904）一个函数里塞了 winget 分支、非 Linux stub、Linux shell 脚本拼装；
- `sourceNote` lambda 在 Linux（832-840）与 Windows（971-977）各写一份且**内容不同**（jellyfin 提示只在前者）；
- 状态字符串三套，互不一致（见 §3.4）；
- 拆解时**不要合并**这三条轨道的状态机，QML 已在按字面量判断。

**`Sysfetch.cpp`（799 行 = 9 种职责）**
- 桌面外观探测（122-257、460-523，含 3 平台 × 多探测源）；
- FFmpeg 发现 + 版本校验（259-408，含**函数内静态缓存**）；
- 文件对话框（410-458，7 个重载）；
- 纯路径/URL 工具（525-562、708，本质是 `QFileInfo` 一行包装，却必须 `Q_INVOKABLE` 给 QML）；
- 输出命名规则（564-652、710-728，**强依赖全局 Settings**）；
- 删除/回收站 + 多页族批量删除（654-706，依赖命名规则）；
- 文件管理器集成（730-797，3 平台 + DBus）；
- 剪贴板（737-743）与 QtQuick 私有 hack（745-754）；
- 语言探测（224-257，扫 qrc 目录）。

**`Settings.cpp`（638 行 = 编解码 + 校验 + 单例）**
- YAML 白名单是**两段手写 if 链**（265-380 读 / 393-502 写），无表驱动，新增键必须人工同步两处；
- `loadYaml` 把"默认值注入"（250-263）、"值校验/钳制"（275-280、310-315、320-322）、"键读取"三种职责混在一起；
- `saveYaml` 是**全量重写**：任何不在写入列表里的键会静默丢失（内存 QSettings 还在，重启即丢）——
  这是拆分时最容易踩的坑；
- 全局单例（`g_settings`/`g_mutex`/`g_configPath`）与 YAML 编解码同 TU；
- checker 默认色表在两处重复（`Settings.cpp:42-47` 与 `SettingsBridge.cpp:18-28`，值当前一致）。

### 3.2 只依赖参数、可提升为自由函数

| 文件 | 函数（行号） | 备注 |
|---|---|---|
| TaskQueueManager | `normalizePath` 325-338 | 仅 `QFileInfo`/`QDir` + `Q_OS_WIN` 常量 |
| | `tailUtf8` 340-355 | 纯字符串 |
| | `isDirectoryOutput` 357-369 / `isSingleFileOutput` 371-387 | 仅读 `QueueTask` 字段 |
| | `computeWritePath` 389-398 / `resetOutputState` 400-406 / `updateTaskOutputPath` 460-468 | 仅改 `QueueTask` |
| | `lastLogLines` 1526-1538 | 已是 `static` 成员 |
| | `parseHmsToSec` 1359-1370 | 已是 TU 内 static |
| | `setProcessSuspended` 90-120 / `applyProcessPriority` 1338-1352 | 仅 pid + 平台 |
| | `hasFileConflict` 428-438 / `makeUniqueOutputPath` 440-458 | 需把 `m_reservedPaths`/`m_overwriteWarnEnabled` 变参数即可纯化 |
| LinuxFFmpegSetup | `binaryArchPart`/`binaryDownloadUrl`/`binaryDownloadUrlForSource`/`binarySourceIds`/`sourceAvailable`/`sourceTrack`（359-422） | 已是 `static` |
| | `wingetInstallArgs`/`wingetExecutableLookupProgram`/`wingetExecutableLookupArgs`/`parseWingetAvailability`/`wingetPackageMissing`/`parseWhereExecutable`/`wingetFfmpegSearchRoots`/`isPathUnderDirectory`（424-502） | 已是 `static` |
| | `chooseInstallDir`/`isPortableTarget`/`installedFfmpegPath`/`windowsPowerShellArgs`/`windowsInstallScript`（504-584） | 已是 `static` |
| | 匿名：`normalizedSourceId` 30-41、`jellyfinPortableUrl` 46-60、`btbNOriginUrl` 62-67、`stripQuotes` 163-170、`buildPkexecInstallCommand` 309-349 | 需改成具名（内部头）才能在两个 TU 共用 |
| Sysfetch | `isFfmpegExecutable` 35-45、`runGsettings` 51-61、`gtkDefinedColor` 64-80、`gtkThemeMode` 83-110、`gnomeAccent` 112-118、`expandIndexToken` 567-585 | 匿名，可自由函数化 |
| | `fileName`/`baseName`/`dirPath`/`fileExtension`/`joinPath`/`urlToLocalPath`/`localPathToUrl`/`pathExists`/`isValidRegex`（525-562、708） | **类方法必须保留**（Q_INVOKABLE 被 QML/测试调用），内部改为委派 |
| Settings | `normalizedCheckerColor`/`isBoolSettingKey`/`boolToString`/`parseBoolSetting`/`writeBoolSetting`/`sanitizedYamlScalar`（49-92） | 匿名 → `SettingsSchema` |
| | `isLegacyFFChanConfig`/`isLegacyFFChanHistory`（154-226） | 已是自由函数 |
| | `SettingsManager::loadYaml/saveYaml`（228-522） | 无成员状态，天然可自由函数化 |

### 3.3 强依赖 QObject 状态 / 信号（不能纯化）

| 文件 | 成员 | 依赖 |
|---|---|---|
| TaskQueueManager | ctor/dtor 39-88 | `m_saveTimer`/`m_placeboTimer`/`m_workerPool`/`m_jobs` |
| | `saveHistory`/`loadHistory`/`setHistoryEnabled`/`scheduleSaveHistory` 122-297 | `m_tasks`/`m_historyPath`/`m_loadingHistory`/`tasksChanged` |
| | `setOverwriteWarnEnabled`/`resolveConflict`/`resolveAllConflicts` 299-323、470-563 | `m_tasks` + `tasksChanged`/`conflictsResolved` + `processNext` |
| | `scheduleNewTask`/`rerunTask` 777-816、579-616 | `m_nextId`/`emit` |
| | `pause/resume/cancel/remove/clearFinished` 875-988 | `m_jobs` + 平台 + 信号 |
| | `processNext`/`dispatchTask`/`updatePlaceboProgress` 990-1148 | `m_jobs`/`m_scheduling`/`m_workerPool`/`m_placeboTimer` |
| | `finishJob` 1207-1273 | 信号顺序 + `processNext` |
| | `handleJobStdout/Stderr/Finished/Error` 1372-1584 | `m_jobs`/`m_logRevision` + `logRevisionChanged`/`runningProgressChanged` |
| | 所有 getter 618-758 | `m_tasks`/`m_jobs` |
| LinuxFFmpegSetup | 三条安装轨道 + `cancelInstall` 705-781、798-1064、1140-1277 | `m_installProc` 生命周期 + 4 个信号 + `m_cancelRequested` |
| | `wingetAvailable` 1068-1087 | mutable 缓存 |
| | `appendLog`/`clearLog`/`setInstalling`/`setInstallStatus` 1314-1346 | 3 个信号 |
| | `inspectEnvironment` 608-703 | 无状态但重度 OS 探测（`const`） |
| Sysfetch | `verifyFFmpeg` 363-408 | **函数内 static QHash + QMutex**（拆分必须唯一 TU） |
| | `formatIndexedStem`/`previewIndexedStem`/`formatOutputStem`/`suggestOutputPath`/`deleteFile`/`resolveOutputPath` 589-728 | 全局 `getSetting` 单例 |
| Settings | `initializeSettings`/`globalSettings`/`getSetting*`/`setSetting` 524-636 | `g_*` 全局 + 互斥锁 + `qAddPostRoutine` |

### 3.4 考古发现（拆分时不要"顺手修"）

1. **`loadHistory` 的 message 覆盖 bug**：`265-268` 把非法类别设成 `failed` + `任务类型无效，无法重跑`；`274-278`
   把未完成转 `cancelled` + `已中断`；但 `281` 无条件 `t.message = o["message"].toString();` 覆盖了前两者。
   结果：这两条提示永远不显示。**必须原样保留**，否则用户可见文案变化。
2. **安装状态字符串三套**：`startPackageInstall` 用 `running/done/error/cancelled`（727、751-759）；
   Linux 便携用 `running/success/failed/cancelled`（868、890-898）；winget 用 `running/failed/success/cancelled`
   （1190、1209-1244）。`failed` 与 `error` 并存，QML 侧按字面量分支。**禁止统一**。
3. **两套发行版/包管理器检测**：`LinuxFFmpegSetup.cpp:172-238` 与 `DocumentService.cpp:3106-3155` 各一份，
   且**不一致**：flatpak 只在 DocumentService；apk/xbps/emerge/nix-env 只在这里；apt 判定前者接受
   `apt-get` 或 `apt`，后者只看 `apt-get`；dnf 分支前者带 rpmfusion 提示。本阶段**不合并**（合并即行为变更）。
4. **venv/pywpsrpc 不在 LinuxFFmpegSetup**：相关逻辑在 `DocumentService.cpp:2980-3260`（venv 创建、ssl 探测、
   清华镜像回退）与 `DocEngineWizardDialog.qml` / `SettingsPage.qml`。任务清单里的这条描述需要更正。
5. **checker 默认色表两处**：`Settings.cpp:42-47` 与 `SettingsBridge.cpp:18-28`。值一致，但改一处不改另一处
   会导致"默认值"与"写回值"分叉。第二阶段可合并为单一来源（行为不变，因为值相同）。
6. **`Sysfetch::verifyFFmpeg` 的缓存是函数内 static**：把该函数拆成两份实现会让缓存分叉（行为变化）。
7. **`ToolOutputCleanup.h` 的两个函数已经是 `inline`**：header-only 是刻意的（避免给 `DocumentService` /
   `ImageService` / 测试新增链接依赖）。本阶段**不动**，也不要"优化"成 `.cpp`。

---

## 4. grep 验证：必须 100% 保留的公开符号

> 验证命令：`grep -n "<symbol>" tests/unit/... tests/gui/... qml/**/*.qml src/...`。下列均为实测结果。

### 4.1 `tests/unit/tst_task_queue.cpp`（801 行，22 个用例 151-172）

| 符号 | 出现行 | 形态 |
|---|---|---|
| `TaskQueueManager(ffmpeg,image,doc)` 三参 ctor | 196、579、598 | 构造 |
| `tasks()` | 118、242、250、275、283、299、303、310、313、347、353、356、359、374、509、514、544、581、649、682、693、707、736、763、784 | Q_INVOKABLE（map 键 `id/status/message/outputPath`） |
| `maxConcurrency()` / `setMaxConcurrency(int)` | 214-220（含在 `maxConcurrency_*` 用例内）、228、263、277、290、320-326、333、414、437、460、499、530、600、625、661、698、719、773 | 该函数必须仍可被 `QMetaObject::invokeMethod("setMaxConcurrency")` 调用（321-324） |
| `runningCount()` / `running()` | 209-210、249、274、278、282、298、314、523、543、711、740 | — |
| `paused()` | 304 | — |
| `clearFinished()` | 227、262、289、332、365、413、436、459、498、529、550、624、654、660、695、712、718、742、748、766、772、797 | — |
| `enqueueFFmpegTask` | 233、269-271、294、372、425、447、477、504、506、534、558、606、636、673、701-702、730、757、777 | 6 参默认值（duration=0, priority="normal"）必须保留 |
| `enqueueImageTask` / `enqueueImageFfmpegTask` / `enqueueDocumentTask` | 340、401、790 | — |
| `taskCategory` / `canPause` / `canCancel` / `outputIsDirectory` | 343、348-349、354、405、480、482、538-541、545-546 | — |
| `taskProgress` | 305、307 | — |
| `pauseTask` / `resumeTask` / `cancelTask` / `removeTask` | 302、309、312、352、492、521-522、542、709-710 | — |
| `resolveConflict` | 513、764 | 动作串 `"rename"`/`"skip"` |
| `resolveAllConflicts` / `conflictCount` | 644、677、705、733、761、642、647、676、678、704、706、732、734、760、762 | 动作串 `"replace"`/`"rename"`/`"skip"`/`"bogus"` |
| `setOverwriteWarnEnabled` | 626、653、662、694、720、741、749、765、774 | — |
| `taskLog(id)` / `taskLogTail(id,n)` | 562-566 | `taskLogTail(id,0)` 必须为空；`>=log.size()` 返回全量 |
| `taskErrorMessage` | 783-796 | 必须含 `退出码` 与完整 stderr |
| `initHistory(path,bool)` | 580、599 | **普通 public 方法**（非 Q_INVOKABLE） |
| `signal taskCompleted` | 351 | `QSignalSpy(&TaskQueueManager::taskCompleted)` |
| `signal conflictsResolved` | 643-646 | 一次触发，参数 = 解决数 |
| `Sysfetch::deleteFile(dir)` | 489 | 必须返回 false 且不动目录 |
| 历史 JSON 键 | 614-618 | `tasks` 数组、`cpuPriority` 字段 |
| 临时文件模式 | 126-133 | 文件名含 `.ffchan-tmp-` |
| 外部 `initializeSettings` / `setSetting("ffmpeg-path")` | 189-190 | — |

### 4.2 `tests/unit/tst_linux_ffmpeg_setup.cpp`（460 行）

`LinuxFFmpegSetup::` 静态/实例符号（全部必须保持签名与默认参数）：

| 符号 | 行 | 断言要点 |
|---|---|---|
| `binaryArchPart` | 106-128 | x86_64/arm64/aarch64 × win/linux 四组 |
| `binaryDownloadUrl` | 131-159 | BtbN URL + `useChinaMirror` 前缀 |
| `binaryDownloadUrlForSource` | 240-288 | github/jellyfin/ghproxy/ghfast/gyan 逐源 URL |
| `binarySourceIds` | 291-299 | win = {github,jellyfin,ghproxy,ghfast,gyan}；linux 无 gyan；**win 不包含 winget** |
| `sourceAvailable` | 317-344 | 6 组矩阵 |
| `sourceTrack` | 347-356 | github/ghproxy/ghfast/jellyfin/gyan→binary，winget→winget，system/package→system，未知→binary |
| `wingetInstallArgs` | 359-370 | 7 个 token 顺序 |
| `wingetExecutableLookupProgram/Args` | 302-306 | `where` / `{name}` |
| `parseWingetAvailability` | 373-389 | 跳过 INFO 行、大小写不敏感 |
| `parseWhereExecutable` | 392-408 | 大小写、无匹配空、空输入空 |
| `wingetPackageMissing` | 411-416 | 5 个特征串 |
| `wingetFfmpegSearchRoots` | 419-430 | LOCALAPPDATA 与空回退 |
| `isPathUnderDirectory` | 433-441 | 前缀、等值、`ffchan2` 不算、空参 |
| `chooseInstallDir` / `isPortableTarget` | 162-179 | 可写/不可写、空 appDir、尾斜杠 |
| `installedFfmpegPath` | 182-185 | `.exe` / 无后缀 |
| `windowsPowerShellArgs` | 189-193 | 固定 6 项 |
| `windowsInstallScript` | 196-233 | 必须含下载/解压/清理三类关键字（`curl.exe`、`tar.exe`、`Expand-Archive`、`Remove-Item`、`ffmpeg.exe`） |
| 实例 `supported()`/`inspectEnvironment()`/`binarySources()` | 46-104、291-313 | `inspectEnvironment` 字段名（`ffmpegValid`、`ffprobeValid`、`scannedPaths`、`drmDevices`…） |
| 实例 `startBinaryInstallFrom("winget", false)` | 444-453 | Linux 返回 false、`installStatus()=="failed"`、`installLog()` 含 `winget`、发一次 `installFinished` |
| `signal installFinished(bool,QString)` | 447 | QSignalSpy 取址 |

### 4.3 其余 unit 测试

| 文件 | 使用的符号 |
|---|---|
| `tst_core_utils.cpp`（461） | `SettingsManager::loadYaml/saveYaml`（69-70、90-91、109、134、152、205、275、296、326、338）；`isLegacyFFChanConfig`/`isLegacyFFChanHistory`（174-195）；`initializeSettings`/`getSetting`/`getSettingBool`/`getSettingInt`/`setSetting`（254-277）；`Sysfetch::fileName/baseName/dirPath/fileExtension/joinPath/pathExists/urlToLocalPath/localPathToUrl/deleteFile`（412-456） |
| `tst_output_naming.cpp`（150） | `Sysfetch::formatIndexedStem`（52-111）、`previewIndexedStem`（111）；`SettingsManager`（123、144）；`setSetting`/`initializeSettings`（42-47） |
| `tst_app_paths.cpp`（318） | `Sysfetch::getFFmpegPath`（282-283） |
| `tst_document_service.cpp` | `#include "core/ToolOutputCleanup.h"`（12）→ `decodePowerShellClixml`/`cleanEngineOutput` 必须仍 header-only 可用 |

### 4.4 GUI 测试与 QML

`tests/gui/tst_qml_smoke.cpp`（3081 行）：`#include "services/LinuxFFmpegSetup.h"`（29）、成员 `LinuxFFmpegSetup m_linuxFFmpegSetup`（180）、
`setContextProperty("linuxFFmpegSetup", ...)`（526）。`tests/gui/tst_codeshot_ui.cpp`（312）不直接触达本方案文件。

QML 使用面（`grep -rhoE "<obj>\.[a-zA-Z]+" qml/`）：

| 对象 | 被调符号 |
|---|---|
| `taskQueue.` | running(7) tasks(5) currentProgress(5) activeCount(5) runningCount(4) resolveConflict(4) taskLogTail(3) resolveAllConflicts(3) paused(3) taskErrorMessage(2) runningEta(2) removeTask(2) enqueueFFmpegTask(2) enqueueDocumentTask(2) taskStats/taskProgress/taskEta/setOverwriteWarnEnabled/setMaxConcurrency/setHistoryEnabled/runningProgress/resumeTask/rerunTask/pauseTask/outputIsDirectory/enqueueImageTask/enqueueImageFfmpegTask/currentTitle/conflictCount/clearFinished/canPause/cancelTask/canCancel（各 1） |
| | 信号处理器：`onTaskCompleted`（`ConvertPage.qml:557`、`DocumentsPage.qml:184`、`PicturesPage.qml:328`）、`onTaskEnqueued`（`MainWindow.qml:207`） |
| `linuxFFmpegSetup.` | installing(12) installLog(6) supported(4) startBinaryInstallFrom(4) startPackageInstall(3) startBinaryInstall(3) installStatus(3) clearLog(3) wingetAvailable(2) startWingetInstall(2) cancelInstall(2) binarySources(2) openInstallInTerminal/inspectEnvironment/copyToClipboard(各 1)；`onInstallFinished` 在 `LinuxFFmpegWizardDialog.qml:89`、`FFmpegDownloadDialog.qml:242` |
| `sysfetch.` | fileName(20) fileExtension(16) openFile(9) joinPath(9) pathExists(8) baseName(8) verifyFFmpeg(7) openFolder(7) dirPath(6) revealInFileManager(5) openInDefaultApp(5) suggestOutputPath(4) openFiles(4) localPathToUrl(4) isValidRegex(4) getFFmpegPath(4) urlToLocalPath(3) resolveOutputPath(3) formatOutputStem(3) saveFile(2) previewIndexedStem(2) getSystemThemeColor(2) formatIndexedStem(2) copyToClipboard(2) picturesDir/disableStyleTextContextMenu/deleteFile(各 1) |
| `settings.` | `get`(29) `set`(39) + `checkerLightBase/Alt`、`checkerDarkBase/Alt`（各 5，读写） |

QML 实际读写的 Settings 键（与 YAML 白名单强相关）：
`ffmpeg-path`、`ffmpeg/vaapi-device`、`ffmpeg/hwaccel`、`ffmpeg/use-bundled`、`theme/mode`、`theme/color`、
`output/name-regex`、`output/name-replace`、`output/index-regex`、`output/index-replace`、`open/behavior`、
`open/clear-params`、`open/confirm-clear`、`queue/concurrency`、`overwrite/warn`、`language`、`history/enabled`、
`font/recent`。

### 4.5 必须逐字保留的字符串 / 键名

- 中文文案：`已中断`、`已跳过`、`已取消`、`已暂停`、`处理完成`、`目标文件已存在`、
  `队列中已有使用同一输出路径的任务`、`输出路径与输入文件相同，已拒绝执行`、`源文件不存在，无法重跑`、
  `FFmpeg 执行失败（退出码 %1）`、`进程启动失败: %1`、`图片服务不可用`、`文档服务不可用`、`未知任务类型`、
  `任务类型无效，无法重跑`、`输出文件未生成`、`无法写入输出文件`、`winget 仅在 Windows 上可用`、
  `未找到 winget（App Installer）`、`便携 FFmpeg 解压安装完成`、`winget FFmpeg 安装完成`。
- 历史 JSON 键：`version`、`tasks`、`id`、`title`、`category`、`inputPath`、`outputPath`、`status`、`progress`、
  `durationSec`、`message`、`log`、`createdAt`、`cpuPriority`、`ffmpegArgs`、`payloadOpts`。
- YAML 键：`app`、`ffmpeg-path`、`theme`、`language`、`history`、`overwrite`、`checker`、`queue`、`open`、
  `ffmpeg`、`output`、`font`、`doc`（及各自子键，见 §2.4 的 265-502）。
- 临时文件模式：`.<base>.ffchan-tmp-<id>.<ext>`、`<path>.bad-<yyyyMMdd-HHmmss>`。

---

## 5. 目标文件划分

### 5.1 `src/core/queue/`（TaskQueueManager 拆分，第一阶段纯 TU 移动）

| 文件 | 职责 | 收录源行 | 预计行数 | 方式 |
|---|---|---|---:|---|
| `src/core/TaskQueueManager.cpp`（保留） | 构造/析构、定时器、并发窗口、调度、生命周期控制、平台挂起辅助、只读 job 句柄 | 1-35、39-120、702-775、875-988、990-1038、1123-1148 | ~385 | 保留 + 移出其余 |
| `src/core/queue/QueueApi.cpp` | 公开 Q_INVOKABLE 查询面 + 四个入队口 + `rerunTask` + `scheduleNewTask` | 574-758、777-873 | ~300 | 纯移动 |
| `src/core/queue/QueueOutput.cpp` | 输出安全：路径规范化、单文件/目录判定、临时命名、保留表、冲突决策、原子提交、失败清理 | 299-572、1275-1336 | ~355 | 纯移动 |
| `src/core/queue/QueueJobs.cpp` | 进程型任务：`dispatchTask`、`startProcess`、`finishJob`、stdout/stderr 解析、退出/错误处理、优先级 | 1040-1121、1150-1273、1338-1584 | ~475 | 纯移动（`parseHmsToSec` 必须与本文件同 TU） |
| `src/core/queue/QueueHistory.cpp` | 历史 JSON：预算常量、载入/保存/损坏备份/开关 | 21-27、122-297 | ~200 | 纯移动 |

**第一阶段无需任何内部头文件**（`parseHmsToSec` 与 `durRe` 静态正则只被同 TU 使用，`lastLogLines`
本来就是 `static` 成员）。这正是它"行为不变可证明"的原因。

第二阶段（可选，独立 commit）：
- `src/core/queue/QueueNaming.h/.cpp`：`normalizeQueuePath`、`isDirectoryOutput(const QueueTask&)`、
  `isSingleFileOutput`、`computeWritePath`、`makeUniqueOutputPath(path, isReserved)`、`lastLogLines`、
  `parseHmsToSec`。**需内部头**（`QueueNaming.h` include `TaskQueueManager.h` 取 `QueueTask`）。
- `src/core/queue/QueueHistoryCodec.h/.cpp`：`QJsonObject taskToJson(const QueueTask&, const QString& log)` /
  `bool taskFromJson(const QJsonObject&, QueueTask*, QString* error)`，把 `saveHistory`/`loadHistory` 里
  14 个任务字段（+ 根 `version`/`tasks`）的读写从 QObject 剥离，白名单/覆盖顺序逐行照抄。

### 5.2 `src/services/linuxsetup/`（LinuxFFmpegSetup 拆分，第一阶段纯 TU 移动）

| 文件 | 职责 | 收录源行 | 预计行数 | 方式 |
|---|---|---|---:|---|
| `src/services/LinuxFFmpegSetup.h`（保留） | 类声明（20 个 static 纯函数 + Q_INVOKABLE 面） | 全文件 | 121 | 不动 |
| `src/services/linuxsetup/SetupSources.cpp` | 源 id 归一 + 三种官方/镜像 URL + 架构 token + 源目录/可用性/轨道 | 30-67、359-422 | ~110 | 纯移动（匿名函数随之） |
| `src/services/linuxsetup/SetupDistro.cpp` | os-release 解析、8 个包管理器探测与命令表、终端探测、Linux 候选扫描、DRM 节点、pkexec 命令表 | 153-349 | ~210 | 纯移动（整段 `#if Q_OS_LINUX`） |
| `src/services/linuxsetup/SetupDetect.cpp` | `probeBinaryVersion`、`resolveCompanionFFprobe`、Windows 候选扫描、`supported`、`inspectEnvironment`、`binarySources` | 71-147、600-703、788-796 | ~205 | 纯移动（保留三分支 `#if`） |
| `src/services/linuxsetup/SetupDownloadLinux.cpp` | `startBinaryInstall`（兼容布尔）+ `startBinaryInstallFrom` 的 Linux shell 脚本轨道 | 783-786、798-904 | ~130 | 纯移动 |
| `src/services/linuxsetup/SetupDownloadWindows.cpp` | 安装目录决策 4 函数 + `windowsInstallScript` + `startWindowsBinaryInstallFrom` | 504-584、910-1064 | ~250 | 纯移动 |
| `src/services/linuxsetup/SetupWinget.cpp` | winget 文本解析 8 函数 + `wingetAvailable`/`locateWingetFfmpeg`/两条安装入口 | 424-502、1068-1262 | ~285 | 纯移动 |
| `src/services/linuxsetup/SetupInstall.cpp` | 系统包管理器安装、`cancelInstall`、终端安装、剪贴板、日志/状态 setter、临时目录清理 | 593-598、705-781、1264-1346 | ~180 | 纯移动 |

第一阶段**不需要内部头**：唯一跨 TU 的匿名函数风险点（`normalizedSourceId`、`jellyfinPortableUrl`、
`btbNOriginUrl`）只在 `SetupSources.cpp` 与 `SetupDownloadLinux.cpp` 两个 TU 需要。处理方式二选一：
- 方案 A（推荐，仍属纯移动）：`SetupSources.cpp` 里保留 3 个匿名定义，`SetupDownloadLinux.cpp` 不调用它们，
  而是调用**公有 static** `binaryDownloadUrlForSource`（行为完全等价：`startBinaryInstallFrom` 830 行本来
  就是 `binaryDownloadUrlForSource(urlSource, cpuArch, false)`，而 `jellyfin/gyan/ghproxy` 的分派已在其中）。
- 方案 B：新增 `src/services/linuxsetup/SetupSources.h`（`namespace ffchan::setupdetail` 声明 3 个函数），
  两个 TU 共用 —— 这才是"需提取内部头"的项。

### 5.3 `src/core/sysfetch/` + `src/core/PathUtils.h`

| 文件 | 职责 | 收录源行 | 预计行数 | 方式 |
|---|---|---|---:|---|
| `src/core/Sysfetch.cpp`（保留） | 文件对话框 7 重载、`picturesDir`、`copyToClipboard`、`disableStyleTextContextMenu`、`openInDefaultApp`、`revealInFileManager`、`deleteFile` | 1-28、410-458、654-706、730-799 | ~200 | 保留 + 移出其余 |
| `src/core/sysfetch/OutputNaming.cpp` | `expandIndexToken` + `formatIndexedStem` + `previewIndexedStem` + `formatOutputStem` + `suggestOutputPath` + `resolveOutputPath` | 564-652、710-728 | ~100 | 纯移动（含 `getSetting` 依赖） |
| `src/core/sysfetch/FFmpegDiscovery.cpp` | `isFfmpegExecutable` + `getFFmpegPath` + `verifyFFmpeg`（含静态缓存） | 30-47、259-408 | ~175 | 纯移动（缓存必须唯一 TU） |
| `src/core/sysfetch/SystemAppearance.cpp` | gsettings/gtk/gnome 辅助 + `getSystemThemeColor` + `getSystemThemeMode` + `getSystemLanguage` | 49-257、460-523 | ~285 | 纯移动（保留 mac 分支！） |
| `src/core/PathUtils.h` + `.cpp` | 自由函数：`ffchanPath::fileName/baseName/dirPath/fileExtension/joinPath/urlToLocalPath/localPathToUrl/pathExists/isValidRegex/expandIndexToken` | 525-562、567-585、708 | 40 + ~90 | **需内部头**（第二阶段）；`Sysfetch::*` 改为 1 行委派 |
| `src/core/sysfetch/DeleteFile.cpp`（可选） | `deleteFile` 多页族批量删除 | 654-706 | ~60 | 纯移动（若 `Sysfetch.cpp` 超 250 行再拆） |

**约束**：`PathUtils.h` **不得** include `app/Settings.h`（避免与 `Settings.cpp→Sysfetch.h` 形成头文件环）；
命名规则留在 `OutputNaming.cpp`。

### 5.4 `src/app/settings/`（Settings 拆分）

| 文件 | 职责 | 收录源行 | 预计行数 | 方式 |
|---|---|---|---:|---|
| `src/app/Settings.h`（保留） | 公共 API | 全文件 | 35 | 不动 |
| `src/app/Settings.cpp`（保留） | 全局单例：`g_*`、`cleanupGlobalSettings`、`initializeSettings`、`globalSettings`、`getSetting*`、`setSetting` | 24-28、143-150、524-638 | ~130 | 保留 + 移出 YAML/键表 |
| `src/app/settings/SettingsYaml.cpp` | `isLegacyFFChanConfig`/`isLegacyFFChanHistory`、`loadYaml`、`saveYaml` + 本地 `sanitizedYamlScalar` | 154-522 | ~395 | 纯移动（无状态） |
| `src/app/settings/SettingsSchema.h` + `.cpp` | 键表/默认值/布尔规范化/checker 色规范化/`normalizeSettings` | 32-141 | 45 + ~95 | **需内部头**（`Settings.cpp` 与 `SettingsBridge.cpp` 共用默认值） |

`SettingsSchema.h` 只依赖 `<QSettings>`/`<QString>`（**不** include yaml-cpp）；`sanitizedYamlScalar` 留在
`SettingsYaml.cpp` 内部（它需要 YAML 类型）。这样 `Settings.cpp` 不需要 yaml-cpp，`SettingsBridge.cpp` 可拿到
唯一默认色表。

### 5.5 不动的文件

- `src/app/SettingsBridge.cpp/.h`：48/34 行，职责单一。仅在 §5.4 完成后可选地把 `readCheckerColor` 的默认值
  改为引用 `SettingsSchema` 的表（值相同，行为不变）。
- `src/core/ToolOutputCleanup.h`：108 行 header-only，`inline` 正确；`DocumentService.cpp`、`ImageService.cpp`、
  `tst_document_service.cpp` 三处 include。**移动/改名收益为负**。

---

## 6. 风险点与对策

| # | 风险 | 具体表现 | 对策 |
|---|---|---|---|
| R1 | **跨平台 `#ifdef`** | `TaskQueueManager.cpp:29-35` 平台头文件在 `namespace` 外；`setProcessSuspended`(93-119) 与 `applyProcessPriority`(1341-1351) 各带 `#if`。`LinuxFFmpegSetup.cpp:18-20`(unistd)、`122-149`、`151-351`、`610-701`、`705-781`、`805-815`、`817-903`、`911-1063`、`1069-1086`、`1090-1137`、`1141-1155`、`1159-1261`、`1280-1305`。`Sysfetch.cpp:49-120`、`123/148/178/287/313/329/351/461-521/770-796` | 每个新 TU **完整复制**它需要的 `#if` 块与平台 includes；禁止把 `#if` 改成运行时判断；禁止删除 `Q_OS_MAC` 分支（Sysfetch 里仍有 3 处） |
| R2 | **QProcess 生命周期** | `new QProcess(this)` + 4 个 lambda（1165-1174）；`finishJob` 里 `disconnect`→`deleteLater`→`delete job`（1262-1267）；dtor 的 kill/wait（64-77）；winget 重试在 `finished` 回调里**再次启动**进程（1218-1222）；`cancelInstall` 的 terminate/wait/kill/wait（1264-1277） | 只移动代码，不改所有权模型；不要引入 `QPointer`/`unique_ptr`/`deleteLater` 顺序调整；`m_installProc` 必须在 `finished`/`errorOccurred` 里置空（747、887、1001、1052、1206、1251） |
| R3 | **历史 JSON 兼容** | 根 `{version:1,tasks:[...]}`；7 状态白名单（250-252）、3 类别（249）、3 优先级（253）；未完成→`cancelled`/`已中断`；日志预算从新到旧（156-166）；`progress` 只对 completed 写 1.0（185）；`QSaveFile` 原子写（198-206）；`.bad-<ts>` 备份且失败时保留原文件（209-224） | 逐行照搬，**不要重排键顺序/不要改校验顺序**；保留 281 行的 message 覆盖 quirk；`tst_task_queue.cpp:569-619` 为守护 |
| R4 | **测试依赖的静态辅助** | §4.2 的 20 个 `static`；`Sysfetch` 的 Q_INVOKABLE 名；`TaskQueueManager` 的 `QMetaObject::invokeMethod("setMaxConcurrency")`、`QSignalSpy(&TaskQueueManager::taskCompleted)` | 签名、默认参数、返回字符串一律不动；新增文件不改 `TaskQueueManager.h`/`LinuxFFmpegSetup.h`/`Sysfetch.h` |
| R5 | **CMake 源列表** | `src/CMakeLists.txt:1-31` 显式枚举，新增文件不登记 → 链接期 undefined（静态库成员函数未编译） | 每个 commit 内同步 `FFCHAN_CORE_SOURCES`；`tests/CMakeLists.txt` 是 `GLOB CONFIGURE_DEPENDS`，无需改；lint 依赖 `compile_commands.json`，需重新 configure |
| R6 | **ODR / 匿名 namespace** | `normalizedSourceId`/`jellyfinPortableUrl`/`btbNOriginUrl` 是匿名（30-67）；`parseHmsToSec` 是 `static`（1359）；`verifyFFmpeg` 的 static 缓存（378-379）；`Settings.cpp` 的 `g_settings`/`g_configPath`/`g_mutex` 是匿名全局（26-28）；`isFfmpegExecutable` 等匿名（35-118） | 匿名/static 只放**一个** TU；需要跨 TU 时用内部头 + 具名命名空间（`ffchan::queue`/`ffchan::setupdetail`/`ffchan::pathutil`）；`ToolOutputCleanup.h` 已是 `inline`，保持 header-only |
| R7 | **信号顺序 / emit 语义** | `scheduleNewTask`：`tasksChanged`→`taskEnqueued`→`processNext`（811-814）；拒绝路径：`tasksChanged`→`taskEnqueued`→`taskCompleted(false)`，**不** `processNext`（794-798）；`finishJob`：`tasksChanged`→`runningProgressChanged`→`taskCompleted`→`processNext`（1269-1272）；`resolveAllConflicts`：`tasksChanged`→`conflictsResolved(n)`→`processNext`（560-562）；`handleJobStderr` 每条 chunk 都 `logRevisionChanged`（1521-1522） | 拆分只是换 TU，行序不变即可；code review 时对照本表逐项确认 |
| R8 | **Settings 全量重写** | `saveYaml` 只输出 393-502 列出的键；`setSetting` 每次写盘（610-636）；`initializeSettings` 先 `clear()`（542） | 读/写两段 if 链同 commit 移动；不要拆到两个 TU 各自维护；拆分后用 `tst_core_utils` 的 round-trip 用例（280-314、198-225）验证 |
| R9 | **QML 字面量依赖** | `taskQueue.tasks` 的 map 键名（618-636，**无 log**）；状态字符串；安装状态 `failed`/`error`/`done`/`success`；`installStatus` 初值 `idle`（117） | 不改任何字面量；`tst_qml_smoke` 与 QML 冒烟守护 |
| R10 | **性能/并发语义** | `m_workerPool.setMaxThreadCount(1)`（41）；媒体槽 vs 单异步槽（995-1023）；`m_scheduling` 重入锁（991-993）；进度严格单调（1477-1482） | 不改调度算法；只移动代码 |
| R11 | **构建/测试纪律** | 仓库要求 `JOBS<=4`、串行执行、不并发跑 build+test+lint | 每个 commit 后：`tools/test/build_tests.sh tst_task_queue` → `tools/test/run_test.sh tst_task_queue`（或 `make test`），再 `make lint JOBS=4` |

---

## 7. 建议拆分顺序与 commit 切分

> 原则：**先低风险纯移动、后提取自由函数**；**每个 commit 只动一个子模块**，且必须能单独 build + 通过对应测试。
> 每个 commit 都同步更新 `src/CMakeLists.txt`。顺序按"测试覆盖密度 ÷ 风险"排：TaskQueueManager 有 22 个用例（覆盖最好），
> 先做；Sysfetch/Settings 用例少，放后面并用更小的步子。

| # | commit 主题 | 新增/修改文件 | 验证 |
|---|---|---|---|
| C1 | `refactor(queue): 抽出历史持久化 TU` | `src/core/queue/QueueHistory.cpp` | build + `tst_task_queue`（history_* 两个用例） |
| C2 | `refactor(queue): 抽出输出安全与冲突决策 TU` | `src/core/queue/QueueOutput.cpp` | `tst_task_queue`（outputEqualsInput / failedRun_keepsPreexistingOutput / successfulRun_replaces / directoryOutput / duplicateQueuedOutput / resolveAllConflicts_* / imageFfmpegTask） |
| C3 | `refactor(queue): 抽出进程执行与输出解析 TU` | `src/core/queue/QueueJobs.cpp` | `tst_task_queue`（concurrency_* / pauseResumeAndCancel / capabilities_softCancel / taskLogTail / taskErrorMessage） |
| C4 | `refactor(queue): 抽出公开入队与查询 TU` | `src/core/queue/QueueApi.cpp` | 全量 `tst_task_queue` + `tst_qml_smoke` |
| C5 | `refactor(queue): 提取纯命名/日志自由函数`（第二阶段） | `queue/QueueNaming.h/.cpp` | 全量 `tst_task_queue`；确认 `parseHmsToSec` 已具名且唯一 |
| C6 | `refactor(linuxsetup): 抽出源 URL 与架构 TU` | `linuxsetup/SetupSources.cpp` | `tst_linux_ffmpeg_setup` 全绿（20 个 static 全部覆盖） |
| C7 | `refactor(linuxsetup): 抽出 distro/终端/DRM 检测 TU` | `linuxsetup/SetupDistro.cpp` | 同上 + `inspectEnvironment` 用例 |
| C8 | `refactor(linuxsetup): 抽出环境探测 TU` | `linuxsetup/SetupDetect.cpp` | 同上 |
| C9 | `refactor(linuxsetup): 抽出 Linux 便携下载 TU` | `linuxsetup/SetupDownloadLinux.cpp` | 同上（+ 人工检查 `startBinaryInstallFrom` 的 shell 字符串逐字节不变） |
| C10 | `refactor(linuxsetup): 抽出 Windows 便携安装 TU` | `linuxsetup/SetupDownloadWindows.cpp` | `windowsInstallScript`/`chooseInstallDir`/`isPortableTarget` 用例 |
| C11 | `refactor(linuxsetup): 抽出 winget 轨道 TU` | `linuxsetup/SetupWinget.cpp` | winget 8 组用例 + `startBinaryInstallFrom_wingetOnlyFailsOnLinux` |
| C12 | `refactor(linuxsetup): 抽出安装控制与状态机 TU` | `linuxsetup/SetupInstall.cpp` | `tst_linux_ffmpeg_setup` + `tst_qml_smoke`（下载对话框） |
| C13 | `refactor(sysfetch): 抽出输出命名规则 TU` | `sysfetch/OutputNaming.cpp` | `tst_output_naming`（8 个用例）+ `tst_core_utils::sysfetch_*` |
| C14 | `refactor(sysfetch): 抽出 FFmpeg 发现与校验 TU` | `sysfetch/FFmpegDiscovery.cpp` | `tst_app_paths`（`getFFmpegPath`）+ `tst_qml_smoke` |
| C15 | `refactor(sysfetch): 抽出桌面外观探测 TU` | `sysfetch/SystemAppearance.cpp` | `tst_qml_smoke` 主题用例 + 手工 `QT_QPA_PLATFORM=offscreen` 冒烟 |
| C16 | `refactor(sysfetch): 提取纯路径工具头`（第二阶段） | `core/PathUtils.h/.cpp`，`Sysfetch::*` 改委派 | `tst_core_utils::sysfetch_pathHelpers` + 全量 `tst_qml_smoke` |
| C17 | `refactor(settings): 抽出键表/默认值/规范化 TU` | `app/settings/SettingsSchema.h/.cpp` | `tst_core_utils`（settings_* 7 个用例） |
| C18 | `refactor(settings): 抽出 YAML 编解码 TU` | `app/settings/SettingsYaml.cpp` | 同上 + `tst_output_naming::settings_roundTripIndexAndFontKeys` |
| C19 | `refactor(settings): 统一 checker 默认色来源`（可选） | `SettingsBridge.cpp` 改引用 `SettingsSchema` | `tst_qml_smoke`（棋盘格属性） |

### 每个 commit 的验收清单

1. `git diff --stat` 只包含预期的 `.cpp`（+ C5/C16/C17 的内部头）+ `src/CMakeLists.txt`；
   **`TaskQueueManager.h` / `LinuxFFmpegSetup.h` / `Sysfetch.h` / `Settings.h` 必须零 diff**。
2. `tools/test/build_tests.sh <对应测试目标>`（内部 `flock`，遵守 `JOBS<=4`）→ `tools/test/run_test.sh <目标>`。
3. 受影响模块跑完后，再跑一次 `tst_qml_smoke`（验证 QML 上下文属性与信号处理器未断）。
4. `make lint JOBS=4`（`g++ -Wall -Wextra -Wpedantic -fsyntax-only` + clang-tidy；`HeaderFilterRegex: .*src/.*`）。
5. 手工 `diff` 校验：新 TU 的函数体与源文件**逐字符一致**（仅 include/namespace 包装不同）。
   建议脚本化：`sed -n '<start>,<end>p' old.cpp > a; sed -n '<start>,<end>p' new.cpp > b; diff a b`。
6. 冒烟：`QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan`（期望 `EXIT=124`，无 QML 警告）。

### 建议的"停止点"

- 若只想降低单文件体量：做到 **C4 + C12 + C15 + C18** 即可（5 个模块全部 < 600 行）。
- 若要继续提纯：C5/C16/C17 属于"第二次重构"，必须独立评审，因为它们把成员函数变成自由函数，
  review 面从"搬运"变成"签名变更"。

---

## 8. 附：拆分后 include 依赖图（预期）

```
TaskQueueManager.cpp ──► TaskQueueManager.h ──► (FFmpegService/ImageService/DocumentService 前向)
        │
        ├─► queue/QueueApi.cpp        ──► FFmpegService.h（ffmpegPath/formatCommand 不需要）
        ├─► queue/QueueOutput.cpp     ──► QFile/QDir/QSaveFile
        ├─► queue/QueueJobs.cpp       ──► FFmpegService.h + ImageService.h + DocumentService.h + <windows.h>/<csignal>
        └─► queue/QueueHistory.cpp    ──► QJson*/QSaveFile

LinuxFFmpegSetup.h
        ├─► linuxsetup/SetupSources.cpp        ──► （无 FFChan 依赖）
        ├─► linuxsetup/SetupDistro.cpp         ──► （无；Linux 头 unistd.h）
        ├─► linuxsetup/SetupDetect.cpp         ──► AppPaths.h
        ├─► linuxsetup/SetupDownloadLinux.cpp  ──► AppPaths.h
        ├─► linuxsetup/SetupDownloadWindows.cpp──► AppPaths.h + Settings.h（setSetting）
        ├─► linuxsetup/SetupWinget.cpp         ──► Settings.h + AppPaths.h
        └─► linuxsetup/SetupInstall.cpp        ──► AppPaths.h

Sysfetch.h
        ├─► sysfetch/OutputNaming.cpp     ──► app/Settings.h（getSetting）
        ├─► sysfetch/FFmpegDiscovery.cpp  ──► core/AppPaths.h
        ├─► sysfetch/SystemAppearance.cpp ──► （Qt GUI/Process/File）
        └─► PathUtils.h/.cpp              ──► （Qt Core only；**不得** include Settings.h）
```
