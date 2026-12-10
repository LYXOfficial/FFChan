# FFChan 架构总览

> **职责**：给第一次进仓库的人和 agent 一张全局心智模型——代码怎么装配、任务怎么跑、配置从哪来。
> **什么时候读**：第一次进仓库；要改跨模块行为；排查「改 A 为什么影响 B」。
> **代码入口**：`src/main.cpp` → `src/app/Loader.cpp` → `qml/MainWindow.qml`。
> **模块细节**：本文只给骨架，具体看文末索引表与 [arch/README.md](arch/README.md)。

## 1. 进程与线程模型

- **单进程 + 子进程**：FFChan 本身是一个 Qt 进程，主线程跑事件循环、QML 渲染和所有 `Q_INVOKABLE` 调用。
- **媒体任务用子进程**：`TaskQueueManager` 用 `QProcess` 拉起 `ffmpeg`，命令行统一带 `-progress pipe:1 -nostats`；并发窗口由 `queue/concurrency` 决定（默认 2，范围 1..8）。
- **图片 / 文档转换串行**：`TaskQueueManager::m_workerPool` 线程数固定 1（`setMaxThreadCount(1)`）；调度上图片与文档共用 1 个「异步槽位」，不占媒体并发窗口。
- **大图导出例外**：超过可编辑像素预算的图片走 `enqueueImageFfmpegTask()`，是真实 FFmpeg 子进程，但调度上仍算异步槽位。
- **文档预览另有线程池**：`DocumentService::m_previewPool` 也是 1 线程（对象名 `ffchan-doc-preview`），只做页面渲染。
- **文档引擎是外部进程**：LibreOffice / WPS / Office COM / Pandoc 由文档服务拉起，环境里带 `FFCHAN_ENGINE_TOKEN`；超时或取消时按 token 杀整棵进程树。
- **Win11 右键菜单不在本进程**：`FFChanShell.dll` 由 Explorer 加载，缺失只影响 Win11 新菜单。
- Worker 线程**不读全局配置**：入队时在 UI 线程做快照（`QueueTask::ffmpegBin`、`ImageService::ExportSnapshot`），worker 只认快照。

## 2. 启动装配：`main.cpp` → `Loader` → `MainWindow` → pages

1. `main.cpp` 先处理 Linux 平台主题（`QT_QPA_PLATFORMTHEME`）并在 `QApplication` 之前调用 `QQuickStyle::setStyle("Basic")`；创建 `QApplication` 后再设应用名、窗口图标与字体。
2. 单实例锁是 `QLockFile` + `AppPaths::instanceLockPath()`，stale 30 秒；offscreen 或 `FFCHAN_ALLOW_MULTI_INSTANCE=1` 时跳过。
3. 命令行由 `ShellCli::parseCommandLine()` 解析出「文件 / `--action` / `--tray`」；抢锁失败时把请求经 `QLocalServer` 投递给已运行实例，无文件或投递失败才弹 `SingleInstanceDialog.qml`。
4. `Loader::initializeAndRunEngine()` 先 `prepareSettings(AppPaths::configFilePath())`，再按顺序构造 Translator / Sysfetch / SettingsBridge / ThemeManager / 各服务 / `TaskQueueManager`，最后才构造 `QQmlApplicationEngine`（服务先声明、后析构）。
5. `Loader.cpp` 注册 context property 与图像提供器，接上 `SettingsBridge::settingChanged` 的分发，然后 `appShell.start(engine, &settingsBridge, &taskQueue)`。
6. 有配置文件 → 加载 `qrc:/qml/MainWindow.qml`；没有 → 加载 `qrc:/qml/Wizard.qml`，向导结束时自己 `Qt.createComponent` 出主窗口并交给 `appShell.attachMainWindow()`。
7. `MainWindow.qml` = 左侧 `SidebarRail` + 右侧 7 个 `AnimatedTabContainer`：Home(0) / Convert(1) / Pictures(2) / Documents(3) / CodeShot(4) / TextCodec(5) / Settings(6)，外加全局 `DropArea`、右上角 `QueueFlyout` 和共享确认框。
8. 页面入口都收在 `MainWindow.qml`：`openInConvert()` / `openInPictures()` / `openInDocuments()` / `openInCodeShot()`；拖放与外部打开的请求统一先经过 `MainWindowDropRouter`。

