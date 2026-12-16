# 任务队列与单实例（queue）

> **职责**：管理所有媒体 / 图片 / 文档任务的排队、并发、暂停、取消、输出安全和历史；同时保证同一时刻只有一个 FFChan 实例，第二实例把文件 / `--action` 转交给已有实例。
> **什么时候读**：改并发、取消、进度、历史、输出命名或单实例行为时。
> **代码入口**：`src/core/queue/`、`src/core/TaskQueueManager.*`、`qml/components/QueueFlyout.qml`、`src/main.cpp`（单实例锁）。
> **权威说明**：队列相关配置键与默认值见 [CONFIG.md](../../CONFIG.md)。

## 1. 它在整体里的位置

`TaskQueueManager` 是门面，`src/core/queue/` 按职责拆分：`QueueApi`（入队 / 查询）、`QueueJobs`（执行 / 取消）、`QueueOutput`（输出安全）、`QueueHistory`（历史）、`QueueLimits.h`（上限常量）。

- 上游：各页面调用 `enqueueFFmpegTask` / `enqueueImageTask` / `enqueueImageFfmpegTask` / `enqueueDocumentTask`。
- 下游：媒体任务起 FFmpeg 子进程；图片 / 文档走 `ImageService` / `DocumentService` 的 worker 池。
- QML：`QueueFlyout.qml` 与 `qml/components/queue/QueueTaskRow.qml` 只读展示和发指令，不持有任务状态。
- 单实例：`main.cpp` 抢 `QLockFile`，`Loader.cpp` 起 `QLocalServer` 接收第二实例请求。

最小数据流：

1. 页面 `enqueue*` → `scheduleNewTask()` 生成 id、快照 FFmpeg 路径、拒绝 `output == input`、检查冲突、预留输出路径。
2. `processNext()` 按 category 分配槽位 → `dispatchTask()` 选子进程或 worker 池。
3. 执行中：FFmpeg stdout 解析进度；文档行用占位进度。
4. 结束：`finishJob()` 提交输出（原子改名）或丢弃结果 → 发 `taskCompleted()` / 状态变化。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 入队 / 查询 / 冲突计数 | `src/core/queue/QueueApi.cpp` |
| 执行、暂停、取消 | `src/core/queue/QueueJobs.cpp` |
| 输出安全、临时文件、原子替换 | `src/core/queue/QueueOutput.cpp` |
| 历史读写与损坏备份 | `src/core/queue/QueueHistory.cpp` |
| 行数 / 日志字节上限 | `src/core/queue/QueueLimits.h` |
| 门面 API 与信号 | `src/core/TaskQueueManager.h` |
| 队列面板 UI | `qml/components/QueueFlyout.qml`、`qml/components/queue/QueueTaskRow.qml` |
| 删除文件、序号命名 | `src/core/Sysfetch.cpp`、`src/core/sysfetch/OutputNaming.cpp` |
| 单实例锁与第二实例投递 | `src/main.cpp`、`src/app/Loader.cpp` |

## 3. 关键设计

### 3.1 并发与槽位

- 设置页「并行任务数」（`queue/concurrency`，默认 2，范围 1..8）决定同时运行的媒体（FFmpeg）任务数。
- `TaskQueueManager` 用 `Job` 槽位管理多个 `QProcess`；`runningTaskId` 指向最早启动的任务。
- 其余并发行由 `QueueFlyout` 通过 `taskProgress()` / `taskStats()` / `taskEta()` 轮询刷新，不触发 `tasksChanged()` 重建委托。
- 图像 / 文档任务在 1 线程 worker 池串行执行，**不占媒体并发槽位**。
- 它们不能暂停（没有安全挂起点），但**可以软取消**：`canCancel(id)` 为 true，取消后行立即变为「已取消」。
- 软取消时 `running()` / `runningCount()` / `currentProgress()` 立刻不再把这个任务算作运行中，否则徽标会一直停在取消前的百分比。
- `cancelTask()` 调 `DocumentService::requestConversionAbort()` 杀掉引擎子进程树（`killEngineTree()`），worker 约 100 ms 内返回；`finishJob` 丢弃结果并清理本次产物。
- 媒体任务的取消仍是直接 kill `QProcess`。QML 用 `canPause(id)` / `canCancel(id)` / `taskCategory(id)` 控制按钮。

### 3.2 删除、历史与重试

