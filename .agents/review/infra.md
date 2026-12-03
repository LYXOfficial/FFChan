# FFChan 基础设施层审阅报告（TaskQueueManager / Settings / Loader / AppPaths / Sysfetch / ThemeManager）

> **Round-4（2026-12-03）**：本清单的条目已在本轮修复（P0/P1 全部，P2/P3 约 90%），逐条状态见 [`FIX_ROUND4.md`](../FIX_ROUND4.md)；原文保留作为问题描述与证据。


- 审阅员：rev-infra（只读审阅，未修改任何源码/配置/测试，未执行构建与 ctest）
- 审阅对象：`src/core/TaskQueueManager.h/.cpp`、`src/app/Settings.cpp`、`src/app/Loader.cpp`、`src/core/AppPaths.cpp`、`src/core/Sysfetch.cpp`、`src/core/ThemeManager.cpp`、`src/app/SettingsBridge.*`，以及它们暴露给 QML 的消费点（`qml/components/QueueFlyout.qml`、`qml/pages/ConvertPage.qml`、`qml/pages/SettingsPage.qml`）
- 审阅快照：`git HEAD = 04c7da3` + **工作区未提交改动**（`git status` 显示 TaskQueueManager/Loader/Settings/Sysfetch 等大量修改，且审阅期间 `src/services/FFmpegService.cpp` 仍被其他工作流修改，mtime 17:04）。**行号以 2026-12-03 17:05～17:10 读取的工作区文件为准**；仓库正被并发修改，修复前请再用函数名/代码片段复核行号。
- 结果计数：**P0 = 0，P1 = 7，P2 = 9，P3 = 8**（共 24 条），另附 8 条可维护性建议。
- 说明：未发现默认配置下必然触发的 P0。存在 3 条条件性数据丢失（P1-3、P1-4、P1-5）与 2 条跨线程竞态（P1-1、P1-2），按 P1 记录；一旦命中均可升级为 P0 级后果。
- 静态审阅中用到的独立验证（均写在 `/tmp/ffrev/`，未留在仓库）：
  - `QLockFile::setStaleLockTime(0)` 后 SIGKILL 持锁进程，再次 `tryLock` 仍成功（同主机死 PID 会被识别）→ 单实例锁本身不作为缺陷上报。
  - `QFile::moveToTrash()` 对**非空目录**返回 true 且目录整体消失 → 佐证 P1-5。
  - `QSettings` IniFormat 对 `AccentColor=61,174,233` 返回 3 元素 `QStringList` → `ThemeManager` 的 KDE 取色逻辑无缺陷。
  - `QString::right(8192)` 切在 UTF-16 代理对中间时 `QJsonDocument` 仍可正常序列化/解析 → 日志截断只影响内容，不会毁 JSON。

---

## 一、P1（功能错误 / 条件性数据丢失 / 竞态）

### P1-1 工作线程读写全局 `QSettings` 单实例，与其他线程的 UI 写入构成数据竞争（新并发改造引入）

- **位置**
  - `src/core/TaskQueueManager.cpp:577-594`（image 任务 lambda）、`src/core/TaskQueueManager.cpp:607-624`（doc 任务 lambda）
  - `src/app/Settings.cpp:236-237`（`static QSettings *g_settings`）、`src/app/Settings.cpp:280-283`（`getSetting`）、`src/app/Settings.cpp:285-293`（`setSetting`，UI 线程）
  - `src/services/ImageService.cpp:1353`、`src/services/ImageService.cpp:1485`（`exportImageWithSnapshot` 内部调用 `resolvedFFmpegPath()` → `getSetting("ffmpeg-path")`）
  - `src/services/DocumentService.cpp:234`（文档转图片的 webp 回退同样在 worker 内走 `resolvedFFmpegPath()`）
- **触发条件**：队列里的图片/文档任务在 `m_workerPool` 线程执行，同时 UI 线程发生任意 `settings.set(...)`（设置页任何改动都会走 `SettingsBridge::set` → `setSetting`），或图片导出走 ffmpeg 回退（avif/heic/webp 等）读取 `ffmpeg-path`。两个线程此时访问同一个 `QSettings` 对象。
- **根因**：Qt 文档明确 `QSettings` 只是 reentrant，**同一个实例**不允许多线程同时访问。改造前 image/doc 在主线程同步执行（`git show 04c7da3^:src/core/TaskQueueManager.cpp` 可见 `m_doc->convertDocument(...)`、`m_image->exportImage(...)` 直接调用），本次工作区改动把它们移入 `QThreadPool`（`TaskQueueManager.cpp:577,607`）后暴露了该问题。
- **修复建议**：① `dispatchTask` 时把任务需要的配置值拷成不可变快照传入 lambda（首选，改动小）；② 或 `getSetting` 内部用 `QMutex` 保护，并把 `QSettings` 换成只读内存快照，写入只走 UI 线程；③ 或每个 worker 用独立 `QSettings` 实例（但仍是两份状态，不推荐）。修复前请勿把 `m_workerPool` 的线程数调大（会放大竞态）。
- **验证**：代码路径静态可证；Qt 文档即可确认规则。

### P1-2 `DocumentService` 引擎成员被 UI 线程 `detectEngines()` 重写、worker 线程同时读取（QString 隐式共享引用计数竞争）