## 3. QML 可见的 C++ 对象

`Loader.cpp` 用 `engine.rootContext()->setContextProperty()` 注册 13 个对象，没有注册成 QML 单例：

| 名字 | C++ 类型 | 负责 |
|---|---|---|
| `appVersion` | `QString` | 版本号（`FFCHAN_VERSION_STRING`） |
| `i18n` | `Translator` | 界面文案 `tr()`、`locale`、语言切换 |
| `sysfetch` | `Sysfetch` | 文件对话框、路径 / URL 转换、删除、序号命名、系统外观 |
| `theme` | `ThemeManager` | 主题色与语义色 token（`canvasColor`、`textColor` 等） |
| `settings` | `SettingsBridge` | 配置读写 `get()` / `set()`、棋盘格颜色 |
| `ffmpeg` | `FFmpegService` | 媒体门面：能力探测、参数、预览、播放 |
| `imageService` | `ImageService` | 图片门面：解码、变换、抠图、导出 |
| `codeShot` | `CodeShotService` | 代码截图：高亮、字体、分页、渲染 |
| `textCodec` | `TextCodecService` | 文字编码：字符 / Base / 字符集转换、自动识别、文件读写、摘要 |
| `docService` | `DocumentService` | 文档转换、预览、引擎探测 |
| `linuxFFmpegSetup` | `LinuxFFmpegSetup` | Linux 下 FFmpeg 安装 |
| `taskQueue` | `TaskQueueManager` | 任务队列与历史 |
| `appShell` | `AppShell` | 托盘、悬浮控件、右键菜单、文件路由 |

另有 3 个 `QQuickImageProvider`：`image://imgpreview`（`ImagePreviewProvider`）、`image://codeshot`（`CodeShotPreviewProvider`）、`image://fa`（QtAwesome 图标）。

这些对象只能从 QML 上下文直接引用；`.js` 逻辑模块看不到上下文属性，页面要显式把它们存成属性传进去（见 `ConvertPage.qml` 的 `ffmpegRef` / `taskQueueRef`）。

## 4. 服务层约定：门面 + 同名子目录

公共头 + 薄门面 `.cpp` 保留 `Q_PROPERTY` / `Q_INVOKABLE` 接口，实现放同名子目录。**改功能先看子目录，只读门面会找不到代码。**

| 门面 | 实现目录 | 子目录负责 |
|---|---|---|
| `src/services/FFmpegService.cpp` | `src/services/ffmpeg/` | 路径解析、能力探测、编解码矩阵、硬编、参数构建、字幕、预览 |
| `src/services/ImageService.cpp` | `src/services/image/` | 解码、变换、缩放、抠图、导出计划与编码、ICO |
| `src/services/CodeShotService.cpp` | `src/services/codeshot/` | 语言表、词法、高亮、字体回落、布局、分页、渲染 |
| `src/services/TextCodecService.cpp` | `src/services/textcodec/` | 字符表示、转义、Base、字符集、自动识别、摘要、文件探测 |
| `src/services/DocumentService.cpp` | `src/services/document/`（含 `ofd/`） | 引擎探测、格式矩阵、OOXML / ODF / PDF、OFD、暂存 |
| `src/services/LinuxFFmpegSetup.cpp` | `src/services/linuxsetup/` | 检测、发行版、下载源、winget、安装 |
| `src/core/TaskQueueManager.cpp` | `src/core/queue/` | `QueueApi`（入队 / 查询）、`QueueJobs`（执行）、`QueueOutput`（输出安全）、`QueueHistory` |
| `src/core/Sysfetch.cpp` | `src/core/sysfetch/` | FFmpeg 发现、输出命名、系统外观 |
| `src/core/ShellIntegration.cpp` | `src/core/shell/` | `ShellCli`、`ShellRegistry`、Linux 原生菜单 |
| `src/app/AppShell.cpp` | `src/app/AppShellWidget.cpp`、`src/app/AppShellLayerWidget.cpp`（同目录拆出） | 悬浮控件窗口、LayerShell 几何 |