- 已完成且输出文件仍存在的任务显示垃圾桶按钮，经全局确认框二次确认后，`sysfetch.deleteFile()` 优先移入回收站（`QFile::moveToTrash`），再从列表移除。
- 历史默认关闭（设置页开关 `history/enabled`），单独存为 `ffchan_history.json`（与 `ffchan_config.yaml` 同目录）。
- 历史用 `QSaveFile` 原子写入，任务变化后 400 ms 防抖保存，退出时再存一次。
- **关闭开关只停止读写并保留磁盘文件**；重新开启会 `loadHistory()` 读回并合并已有记录，再整体保存，避免用空队列覆盖。
- 启动时按 `initHistory()` 读回；未完成（排队、运行中、暂停）的任务一律转为 `cancelled`（「已中断」），不自动重跑。
- 历史最多 200 条任务，每个任务只保存日志末尾 8 KB，总日志字节也有上限（2 MiB）。
- 失败 / 已取消的任务显示「重试」按钮（`rerunTask(id)`），按原参数重新排队；本次运行内的失败任务同样可用。

### 3.3 无真实进度的占位进度

- 文档转换在 worker 池里跑、拿不到 FFmpeg 统计，行内进度由 `Job::placebo` 驱动：`0.9 × (1 − e^(−t/10s))`。
- 指数曲线约 52 秒就吸附并锁定在 90 %（`kPlaceboSettleEps`：四舍五入已是 90 % 就吸附，不要让行内停在 89 %）；完成时才跳到 100 %。
- 上限 / 时间常数在 `TaskQueueManager.cpp` 的 `kPlaceboCap` / `kPlaceboTauSec`。
- **不要改回 20 % / 1.6 s**：旧值 8 秒就爬满并停在 20 %，看着像卡死。
- 约 1.5 分钟仍无结果，说明转换真的卡住了；进度条本身不作为判断依据。

### 3.4 输出安全

- 入队时记录目标「运行前状态」并拒绝 `output == input`（规范化路径，Windows 大小写不敏感）。
- 单文件媒体输出先写同目录 `.<name>.ffchan-tmp-<id>.<ext>`，成功后再原子 rename。
- HLS（`.m3u8` / `.m3u`）与批量抽帧目录 / 模板输出仍原地写。
- 失败 / 取消只清理本次产生的临时文件，**绝不删除运行前已存在的用户文件**。
- 目录输出用 `outputIsDirectory(id)` 标记，`sysfetch.deleteFile(目录)` 拒绝整目录进回收站。

### 3.5 完成行的引擎提示

- 文档任务成功后，行内状态后面追加实际使用的引擎（`QueueTask::engine`，取自 `convertDocument()` 返回的 `engine` 字段，如 `LibreOffice` / `Linux WPS` / `Native` / `Pandoc`）。
- 重试时清空，失败 / 取消不显示；`tasks()` 把该字段带进 QML（`task.engine`）。

### 3.6 日志与配置

- `tasks()` 不再包含每任务日志（避免逐 tick 全量拷贝）；日志用 `taskLog(id)` / `taskLogTail(id, maxChars)`。
- 配置以 YAML 为唯一真源（加载前清空内存 `SettingsStore`），`QSaveFile` 原子写、损坏备份为 `.bad-<ts>`。
- 历史 ≤ 200 条任务且日志有上限（单条 8 KB、总量 2 MiB），避免长会话把文件撑大。

### 3.7 单实例