- **位置**
  - 写入方：`src/services/DocumentService.cpp:1686`（`detectEngines`）、`src/services/DocumentService.cpp:1972-1996`（比较并 `std::move` 赋值 `m_libreOfficePath/m_pandocPath/m_officeComName` 等后 `emit enginesChanged()`）
  - 读取方（worker 内）：`src/services/DocumentService.cpp:3944`（`hasPandoc()`）、`3955`（`hasLibreOffice()`）、`3269-3274`（`tryPandocConvert` 读 `m_pandocPath`）、`3986`（`m_officeComName`）
  - 内联 getter：`src/services/DocumentService.h:39-42`
  - 调用入口：`qml/pages/SettingsPage.qml:414`（“重新检测”）、`qml/components/DocEngineWizardDialog.qml:29,761`
  - 执行者：`src/core/TaskQueueManager.cpp:607-624`
- **触发条件**：队列中的文档转换任务运行期间，用户打开设置页点“重新检测引擎”，或打开/关闭文档引擎向导（会调用 `docService.detectEngines()`）。
- **根因**：`detectEngines()` 在 UI 线程对 `QString` 成员做整对象赋值（`std::move`），worker 线程同时在 `convertDocument()` 里拷贝/读取这些成员。`QString` 的隐式共享要求引用计数原子，但**同一 QString 实例**的并发读写仍是 UB，可能出现 use-after-free/双重释放（崩溃）。
- **修复建议**：`detectEngines()` 先把结果构建到局部结构体，最后在锁内整体提交（`QReadWriteLock`/`std::mutex` 保护 16 个成员），或每个 `convertDocument()` 进入时把所需路径/布尔值快照成局部变量，所有 `try*Convert` 改用快照；更彻底的做法是把文档转换收敛到单一 worker 线程并为服务状态加锁。
- **验证**：代码路径静态可证；与 P1-1 属同一批“worker 化”改造引入的线程安全债务。

### P1-3 任务失败/取消时的“清理输出”会删除运行前就已存在的用户文件（数据丢失）

- **位置**：`src/core/TaskQueueManager.cpp:699-743`（取消分支 `709-715`、失败分支 `721-728`，`714`、`726` 无条件 `QFile::remove(outPath)`）；`src/services/FFmpegService.cpp:2081`（`buildTranscodeArgs` 以 `-y` 开头，抽帧 `2956`、GIF `3031` 同样 `-y`）
- **触发条件**
  - A：设置中关闭“覆盖提示”（`overwrite/warn=false`，`Loader.cpp:144`）后，目标路径已有用户文件；任务启动后 ffmpeg 在**打开输出之前**失败（非法 `extraArgs`、未知滤镜、输入在排队/运行期间被移走、硬编设备不可用等），`finishJob(false)` 仍删除该文件——而 ffmpeg 根本没写过它。
  - B：对已完成任务点“重试”→ 目标已存在 → 冲突 → 点“覆盖”→ 本次运行若早失败，上一轮有效成品被删。
  - C：见 P2-9 的取消/完成竞态，成功输出也可能被删。
- **根因**：`finishJob` 无条件把 `outPath` 当作“本任务产物”清理，没有记录“运行前是否已存在/大小/mtime”，也没有“本次是否真的创建过输出”的判断。
- **修复建议**（推荐按序落地）：① 统一输出到**同目录临时文件**，成功且进程退出码为 0 后再原子 rename 到目标；失败/取消只删临时文件——同时顺带解决 P1-4 与 P2-2；② 至少记录运行前 `QFileInfo(outPath)`（存在性/大小/mtime），仅当本次运行期间文件被创建或修改时才删除；③ 取消路径先判断 `exitCode/exitStatus`（见 P2-9）。
- **验证**：`finishJob` 的两个删除分支无前置条件；`-y` 使 ffmpeg 可以覆盖但不保证先创建输出。

### P1-4 入队不校验 `outputPath == inputPath`：`-y` 会截断源文件；清理保护只做字符串比较

- **位置**
  - `src/core/TaskQueueManager.cpp:375-401`（`enqueueFFmpegTask`）、`415-418`、`438-441`（image/doc 入队）——只检查磁盘冲突，不比较输入输出
  - `qml/pages/ConvertPage.qml:1323-1331`（`applyOutputStem` 把输入框整段文本当路径拼上扩展名）、`4201-4207`（输出路径为可自由编辑的文本框）、`1596`（任务 target）
  - `src/services/FFmpegService.cpp:2081`（`-y`）
  - `src/core/TaskQueueManager.cpp:712`、`724`（`outPath != task.inputPath` 只是原始字符串比较）
- **触发条件**：用户在“输出路径”框里输入与输入文件相同的路径（同目录同名、扩展名相同；或直接把输入路径粘贴进去）。默认设置下会弹“目标文件已存在”的冲突提示，但文案并未说明“这就是源文件本身”，用户点“覆盖”后 ffmpeg 读/写同一文件，源文件在输出打开时被截断；若关闭覆盖提示则完全不询问。Windows 上输入 `C:/a/b.mp4` 与输出 `C:\a\b.mp4` 这种同文件不同写法还会让 `finishJob` 的字符串保护失效，失败/取消时把源文件删掉。
- **修复建议**：入队前用 `QFileInfo(input).canonicalFilePath()`（输出不存在时用 `absoluteFilePath` + `cleanPath`，Windows 再 `toLower()`）比较，相同直接拒绝并给出明确提示；长期方案仍是“临时文件 + 原子替换”，从根上消除读写同一路径。
- **验证**：全仓库无任何“输入输出同一文件”校验（`grep` 仅 `suggestOutputPath` 的默认建议会追加 `_out`，用户手动编辑即可绕过）。

