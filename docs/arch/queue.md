# 任务队列与单实例（queue）

范围：`src/core/queue/`、`TaskQueueManager`、`qml/components/QueueFlyout.qml`、单实例锁与第二实例投递。

## 任务队列：删除、历史与重试

- 已完成且输出文件仍存在的任务显示垃圾桶按钮，经 `globalConfirm` 二次确认后，`sysfetch.deleteFile()` 优先移入回收站（`QFile::moveToTrash`），再从列表移除。
- 历史记录默认关闭（设置页开关，`history/enabled`），单独存为 `ffchan_history.json`（与 `ffchan_config.yaml` 同目录，原子写入 `QSaveFile`，任务变化后 400 ms 防抖保存，退出时再存一次）；关闭开关会删除该文件。
- 启动时按 `initHistory()` 读回，未完成（排队、运行中、暂停）的任务一律转为 `cancelled`（「已中断」），不自动重跑；历史只保存日志末尾 8 KB。
- 失败 / 已取消的任务显示「重试」按钮（`rerunTask(id)`），按原参数重新排队，本次运行内的失败任务同样可用。
- **并发执行**：设置页「并行任务数」（`queue/concurrency`，默认 2，范围 1..8）决定同时运行的媒体（FFmpeg）任务数；`TaskQueueManager` 用 `Job` 槽位管理多个 `QProcess`，`runningTaskId` 指向最早启动的任务，其余并发行由 `QueueFlyout` 通过 `taskProgress()/taskStats()/taskEta()` 轮询刷新（不触发 `tasksChanged()` 重建委托）。图像/文档任务在 1 线程 worker 池串行执行，**不占媒体并发槽位**；不能暂停（无安全挂起点），但**可以软取消**：`canCancel(id)` 为 true，取消后行立即变为「已取消」，`running()`/`runningCount()`/`currentProgress()` 立刻不再把这个任务算作运行中（否则徽标会一直停在取消前的百分比），同时 `cancelTask()` 调 `DocumentService::requestConversionAbort()` 杀掉引擎子进程树（`killEngineTree()`），worker 约 100 ms 内返回，`finishJob` 丢弃结果并清理本次产物；媒体任务的取消仍是直接 kill QProcess。QML 用 `canPause(id)`/`canCancel(id)`/`taskCategory(id)` 控制按钮。
- **无真实进度的占位进度**：文档转换在 worker 池里跑、拿不到 FFmpeg 统计，行内进度由 `Job::placebo` 驱动：`0.9 × (1 − e^(−t/10s))`，约 52 秒吸附并锁定在 90 %（`kPlaceboSettleEps`：四舍五入已是 90 % 就吸附，不要让行内停在 89 %），完成时才跳到 100 %；上限/时间常数在 `TaskQueueManager.cpp` 的 `kPlaceboCap` / `kPlaceboTauSec`。**不要改回 20 %/1.6 s**（旧值 8 秒就爬满并停在 20 %，看着像卡死）。10 s 常数下约 1.5 分钟到 90 %；之后还无结果说明转换真的卡住了，进度条本身不作为判断依据。
- **输出安全**：入队时记录目标「运行前状态」并拒绝 `output == input`（规范化路径、Windows 大小写不敏感）；单文件媒体输出先写同目录 `.<name>.ffchan-tmp-<id>.<ext>`，成功后再原子 rename；HLS（`.m3u8`/`.m3u`）与批量抽帧目录/模板输出仍原地写。失败/取消只清理本次产生的临时文件，**绝不删除运行前已存在的用户文件**。目录输出用 `outputIsDirectory(id)` 标记，`sysfetch.deleteFile(目录)` 拒绝整目录进回收站。
- **完成行的引擎提示**：文档任务成功后，行内状态后面追加实际使用的引擎（`QueueTask::engine`，取自 `convertDocument()` 返回的 `engine` 字段，如 `LibreOffice` / `Linux WPS` / `Native` / `Pandoc`）；重试时清空，失败/取消不显示。`tasks()` 把该字段带进 QML（`task.engine`）。
- **日志与配置**：`tasks()` 不再包含每任务日志（避免逐 tick 全量拷贝）；日志用 `taskLog(id)` / `taskLogTail(id, maxChars)`。配置以 YAML 为唯一真源（加载前清空内存 `SettingsStore`），`QSaveFile` 原子写、损坏备份为 `.bad-<ts>`；历史 ≤200 行且日志有上限。
- **单实例**：锁文件**不落在便携数据目录**，而是固定写到用户级临时目录——Windows `%TEMP%\FFChan\`、Linux/macOS `$TMPDIR/ffchan-<uid>/`（通常是 `/tmp/ffchan-<uid>/`，按用户分目录，防止他人抢占）；路径由 `AppPaths::instanceLockPath()` 解析，临时目录不可写时才回退到数据目录。文件名仍带 `AppPaths::dataDirectory()` 哈希（`ffchan_instance_<hash>.lock`，stale 30 秒），所以不同 `FFCHAN_CONFIG_DIR` 的便携副本仍可并行；第二个实例通过 `QLocalServer` 把「文件 / `--action`」请求投递给已有实例。**无参数重复启动**（或投递失败）时弹 `qml/SingleInstanceDialog.qml` 提示；**带文件且投递成功时不弹窗**——运行中的实例把文件开到前台，第二个进程静默退出。`FFCHAN_ALLOW_MULTI_INSTANCE=1` 与 offscreen 模式会跳过该锁。
- **码率默认跟随源**：目标码率输入框未手改时，单文件默认取源视频流码率（无流码率时用总码率减音频码率估算），按 50 kbps 网格取整并限制 200–100000；批量模式下每个条目各用自己源文件的默认值；用户一旦编辑/应用码率则所有条目统一使用该值。手动：换不同码率的源，确认目标码率跟着变；手改后再换源保持不变。
- **序号命名**：单文件仍用 `output/name-regex` + `output/name-replace`；批量/多页/多图用 `output/index-regex` + `output/index-replace`（默认 `(.+)` / `\1_{n}`，支持 `{n:02d}`），统一由 `Sysfetch::formatIndexedStem(stem, index)` 生成（含 CodeShot 分页、文档多页 `pageIndexRegex/pageIndexReplace`、批量媒体）。设置页有「序号命名规则」卡片与实时预览。
- **批量冲突**：`QueueFlyout` 在冲突 ≥2 时显示「全部替换 / 全部重命名 / 全部跳过」（`resolveAllConflicts`），单行冲突按钮保留；失败原因不再截断，行内「详情」可展开完整 stderr/引擎名/退出码（`taskErrorMessage(id)`）。
- **语言切换**：选项标签必须显式依赖 `i18n.locale`（禁止在创建时捕获一次字符串），切换语言后 codec/容器/硬件/批量状态标签即时刷新。