- 锁文件**不落在便携数据目录**，而是固定写到用户级临时目录：Windows `%TEMP%\FFChan\`、Linux/macOS `$TMPDIR/ffchan-<uid>/`（通常是 `/tmp/ffchan-<uid>/`，按用户分目录，防止他人抢占）。
- 路径由 `AppPaths::instanceLockPath()` 解析；临时目录不可写时才回退到数据目录。
- 文件名仍带 `AppPaths::dataDirectory()` 哈希（`ffchan_instance_<hash>.lock`，stale 30 秒），所以不同 `FFCHAN_CONFIG_DIR` 的便携副本仍可并行。
- 第二个实例通过 `QLocalServer` 把「文件 / `--action`」请求投递给已有实例。
- **无参数重复启动**（或投递失败）时弹 `qml/SingleInstanceDialog.qml` 提示；macOS 上 LaunchServices 复用现有进程，改由 `NSApp.delegate` 的 reopen 事件在运行中实例里弹出同一张提示（见 [shell.md](shell.md) §3.11）。
- **带文件且投递成功时不弹窗**：运行中的实例把文件开到前台，第二个进程静默退出。
- `FFCHAN_ALLOW_MULTI_INSTANCE=1` 与 offscreen 模式会跳过该锁。

### 3.8 码率默认跟随源

- 目标码率输入框未手改时，单文件默认取源视频流码率（无流码率时用总码率减音频码率估算）。
- 结果按 50 kbps 网格取整并限制 200–100000。
- 批量模式下每个条目各用自己源文件的默认值；用户一旦编辑 / 应用码率，则所有条目统一使用该值。
- 手动验证：换不同码率的源，确认目标码率跟着变；手改后再换源保持不变。

### 3.9 序号命名与批量冲突

- 单文件用 `output/name-regex` + `output/name-replace`；批量 / 多页 / 多图用 `output/index-regex` + `output/index-replace`（默认 `(.+)` / `\1_{n}`，支持 `{n:02d}`）。
- 统一由 `Sysfetch::formatIndexedStem(stem, index)` 生成（含 CodeShot 分页、文档多页 `pageIndexRegex/pageIndexReplace`、批量媒体）；设置页有「序号命名规则」卡片与实时预览。
- `QueueFlyout` 在冲突 ≥2 时显示「全部替换 / 全部重命名 / 全部跳过」（`resolveAllConflicts`），单行冲突按钮保留。
- 失败原因不再截断，行内「详情」可展开完整 stderr / 引擎名 / 退出码（`taskErrorMessage(id)`）。

### 3.10 语言切换

选项标签必须显式依赖 `i18n.locale`（禁止在创建时捕获一次字符串），切换语言后 codec / 容器 / 硬件 / 批量状态标签即时刷新。

## 4. 硬性规则（违反会坏）

- **高频进度 / 日志只发 `runningProgressChanged()` / `logRevisionChanged()`**：频繁发 `tasksChanged()` 会让 QML `Repeater` 重建委托，表现是行闪烁、滚动位置丢失。
- **软取消后必须立刻把任务从 `running()` 统计里排除**：否则队列徽标停在取消前的百分比，看起来永远跑不完。
- **不要删除运行前已存在的输出文件**：失败 / 取消只清本次临时文件；删错就是用户数据丢失。
- **占位进度不要改回 20 % / 1.6 s**：8 秒爬满后停住，用户会以为任务卡死。
- **单文件输出必须走同目录临时文件 + 原子 rename**：直接写目标路径会让「取消 / 失败」留下半个文件。
- **目录输出不能整目录进回收站**：`deleteFile(目录)` 必须拒绝，否则会连带删掉目录里其他文件。
- **关闭历史开关不能删除 `ffchan_history.json`**：用户重新开启时要能读回旧记录。
- **锁文件不能落便携数据目录**：AppImage 挂载点只读，便携目录也不该收集锁文件。
- **带文件且投递成功时不要弹单实例对话框**：每次双击文件都多一个对话框，属于纯噪音。
- **选项标签不要缓存 `i18n` 字符串**：切换语言后标签仍显示旧语言。
- **码率默认值只能跟随源，用户一编辑就统一**：否则批量里每个条目来回跳。

## 5. 常见改动怎么做

1. **加一种入队类型 / 任务**：`TaskQueueManager.h` 加 `enqueue*` → `QueueApi::scheduleNewTask()` 判定 category → `QueueJobs::dispatchTask()` 接执行分支。
   还要补 `canPause` / `canCancel` / `taskCategory`。
2. **改并发策略**：`QueueLimits.h` 与 `processNext()` 的槽位分配 → `Loader.cpp` 的 `queue/concurrency` 监听 → 设置页数字下拉。
3. **改进度来源**：`handleJobStdout()` 解析 → 只发轻量信号 → `QueueTaskRow` 轮询读取；文档行别接真实进度，继续用 `placebo`。
4. **改历史格式 / 上限**：`QueueHistory.cpp` 的字段与 `QueueLimits.h` → 兼容旧 `ffchan_history.json`（未知状态归一为 failed / cancelled）。
5. **改单实例行为**：`main.cpp` 的锁参数 → `Loader.cpp` 的 `QLocalServer` 投递 payload → `runSingleInstanceDialog()`；同时改 `AppPaths::instanceLockPath()`。
6. **加输出命名变量**：`OutputNaming.cpp` 的 `formatIndexedStem()` → 设置页预览 → 批量媒体 / CodeShot / 文档三处都验证。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟（隔离环境）：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"`，期望 `EXIT=124`。
- 并发：设置并行任务数为 2，同时入队两个媒体任务 + 一个文档任务，确认两个 FFmpeg 并行、文档不占媒体槽。
- 软取消：取消文档行，确认行立即变「已取消」、徽标立刻少一个、worker 在约 100 ms 内退出。
- 删除：完成一个任务后点垃圾桶，确认进回收站、目录输出没有垃圾桶按钮。
- 历史：关闭开关后重启确认文件还在；重新开启确认记录读回；手动写坏文件确认出现 `.bad-<ts>` 备份。
- 单实例：开两个实例，第二个带文件启动应无弹窗并把文件送到前台；无参数启动应弹 `SingleInstanceDialog.qml`。
- 码率 / 命名：换不同码率源看默认目标码率；设置页预览 `{n:02d}`；批量制造同名冲突看「全部替换 / 重命名 / 跳过」。