- 子目录共享的内部结构放 `*Internal.h`，只由门面或同目录实现包含，不从别的模块 include。
- QML 页面同一约定：`qml/pages/ConvertPage.qml` 是外壳，正文在 `qml/pages/convert/`；Pictures / CodeShot / Documents / TextCodec / Settings 同理。

## 5. 一条任务从拖入到执行

1. **入口**：拖放落在 `MainWindow.qml` 的全窗口 `DropArea`，`sysfetch.localPathsFromUrls()` 把 URL 列表转成本地路径，再交给 `MainWindowDropRouter`。托盘、右键菜单、第二实例、`--action` 走 `AppShell::openFiles()` → `routeToMainWindow()` → `mainWindow.openExternalFiles()`。
2. **分流**：`ffmpeg.isMediaFile/isImageFile/isDocumentFile` 与 `codeShot.isCodeFile` 判定类型；当前页优先（在代码截图页拖代码文件就留在代码截图页），多文件取多数类型，混合时提示忽略的数量。
3. **进页面**：ConvertPage / PicturesPage 用 `requestLoadInputFile()`，DocumentsPage 用 `loadInputFile()`，CodeShotPage 用 `openCodePath()`；页面参数留在各自的 QML 模型里。
4. **入队**：页面调用 `taskQueue.enqueueFFmpegTask / enqueueImageTask / enqueueImageFfmpegTask / enqueueDocumentTask`；`QueueApi::scheduleNewTask()` 生成 id、快照 ffmpeg 路径、拒绝 `output == input`、检测目标文件与队列内路径冲突、预留输出路径，再 `emit taskEnqueued(id)`（`MainWindow.qml` 监听后自动打开队列面板）。
5. **调度与执行**：`processNext()` 按 category 分配槽位——`media` 填满并发窗口，`image` / `doc` 共用 1 个异步槽位；`dispatchTask()` 决定走子进程还是 worker 池。媒体与大图导出走 `startProcess()`（单文件输出先写同目录 `.<name>.ffchan-tmp-<id>.<ext>`，HLS / 批量抽帧等多文件输出直接原地写）；小图与文档走 worker 池，分别调 `ImageService::exportImageWithSnapshot()` 和 `DocumentService::convertDocument()`。
6. **进度**：FFmpeg 的 stdout 解析成进度 / 速度 / ETA；高频更新只发 `runningProgressChanged()` / `logRevisionChanged()`，`tasksChanged()` 留给结构变化，避免 QML 委托重建。
7. **完成**：`finishJob()` 先 `commitOutput()` 原子改名，再落 `completed` / `failed` / `cancelled` 并发 `taskCompleted()`；失败保留日志尾部，文档行还显示实际引擎（`QueueTask::engine`）。历史文件 `ffchan_history.json` 默认关闭，变化后 400 ms 防抖保存；最多 200 条任务，单条日志 8 KB、日志总预算 2 MiB。
8. **取消 / 暂停**：媒体暂停是 `SIGSTOP` / `SIGCONT`（Linux）或挂起线程（Windows），取消是 kill 子进程；图片 / 文档没有安全挂起点，不能暂停，取消是软取消——先标 cancelled，再让 `DocumentService::requestConversionAbort()` 杀引擎树。

## 6. 配置流向