### P1-5 批量抽帧任务的 `outputPath` 是目录，队列垃圾桶确认后会把整个目录（含无关文件）移入回收站

- **位置**
  - `qml/pages/ConvertPage.qml:1596`：`const target = (studioMode === 1 && batchFrameMode) ? batchOutputDir : outputPath`，而 `batchOutputDir` 来自目录选择器（可选中任意已有目录）
  - `src/core/TaskQueueManager.cpp:375-401` 把该目录存为 `task.outputPath`
  - `src/core/Sysfetch.cpp:532-540`（`deleteFile`：路径存在 → `QFile::moveToTrash(path)`），`574-586`（`resolveOutputPath` 只要路径存在就返回，不区分文件/目录）
  - `qml/components/QueueFlyout.qml:320-331`（完成任务的垃圾桶按钮可见性 = `resolveOutputPath(outputPath)` 非空；确认后 `sysfetch.deleteFile(path)`）
  - 确认文案 `translations/*.json` 的 `queue.deleteBody` 是“文件将移至回收站”，对目录不准确
- **触发条件**：转码页 → 抽帧 → 批量帧，输出目录选择一个已有其他文件的目录（甚至主目录）；任务完成后点该行垃圾桶并确认 → 整个目录（含无关文件）被移入回收站。已在 `/tmp` 实测 `QFile::moveToTrash()` 对非空目录返回 true 且目录整体消失。
- **补充**：若回收站不可用（跨文件系统/无 trash 实现），`moveToTrash` 返回 false 后 `f.remove()` 对非空目录也失败，`deleteFile` 返回 false，QML 不报错也不移除任务（静默失败）。
- **修复建议**：抽帧任务不要用目录当 `outputPath`：记录 `outputDir + prefix`，完成任务后按 `prefix_%04d.ext` 枚举并记录实际产物，删除时只删本任务产物；`deleteFile` 遇到目录应拒绝并要求显式目录清理；确认文案区分文件/目录。
- **验证**：路径构造与按钮可见性均静态可证；`moveToTrash` 目录行为已实测。

### P1-6 `AppPaths` 旧版文件启发式：会把任意 `config.yaml`/`history.json` 当成 FFChan 旧配置重命名，且优先选中不可写目录

- **位置**：`src/core/AppPaths.cpp:28-33`（`hasConfigFile` 仅按文件名判断，`ffchan_config.yaml`/`config.yaml` 任一存在即算“有配置”，同名目录也算）、`65-67`（**先**返回第一个含旧版文件的目录，**之后**才做可写性检查）、`35-42`（`migrateOne` 对目录内任意 `config.yaml`→`ffchan_config.yaml`、`history.json`→`ffchan_history.json` rename/copy）、`80-85`、`87-104`
- **触发条件**：在某个含无关 `config.yaml` 的目录中启动 FFChan（例如从项目源码目录、其他软件目录、只读安装目录启动）。`Loader.cpp:91` 的 `AppPaths::configFilePath()` 会先触发 `dataDirectory()` → `migrateLegacyFiles()`，把该 `config.yaml` **静默改名**成 `ffchan_config.yaml`；随后 `Loader.cpp:92` 的 `prepareSettings()` 看到 `ffchan_config.yaml` 已存在 → 直接加载主界面、不走向导，`loadYaml` 解析无关内容失败后全部回落默认值，用户既丢了别的软件的配置，也看不到 FFChan 的首次向导。若该目录只读：rename/copy 失败被忽略，但目录仍被选中，之后每次 `saveYaml` 都静默失败（设置永不落盘）。
- **修复建议**：迁移前校验候选 YAML 是否含 FFChan 特征键（`theme`/`language`/`ffmpeg-path` 等）或写入显式标记；可写性优先于“已存在 config.yaml”；迁移失败要写日志/提示，并回退到用户配置目录；不要重命名无法确认归属的文件。
- **验证**：解析顺序与重命名逻辑静态可证；`prepareSettings` 的 existed 判定发生在 `configFilePath()` 触发迁移之后，因此向导被跳过。

### P1-7 Windows 非 ASCII 路径下 YAML 配置永远加载失败（yaml-cpp 使用窄字符 `std::ifstream`）