1. 路径由 `AppPaths::configFilePath()` 决定：`FFCHAN_CONFIG_DIR` → `.AppImage` 同目录 → 可执行文件同目录 → `QStandardPaths::AppConfigLocation`；已有 `ffchan_config.yaml` 的目录优先。
2. 启动时 `initializeSettings()` 把 `ffchan_config.yaml` 读进内存 `SettingsStore`；系统主题色、FFmpeg 路径、默认语言 `zh_CN` 先作为默认值，再被文件覆盖。
3. YAML 读写由 `SettingsManager` + `SettingsYaml.cpp` 白名单负责：用 `QFile` + `YAML::Load`（兼容非 ASCII 的 Windows 路径），`QSaveFile` 原子写；解析失败把原文件备份成 `.bad-<yyyyMMdd-HHmmss>` 后重建。
4. 读取用 `getSetting / getSettingBool / getSettingInt`（后者会按 min/max 夹取）；写入用 `setSetting`，先做值规范化（布尔别名、widget 坐标、并发 1..8、语言），再立即整文件写回。更完整的清洗（主题模式、棋盘格色、失效的 `ffmpeg-path` 回退）在启动加载时统一做。
5. QML 通过 `settings.get() / settings.set()` 走同一套逻辑；`SettingsBridge::settingChanged` 由 `Loader.cpp` 分发到语言、主题、FFmpeg、队列并发、覆盖警告、历史开关，`AppShell` 自己监听托盘 / 悬浮控件相关的键。
6. 唯一持久化真源就是 `ffchan_config.yaml`；不要再引入 `FFChan.ini` / `FFChan.conf` / 注册表设置副本，新增键必须同时在 `SettingsYaml.cpp` 的加载与保存两处登记，键语义见 [CONFIG.md](../CONFIG.md)。

## 7. 跨模块铁律

- **界面文案**：QML 用 `i18n.tr("key")`，键必须同时存在于 `translations/en.json` 与 `zh_CN.json` 且集合相同；服务层（C++）消息是中文源文本，经 `localizeText()` 查 `translations/services_en.json`。
- **C++ 不写死界面英文**：硬件加速等选项标签由 QML 侧映射（如 `qml/components/HwAccelLabels.js`），C++ 只给稳定 id。
- **临时文件**：一律放 `.agents/_work/`（已 gitignore）；运行时输出临时文件用同目录 dotfile + 原子改名，失败只清本次产物，绝不删用户原文件。
- **并发上限**：构建 / ctest / lint 并发 ≤4 且互相串行，禁 `-j$(nproc)`、裸 `--parallel`；应用内队列默认并发 2。
- **平台同时成立**：Linux 与 Windows（x64 & ARM64）；进程暂停 / 恢复、路径、硬编探测、着色器必须两边都过一遍。
- **启动隔离**：禁止直接跑 `./build/src/FFChan`，一律 `tools/test/run-isolated.sh [--offscreen] <命令>`。
- **行为变了改文档**：开发约定改 `AGENTS.md` 或对应 `docs/arch/<主题>.md`；用户可见行为改根目录 `MANUAL.md` / `CODECS.md` / `DOCUMENTS.md` / `CONFIG.md`。不写 changelog。

## 8. 模块文档索引

| 主题 | 代码位置 | 文档 |
|---|---|---|
| 媒体转码 / 预览 / 字幕 / 硬编 | `qml/pages/convert/`、`src/services/ffmpeg/` | [arch/media.md](arch/media.md) |
| 图片工坊 | `qml/pages/pictures/`、`src/services/image/` | [arch/pictures.md](arch/pictures.md) |
| 代码截图 | `qml/pages/codeshot/`、`src/services/codeshot/` | [arch/codeshot.md](arch/codeshot.md) |
| 办公文档 / OFD / OOXML | `src/services/document/`（含 `ofd/`） | [arch/documents.md](arch/documents.md) |
| 文字编码 / Base / 字符集 / 摘要 | `qml/pages/textcodec/`、`src/services/textcodec/` | [arch/textcodec.md](arch/textcodec.md) |
| 任务队列 / 单实例 | `src/core/queue/`、`TaskQueueManager` | [arch/queue.md](arch/queue.md) |
| 常驻 / 托盘 / 悬浮控件 / 右键菜单 | `src/app/AppShell.*`、`src/core/shell/`、`src/shell/` | [arch/shell.md](arch/shell.md) |
| 设置 / 主题 / 配置真源 | `qml/pages/settings/`、`src/app/settings/`、`AppPaths` | [arch/settings.md](arch/settings.md) |
| 首次向导 / FFmpeg 安装 | `qml/wizard/`、`src/services/linuxsetup/` | [arch/wizard.md](arch/wizard.md) |
| Qt 6 / QML 坑点 | 全局 | [arch/qml-pitfalls.md](arch/qml-pitfalls.md) |
| 打包 / 安装程序 | `packaging/` | [arch/packaging.md](arch/packaging.md) |