- **位置**：`src/app/Settings.cpp:29`（`YAML::LoadFile(path.toStdString())`）、`108-110`（`catch (const YAML::Exception&)` 静默返回 false）；yaml-cpp 0.9.0 实现 `build/_deps/yaml-cpp-src/src/parse.cpp:32-37`（`std::ifstream fin(filename)`，窄字符路径）
- **触发条件**：Windows 上配置目录包含非 ASCII 字符（最常见：`C:\Users\张三\Downloads\FFChan\`、中文安装目录）。`QString::toStdString()` 得到 UTF-8 字节，`std::ifstream` 在 MSVC 下按 ANSI 代码页解释路径 → 文件打不开 → `BadFile` 被 catch 吞掉 → 全部设置回落默认；`saveYaml` 用 `QFile`（Unicode 正常）能写，形成“能存不能读”。同一机器上 `QSettings` 的 `%APPDATA%\FFChan\FFChan.ini`（ASCII 路径）掩盖了大部分症状（见 P2-4），换机器/清理用户目录后彻底暴露。
- **修复建议**：不要用 `YAML::LoadFile`；用 `QFile` 读出 `QByteArray` 后 `YAML::Load(std::string)`（或 `_wfopen` 后 `YAML::Load(std::istream&)`），保证 Windows 宽字符路径正确。
- **验证**：yaml-cpp 源码为窄字符 `ifstream`；Qt `toStdString()` 为 UTF-8，二者编码不匹配可静态确认。

---

## 二、P2（边界条件错误 / 性能与资源问题 / 竞态）

### P2-1 图像/文档任务占用并发槽位却被 1 线程池串行化：状态失真、媒体任务饿死、暂停/取消是死按钮

- **位置**：`src/core/TaskQueueManager.cpp:33`（`m_workerPool.setMaxThreadCount(1)`）、`538-559`（`processNext` 按 `m_maxConcurrency` 把任意 category 填入 `m_jobs`）、`562-628`（image/doc 交给单线程池）、`449-470`（`pauseTask` 对无 `process` 的 job 直接返回）、`496-519`（`cancelTask` 对无 `process` 的 job 直接返回）；`qml/components/QueueFlyout.qml:265`（所有 running 行都显示暂停）、`279`（所有 running 行都显示取消）
- **触发条件**：并行任务数 ≥ 2 时连续入队多个图片/文档任务（或与媒体任务混合）。8 个图片任务会占满 8 个槽位，但实际一次只跑 1 个；排在后面的 ffmpeg 任务必须等图片任务逐个完成才能开始——`queue/concurrency` 对 image/doc 完全不生效。UI 上除第一个外的行都显示“运行中”但进度 0%，点暂停/取消没有任何反应（也没有提示）。
- **根因**：槽位统计的是“已 dispatch 的 job”，不是“真正在执行的 job”；worker 池容量与并发窗口无关。
- **修复建议**：槽位只统计 `process != nullptr` 的 job；image/doc 改为独立串行队列（不占并发窗口），或把池线程数对齐并发数——但**必须先解决 P1-1/P1-2**；对不可暂停/取消的 job 在 QML 中隐藏对应按钮或置灰并给 tooltip。
- **附带**：`TaskQueueManager.cpp:464` 注释“image/document jobs run on the UI thread”、`502`“synchronous jobs” 以及 AGENTS.md 任务队列段落与现实不符（见可维护性建议）。

### P2-2 覆盖冲突只检查磁盘现有文件，不检查队列中同路径任务；`rename` 也不预留候选名

- **位置**：`src/core/TaskQueueManager.cpp:185-189`（`hasFileConflict` 仅 `QFileInfo::exists && isFile`）、`392-395`、`415-418`、`438-441`（入队时检查）；`191-204`（`makeUniqueOutputPath` 循环只查磁盘）、`224-227`（`resolveConflict("rename")`）
- **触发条件**：依次入队两个输出路径相同的任务（两个 batch 源同名、或用户在不同页面/两次操作生成同一目标），第二个入队时第一个还没写出文件 → 两个任务都进入 `queued`；并发窗口 ≥2 时同时启动两个 ffmpeg 写同一文件，结果被互相截断/覆盖，两个任务都可能报“完成”。另外两个冲突任务依次点“重命名”会得到同一个 `X (1)`，因为第一个候选名还没落盘。
- **修复建议**：在 `TaskQueueManager` 维护“已预留输出路径集合”（入队/rename/reselect 时登记，任务终态时释放，全部使用规范化的绝对路径）；`hasFileConflict` 同时检查该集合；`makeUniqueOutputPath` 从集合中取号。最彻底仍是临时文件 + 原子 rename。
- **验证**：`hasFileConflict` 与集合均不感知队列状态，静态可证。

### P2-3 `saveYaml` 非原子写 + 损坏后静默回退且不再修复（配置丢失无提示）

- **位置**：`src/app/Settings.cpp:220-227`（`QFile` 直接 `WriteOnly`，无 `QSaveFile`/临时文件/备份/错误上报；`commit` 等价失败检查也没有）、`108-110`（加载异常被吞）、`src/app/Loader.cpp:73-77`（`prepareSettings` 只看文件是否存在）、`Loader.cpp:91-92,176-180`
- **触发条件**：写配置过程中崩溃/断电/磁盘满 → `ffchan_config.yaml` 被截断。下次启动 `loadYaml` 抛异常返回 false → `initializeSettings` 不重写 → `prepareSettings` 仍认为文件存在 → 直接进主界面（不走向导），用户看到默认设置且没有任何提示；只有下次改设置时才整体重写（损坏内容此时已被覆盖，不可恢复）。
- **修复建议**：`QSaveFile` 原子写并检查 `commit()`，失败写日志/提示；`loadYaml` 失败时把坏文件备份为 `.bad.<timestamp>` 并重建默认（或打开向导）；保留一份 `.bak`。
- **验证**：与历史记录使用 `QSaveFile`（`TaskQueueManager.cpp:146-149`）形成对照，说明配置写缺失原子性并非框架限制。

### P2-4 `QSettings` 原生存储与 YAML 双写：旧值泄漏、删除/替换配置文件不能重置设置

- **位置**：`src/app/Settings.cpp:239-271`（`QSettings()` 默认 `NativeFormat`：Linux 落 `~/.config/FFChan/FFChan.conf`，Windows 落注册表；`loadYaml` 只 `setValue` 配置文件中存在的键，**从不清空**）、`31-105`、`285-293`（`setSetting` 同时写 QSettings 和 YAML）
- **现场证据**：仓库内 `ffchan_config.yaml` 仅有 5 个键（无 `history`/`doc`/`open`/`output`），但本机 `~/.config/FFChan/FFChan.conf` 中存在 `history/enabled=true`、`doc/*`、`output/name-replace` 等值。按 `Loader.cpp:143` 的读取方式，本次启动会启用 YAML 里根本没有的历史记录等配置；删除或替换 `ffchan_config.yaml` 也无法把这些键恢复默认。
- **触发条件**：任何“换配置文件/删配置重来/换机器”场景。用户以为配置文件是唯一权威，实际被隐藏的 QSettings 存覆盖。
- **修复建议**：明确单一数据源。要么 `initializeSettings` 先 `g_settings->clear()` 再 `loadYaml`，并让 `setSetting` 只写 YAML（QSettings 仅作内存容器/或换成自己维护的 `QVariantMap`）；要么反过来只用 QSettings 不写 YAML。至少要让“配置文件缺省键”等于默认值，而不是沿用旧值。
- **验证**：本机两个存储的实际内容对比；代码里 `loadYaml` 无 clear。

### P2-5 全字符串配置的坏值没有统一校验（语言、并发数、布尔、ffmpeg 路径均受影响）

- **位置与具体后果**
  - `language`：`src/app/Loader.cpp:98` → `src/core/Translator.cpp:13-20`，`setLocale` 加载失败时 `m_locale` 保持空、`m_translations` 为空，`tr()` 全部返回 key → **整个界面显示 `settings.xxx` 之类的键名**（设置页也受影响）。
  - `queue/concurrency`：`Loader.cpp:145` 用 `QString::toInt()`，`"abc"`/`"NaN"` → 0，`TaskQueueManager.cpp:360-366` 静默钳到 1（用户以为默认 2）；UI `qml/pages/SettingsPage.qml:639-645` 又把显示值钳到 1..6，而后端支持 1..8（`TaskQueueManager.h:50,72` 属性、`.cpp:360-366` 钳制），配置为 7/8 时显示与真实值不一致，动一下就变 6。
  - 布尔：`Loader.cpp:143`（`== "true"`）、`144`（`== "true"`）、`SettingsPage.qml:25,323`（`!== "false"`）、`595,615`（`=== "true"`），`True/TRUE/yes/1` 会被当成 false（历史关闭、覆盖提示关闭等）；同一类键在不同读取点的默认值语义还不一致。
  - `ffmpeg-path`：`src/services/FFmpegService.cpp:416-429`，配置非空就直接返回，**不校验文件存在/可执行**。配置从另一台机器拷贝或手改成失效路径后，所有 ffmpeg 任务/探测都失败，且不会回落到 PATH（内置 FFmpeg 关闭时尤其明显）。`verifyFFmpeg` 只在设置页/Wizard 手工调用。
- **修复建议**：在 `SettingsBridge`/`getSetting` 之上提供类型化读取（`getBool(key, def)`、`getInt(key, def, min, max)`、`getExecutablePath(key)`），非法值统一“回落默认 + qWarning”；`Translator::setLocale` 失败时回退 `zh_CN`/`en`；`ffmpegPath()` 对 configured 路径先 `QFileInfo::isExecutable()`，失败再回落 PATH。
- **验证**：读取点逐一列出，均为静态可证；并发数钳制行为与 UI 上限不一致也可直接对照代码。

### P2-6 退出时析构等待 worker，无法取消 image/doc 转换 → 关窗后进程可能长时间残留

- **位置**：`src/core/TaskQueueManager.cpp:47-51`（`m_workerPool.clear()` 只清“排队中”的 runnable，**正在执行的转换无法中断**，`waitForDone()` 阻塞到完成）；`ImageService.cpp:1353`（`waitForFinished(45000)`）、`1485`（`25000`）；`DocumentService::convertDocument` 可能拉起 LibreOffice/pandoc（超时更长）
- **触发条件**：文档转 PDF/图片或图片导出进行中关闭主窗口。窗口立刻消失，但进程在后台撑到转换结束（数秒到数十秒，大 PDF/LibreOffice 冷启动可达分钟级）；用户会以为程序卡死/重复启动。
- **修复建议**：退出流程先置取消标记并让 `convertDocument`/`exportImageWithSnapshot` 在阶段间检查；把内部 QProcess 句柄注册到队列以便 kill；给等待加超时与“正在结束任务”的提示（或允许强退）。
- **验证**：析构路径与被调用服务的阻塞等待均静态可证；未运行真实退出场景（按要求不跑构建）。

### P2-7 历史无上限 + `tasks()` 每次全量拷贝日志：长会话内存/CPU 线性增长

- **位置**：`src/core/TaskQueueManager.cpp:116-150`（`saveHistory` 全量写出，日志每条最多 `right(8192)`）、`152-179`（`loadHistory` 全量读入）、`271-289`（`tasks()` 每次 `tasksChanged` 都复制全部任务，**包含完整 log 字符串**）、`891-914`（会话内 log 截断阈值 49152→32768 单元）、`538-560/699-743`（每个任务开始/结束都发 `tasksChanged`）
- **触发条件**：开启历史 + 长期使用（数百上千条任务，每条最多 8KB 日志）→ `ffchan_history.json` 达数十 MB；启动时整体解析并驻留内存；每次任务状态变化 QML `Repeater` 模型重建并复制所有日志字符串 → 卡顿、内存上涨。
- **修复建议**：历史保留条数与总大小上限（例如最近 200 条、总日志 ≤2MB）；`tasks()` 不携带 `log`（`taskLog(id)` 已提供按需读取）；历史日志按需加载/单独文件；必要时分页。
- **验证**：代码中无任何上限；`tasks()` 每次构造完整 QVariantList。

### P2-8 损坏/异常 history 被静默清空并立即覆盖，且无备份

- **位置**：`src/core/TaskQueueManager.cpp:152-179`（`QJsonDocument::fromJson` 不检查错误，空文档 → 空数组；末尾 `178 emit tasksChanged()`）、`101-103` + 构造时连接 `tasksChanged→scheduleSaveHistory`（`38`）→ 400ms 后 `saveHistory` 写入空任务列表；`saveHistory` 用 `QSaveFile`（`146-149`）
- **触发条件**：历史文件被外部编辑坏、旧版本格式不兼容、非 FFChan 工具截断。启动时历史全部丢失，且原文件立即被空内容覆盖，无法恢复。
- **修复建议**：`fromJson` 检查 `doc.isNull()`/`error`、校验 `version` 与 `tasks` 类型；失败时把原文件备份为 `.bad` 并跳过自动保存；`loadHistory` 成功加载后再 emit，且不要无条件触发保存。
- **验证**：异常路径无任何保护，静态可证。

### P2-9 取消与 `finished` 的竞态：成功完成的任务被标为已取消并删除成品

- **位置**：`src/core/TaskQueueManager.cpp:496-519`（`cancelTask` 只置 `cancelRequested=true` 并 `kill()`）、`916-929`（`handleJobFinished`：先看 `job->cancelRequested` 就判定取消，**忽略 exitStatus/exitCode**）、`709-715`（取消分支删除 `outPath`）
- **触发条件**：ffmpeg 已正常退出（`finished(NormalExit, 0)` 事件已排队）但事件尚未分发时，用户点击取消（或队列行快速连点）。此时 `kill()` 对已退出进程无效，随后 `finished` 被取消分支处理 → 状态 `cancelled` 且删除一个已经完成的有效输出；同时 `taskCompleted` 回报失败，UI 显示“已取消”。
- **修复建议**：`handleJobFinished` 先判断 `exitStatus == NormalExit && exitCode == 0` —— 成功优先于 `cancelRequested`（或仅在 `kill()` 成功且进程为 `CrashExit` 时才按取消处理）；删除输出前确认文件在本次运行期间被修改过（与 P1-3 共用机制）。
- **验证**：判定顺序与删除路径静态可证；窗口较窄但确实存在。

---

## 三、P3（轻微 / 鲁棒性）

### P3-1 内存泄漏：`QSettings` 与 `Sysfetch` 全局对象永不释放

- **位置**：`src/app/Settings.cpp:242`（`g_settings = new QSettings()`）、`244`（`const Sysfetch *sysfetch = new Sysfetch();` 之后从未 delete）
- **影响**：进程生命周期内泄漏很小，但 `g_settings` 不析构意味着 `QSettings` 不会在析构时 `sync()`，最后一批 `.conf` 改动可能未落盘，进一步加剧 P2-4 的不可预期。
- **修复建议**：`Sysfetch` 改栈对象或 `std::unique_ptr`；`g_settings` 用 `std::unique_ptr<QSettings>` 并在 `qApp` 退出前 `sync()`（或改为不再依赖 QSettings 持久化）。

### P3-2 历史/重试丢字段：`cpuPriority` 未持久化；未知 category 直接失败

- **位置**：`src/core/TaskQueueManager.h:38`（`QueueTask::cpuPriority`）、`src/core/TaskQueueManager.cpp:116-150`（`saveHistory` 未写 `cpuPriority`）、`152-179`（`loadHistory` 未读）、`625-627`（未知 category → `finishJob(false, "未知任务类型")`）
- **影响**：重启后对历史任务点“重试”，用户选择的 `idle/low` CPU 优先级丢失（变回 normal）；历史文件里的 category 被改坏/来自未来版本时，任务启动即失败。
- **修复建议**：历史 JSON 增加 `cpuPriority` 并做白名单校验；`loadHistory` 对 category 做枚举校验，非法条目直接丢弃或标为可重跑失败。

### P3-3 日志截断按 UTF-16 单元而非字节；stderr 按 chunk 单独 UTF-8 解码会切坏多字节字符

- **位置**：`src/core/TaskQueueManager.cpp:137`（`right(8192)`）、`891-900`（`right(32768)`）、`895`（每个 `readyReadStandardError` chunk 单独 `QString::fromUtf8`）
- **影响**：AGENTS/UI 声称“日志末尾 8 KB”，实际可能是 8K～32KB 字节；跨 read 边界的 CJK/emoji 会被解成两个 `U+FFFD`（日志乱码）。实测切在代理对中间的 `right()` 不会破坏 `QJsonDocument` 序列化，故只是内容问题。
- **修复建议**：日志改为按 UTF-8 字节截断并用 `QStringDecoder` 处理跨块残留（保留尾部不完整字节到下一次拼接）；或直接按“字符数”明确文案，不再写 8KB。

### P3-4 关闭“覆盖提示”不会解除已处于 `conflict` 的任务

- **位置**：`src/core/TaskQueueManager.cpp:181-183`（`setOverwriteWarnEnabled` 只赋值，不处理现存 conflict 任务）、`392-395` 等入队路径
- **触发条件**：先在有冲突时入队（任务停在 conflict），随后在设置里关闭“覆盖提示”；新任务不再提示，但旧的 conflict 任务必须逐条点“覆盖/重命名/继续”才能继续，用户会以为开关没生效。
- **修复建议**：关闭提示时把处于 `conflict` 的任务自动转为 `queued`（并按现有目标覆盖）或明确提示“已有 N 个冲突任务待处理”。

### P3-5 `makeUniqueOutputPath` 不预留候选名（已并入 P2-2 的修复建议）

- 单独记录：`src/core/TaskQueueManager.cpp:191-204` 只查磁盘、不查队列/本次会话已分配的候选名，连续 rename 会得到同名候选；建议与 P2-2 的“已预留集合”一起修。

### P3-6 Loader 生命周期顺序、死代码与单实例对话框上下文缺失

- **位置**：`src/app/Loader.cpp:94`（`QQmlApplicationEngine engine;` 声明在所有服务之前 → 最后析构）；`121-146`（FFmpeg/Image/CodeShot/Document/TaskQueue 等服务与上下文属性）；`128,132`（image provider 持有服务裸指针）；`67-88`（`loadConfigIfExists`/`prepareEngine` 已无调用者，死代码）；`189-216`（`runSingleInstanceDialog` 未注册 `appVersion`，当前 QML 未使用但属隐患）
- **影响**：QML 引擎在服务全部销毁之后才析构，image provider 也晚于其服务销毁。当前 QML 没有 `Component.onDestruction`，未观察到崩溃，属**潜伏**的 UAF 风险；未来任何在 QML 析构期访问上下文属性/图像 provider 的改动都会踩中。
- **修复建议**：调整声明顺序或用 `std::unique_ptr` 显式在 `exec()` 返回后先销毁 `engine` 再销毁服务；删除死代码；`runSingleInstanceDialog` 与主路径共用上下文注册函数。

### P3-7 UI 线程上的阻塞式子进程调用（启动/设置页卡顿）

- **位置**：`src/core/Sysfetch.cpp:33-40`（`gsettings` `waitForFinished(300)`，`gtkThemeMode` 最多 3 次，`getSystemThemeMode` 亦有 200ms 探测）、`217-301`（`which -a` + 全 PATH 扫描）、`303-323`（`verifyFFmpeg` 最多 2s）；`src/core/ThemeManager.cpp:19-22`（构造即 `detectSystemDark()` → `Sysfetch::getSystemThemeMode()`）；`qml/pages/SettingsPage.qml:12`（`ffmpegValid` 绑定直接同步调用 `verifyFFmpeg`）、`qml/Wizard.qml:30,39`（同样在完成时调用）
- **触发条件**：首次启动/打开设置页/向导选路径时，桌面响应慢、gsettings 不存在超时、ffmpeg 路径无效（要等满 2s）。最坏启动或页面切换卡住约 1s+。
- **修复建议**：这些探测移入 worker 线程/异步（`QProcess` + 回调到 UI），或用缓存与短超时；`verifyFFmpeg` 结果缓存（路径+mtime）。

### P3-8 `AppPaths` 健壮性：`mkpath` 失败被忽略、环境变量路径不做校验、同名目录被当成配置文件

- **位置**：`src/core/AppPaths.cpp:90-104`（`QDir().mkpath(s_dataDir)` 返回值忽略；`FFCHAN_CONFIG_DIR` 相对路径原样保留，依赖进程 cwd）、`22-33`（`hasConfigFile` 对“恰好叫 `ffchan_config.yaml` 的目录”也返回 true → `configFilePath()` 指向目录，`YAML::LoadFile`/`QFile` 全部失败且无感）
- **修复建议**：检查 `mkpath`/可写性并回退用户目录；`FFCHAN_CONFIG_DIR` 用 `QDir::isAbsolutePath` 规整/拒绝；`hasConfigFile` 用 `QFileInfo::isFile`。

---

## 四、可维护性建议（非缺陷，按项目约定单独列出）

1. **注释与文档已与实现脱节**：`TaskQueueManager.cpp:464` 仍写 “image/document jobs run on the UI thread”，`502` 写 “synchronous jobs”，但代码已改为 `m_workerPool` 工作线程（`577,607`）；`AGENTS.md` 任务队列段落仍写“图像/文档任务仍在主线程同步执行，不可暂停或取消”。这不仅是文案问题——它会让后续开发误以为无需考虑线程安全（P1-1/P1-2 正是由此产生）。建议随本次 worker 化一起修正文档，并在 AGENTS 增加“worker 内禁止直接使用全局 QSettings / 服务可变成员”的约束。
2. **`Job` 裸指针 + 手写 `delete`/`deleteLater` 生命周期**：`m_jobs` 中每个 job 的创建/销毁分散在 `processNext`/`finishJob`/析构，建议用 `std::unique_ptr<Job>` + 显式状态机（queued/running/paused/finishing）收敛，减少 UAF 与重复 finish 类风险。
3. **`findTaskIndex` 线性扫描**：`taskProgress/taskStats/taskEta` 被 QML 每 400ms 每行轮询（`QueueFlyout.qml:177-186`），每次 3 次 O(n) 扫描；任务多时建议用 `QHash<int,int>` 索引或直接 `QHash<int,QueueTask*>`。
4. **进度轮询可改为推送**：目前每行一个 400ms QML `Timer` × 3 次 invokable；可在 C++ 侧合并为一条“带 id 列表的轻量进度信号”（不要退回 `tasksChanged`），既保留解耦又减少调用。
5. **`finishJob` 分支可读性**：`ok / cancelled / idx<0 / message` 组合较多，建议拆成 `finalizeTask(taskId, Outcome)`，把“删输出/发信号/补队列”分步，便于加 P1-3/P2-9 所需的“运行前快照”。
6. **两套重命名规则**：C++ `makeUniqueOutputPath` 生成 `X (1)`（`TaskQueueManager.cpp:191-204`），QML `reserveUniqueOutputPath` 生成 `X_2`（`ConvertPage.qml`），建议统一规则并放到 C++，避免同名策略漂移。
7. **配置读写白名单双份维护**：`loadYaml`/`saveYaml`（`Settings.cpp:31-105`、`113-233`）逐键重复，任何新键必须两处登记（AGENTS 已注明）但没有测试守护；且每次保存会丢注释/未知键/顺序。建议用键表驱动（`QList<SettingSpec>`）生成读写，并加“往返 round-trip”单测。
8. **测试缺口**（未运行 ctest，仅建议）：`tests/unit/tst_task_queue.cpp` 只覆盖 media 并发；缺 image/doc 并发、同路径冲突并发、history 损坏/重启归一化、`output==input`、批量抽帧任务删除、QSettings/YAML 双存储与坏值解析的用例。若本轮 worker 化保留，至少补一条“doc 转换进行中触发 detectEngines”的压力用例（配合 ASAN/TSAN 更有价值）。

---

## 五、结构摘要

| 模块 | P1 | P2 | P3 | 主要风险 |
|---|---|---|---|---|
| `TaskQueueManager`（任务并发/历史/冲突/清理） | 3 | 5 | 3 | 空槽位与串行池错配（P2-1）；失败/取消删既有文件（P1-3、P2-9）；冲突竞态（P2-2）；历史无上限与损坏覆盖（P2-7、P2-8） |
| `Settings` / `SettingsBridge`（配置持久化） | 2（P1-1、P1-7） | 3（P2-3~P2-5） | 2（P3-1、P3-4） | QSettings 单实例跨线程（P1-1）；双存储旧值泄漏（P2-4）；非原子写与坏值（P2-3、P2-5）；Windows 非 ASCII 路径（P1-7） |
| `Loader`（引擎初始化/生命周期） | 0 | 1（P2-3 相关） | 1（P3-6） | 服务先于 QML 引擎析构（潜伏 UAF）；`prepareSettings` 语义掩盖损坏配置 |
| `AppPaths`（目录解析/迁移） | 1（P1-6） | 0 | 1（P3-8） | 误重命名无关 `config.yaml`/选中只读目录（P1-6） |
| `Sysfetch`（系统/路径/删除工具） | 1（P1-5） | 0 | 1（P3-7） | 目录被当文件移入回收站（P1-5）；UI 线程阻塞探测（P3-7） |
| `ThemeManager`（主题/明暗） | 0 | 0 | 0 | KDE 取色与明暗检测实现正确（`QSettings` 逗号值已验证）；仅启动阶段有阻塞子进程（计入 P3-7） |

**优先修复顺序建议**：
1. P1-1 / P1-2（线程安全，崩溃风险，且是后续所有 worker 改动的前提）；
2. P1-4 / P1-3 / P1-5（数据丢失；建议统一改为“临时文件 + 原子替换 + 产物清单”）；
3. P1-6 / P1-7（配置目录与 Windows 路径，破坏便携性与可恢复性）；
4. P2-2 / P2-9 / P2-1（并发正确性与 UI 状态）；
5. P2-3 / P2-4 / P2-5（配置健壮性）；
6. 其余 P2/P3 与可维护性建议按迭代排期。

> 备注：本报告为静态阅读结论，未执行完整构建/ctest（按任务约束）。P1-3 的“失败早于打开输出”、P2-7 的规模效应、P3-6 的析构 UAF 属于条件/规模相关，建议修复后用针对性单测（尤其 TSAN/ASAN）确认；其余条目均可在代码中直接复核。
