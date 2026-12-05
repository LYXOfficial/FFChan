# ImageService / CodeShotService 拆分方案（行为完全不变）

> 范围：`src/services/ImageService.cpp`(3378) + `ImageService.h`(191) + `src/services/CodeShotService.cpp`(3089) + `CodeShotService.h`(129)。
> 本文只做规划，**不改任何源码、不构建、不跑测试**（工作只读）。
> 行号均为当前工作区真实行号，标识符保持英文。

---

## 0. 结论摘要（先看这 8 条）

1. 两个 `.cpp` 的类方法**全部是成员函数**，只有 `FFChan::applyMotionBlur`（`ImageService.cpp:2380`）是**唯一的非成员、外部链接自由函数**——这是本仓库当前最直接的 ODR 隐患。
2. **公开头文件可以一个字都不改**：成员函数（含 `private`）可以在任意 TU 中定义，`moc` 只读头文件。因此 QML/测试的公开符号天然 100% 保留。
3. 真正的拆分成本在**匿名 namespace 的共享工具**：`ImageService.cpp` 有 20 个跨模块要用的 helper，`CodeShotService.cpp` 的 **全部 13 个结构体**（`Role/Span/Theme/LangDef/ParsedOptions/FontSet/LayoutPlan/PagePlan/...`）目前都是 TU 内私有类型，跨 TU 必须先提升到一个内部头文件。
4. `CodeShotService` 几乎是纯函数库：除 `updatePreview`(9 处 `m_`)、`setStatus`(2)、`clearStatus` 外，**所有方法 `m_` 引用数为 0**，`exportImages/layoutMetrics/languageForPath/highlightHtml/renderImage` 都不依赖任何成员状态。
5. `ImageService` 的耦合集中在**门面方法**（`loadImage` 48 处 `m_`、`activateLargeMode` 29、`clearImage` 22、`sourceInfo` 21）；**算法方法 `m_` 基本为 0**（`applyCrop/applyTransform/applyColorAdjust/applyBoxBlur/applyFilters/applyRoundedCorners/applyAlphaReplacement/scaleWithAlgorithm/processImage/writeIcoFile` 全为 0；`applyMatting` 仅 1 处 `m_strokes`，`buildLargeExportArgs` 仅 1 处 `m_sourcePath`，`previewExportCommand` 2 处，`exportImageWithSnapshot` 1 处 `m_largeSource`）。
6. `exportImageWithSnapshot`（`2880-3361`，482 行）是**最大单函数**，包含 4 条导出路径；**第一阶段只做纯移动**，不合并三条重复的 GIF palette 逻辑（`313` 自由函数、`1027` lambda、`3028` lambda 语义并不完全等价）。
7. 目标：ImageService 侧 11 个 `.cpp` + 2 个内部头（最大 ~515 行），CodeShot 侧 11 个 `.cpp` + 1 个内部头（最大 ~485 行），全部 < 600 行。
8. 拆分顺序遵循「叶子先行」：纯像素函数 → 变换 → 解码 → 导出 → 门面；每一步都可独立编译，测试目录是 glob（`tests/CMakeLists.txt:46` `CONFIGURE_DEPENDS`），新增源文件**不需要改测试 CMake**，但 `src/CMakeLists.txt` 的 `FFCHAN_CORE_SOURCES`（第 1 行起）是**显式列表，必须逐个登记**。

---

## 1. 现状事实

| 项 | 值 |
| --- | --- |
| `src/services/ImageService.cpp` | 3378 行；匿名 namespace 29–963；成员实现 965–3378 |
| `src/services/ImageService.h` | 191 行；15 个 Q_PROPERTY、16 个 Q_INVOKABLE、6 个信号、1 个公开结构体 `MattingStroke`、1 个公开聚合 `ExportSnapshot` |
| `src/services/CodeShotService.cpp` | 3089 行；匿名 namespace 33–2705；成员实现 2707–3087 |
| `src/services/CodeShotService.h` | 129 行；9 个 Q_PROPERTY、17 个 Q_INVOKABLE、2 个信号、公开方法 `renderImage`/`previewImage` |
| 编译单元归属 | 同属 `ffchan_core` 静态库（`src/CMakeLists.txt:27-28`、`21-22`，`add_library` 在第 70 行） |
| 头文件搜索根 | `target_include_directories(ffchan_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})` = `src/`（第 72 行），新增子目录**无需**改 include 路径 |
| 本机 Qt | 6.12.1；CI/打包 kit 仍有 6.8 → 版本分支必须保留 |
| 测试发现方式 | `file(GLOB ... CONFIGURE_DEPENDS)`（`tests/CMakeLists.txt:46`），单元测试与 GUI 测试都自动发现 |
| lint | `tools/lint/run_lint.py` 基于 `compile_commands.json` + `clang-tidy`（`.clang-tidy` 的 `HeaderFilterRegex: '.*src/.*'`） |

---

## 2. `ImageService.cpp` 结构逐块清单

### 2.1 匿名 namespace 常量（31–48、68–71）

| 行号 | 名称 | 职责 |
| --- | --- | --- |
| 34 | `kMaxEditablePixels = 144000000` | 可编辑上限（144 MP），超过即「仅转换」模式 |
| 40 | `kMaxSourcePixels = 400000000` | 绝对上限（400 MP） |
| 44 | `kDefaultAnimFrameBudgetBytes = 512 MiB` | 动图帧常驻内存预算 |
| 48 | `kProcessAllocationLimitMiB = 1024` | 进程级 `QImageReader::setAllocationLimit` 目标值 |
| 71 | `kMaxExportPixels = 100000000` | 单张导出像素上限（防爆内存） |

### 2.2 匿名 namespace 工具函数（逐块）

| 行号范围 | 签名 | 职责 | 备注 |
| --- | --- | --- | --- |
| 53–67 | `bool imageHasTransparentPixels(const QImage&)` | 逐像素判断是否真存在非 255 alpha | 纯函数 |
| 73–81 | `qint64 maxSourcePixels()` | 读 `FFCHAN_MAX_SOURCE_PIXELS` 测试钩子 | 纯函数（读环境） |
| 83–90 | `qint64 maxEditablePixels()` | 读 `FFCHAN_MAX_EDITABLE_PIXELS` | 同上 |
| 92–100 | `qint64 animFrameBudgetBytes()` | 读 `FFCHAN_ANIM_FRAME_BUDGET_MB` | 同上 |
| 102–113 | `void ensureProcessImageAllocationLimit()` | 函数内 static 一次性抬高分配上限 | **全进程只执行一次**，见 §10 ODR |
| 115–124 | `bool startProcess(QProcess&, program, args, QString*)` | 统一 `start + waitForStarted(5000)` 与中文错误 | 纯函数（无 Settings 依赖） |
| 129–143 | `QString processFailureMessage(QProcess&, label, timedOut)` | 把 stderr 尾部/超时/退出码归一成用户可读消息 | 纯函数 |
| 145–151 | `QString tempOutputSuffix(format)` | jpg/jpeg→jpg、空→png | 纯函数 |
| 157–168 | `bool commitTempOutput(temp, target)` | 原子替换（先 rename，失败再 remove 后 rename，目录不删） | 纯函数 |
| 172–234 | `QSize estimateExportSize(src, opts)` | 估算 crop→rotate→scale 后尺寸 | 纯函数 |
| 236–249 | `bool validateExportSize(src, opts, QString*)` | 用 `kMaxExportPixels` 拒绝超大画布 | 纯函数 |
| 251–255 | `QString formatLabel(format)` | jpg/jpeg→`JPG`，其余 `.toUpper()` | 纯函数 |
| 260–272 | `QString ffmpegScaleFlags(algo)` | Qt 算法 id → swscale flags（默认 lanczos） | 纯函数 |
| 277–283 | `QImage flippedImage(img, orientations)` | **Qt 6.9 `flipped()` / 6.8 `mirrored()` 分支** | 版本风险点，见 §10 |
| 288–311 | `QImage applyImageTransformation(src, transformation)` | 手动应用 EXIF 7 种朝向 | 纯函数 |
| 313–331 | `QString gifPaletteFilterGraph(opts, animated)` | GIF palettegen/paletteuse 滤镜串 | 与大图导出共用 |
| 333–336 | `QString resolvedFFmpegPath()` | `getSetting("ffmpeg-path")` 或 `"ffmpeg"` | **依赖全局 Settings** |
| 338–350 | `QString resolvedFFprobePath()` | 由 ffmpeg 路径推导 ffprobe（避免 `./ffprobe`） | 同上 |
| 354–365 | `double colorDistanceRgb(QRgb, QRgb)` | redmean 加权色距，归一化到 [0,441.67] | 抠图专用 |
| 367–373 | `struct BgCluster` | 边框颜色聚类累加器 | 抠图专用 |
| 379–463 | `QVector<QRgb> sampleBorderPalette(...)` | 四边不透明像素采样 + 聚类（最多 5 色） | 抠图 `ppt` 模式 |
| 465–478 | `double minPaletteDistance(px, palette, QRgb*)` | 到调色板的最小色距 | 抠图 |
| 481–525 | `void boxBlurMaskPass(...)` | 8bit 掩膜可分离 O(w*h) 滑动窗模糊 | 抠图羽化 |
| 529–587 | `void applySpatialEdgeFeather(...)` | 仅沿抠图新边向内羽化（不动原生透明像素） | 抠图 |
| 589–767 | `void applyBrushStrokes(...)` | 画笔描边 + Edge-Aware BFS 智能扩展 | 抠图 |
| 770–777 | `double catmullRomWeight(double)` | Catmull-Rom 核（a=-0.5） | 旋转采样 |
| 782–954 | `QImage rotateAffineWithAlgo(...)` | 逆向映射仿射旋转（neighbor/bilinear/bicubic/2x2 supersample） | 旋转 + 裁剪框旋转共用 |
| 956–961 | `bool isAllowedImageExt(ext)` | 27 种图片扩展名白名单 | 纯函数 |

### 2.3 类方法（按职责分组，含 `m_` 引用数）

| 分组 | 行号范围 | 方法 | 职责 | `m_` |
| --- | --- | --- | --- | --- |
| 生命周期 | 965–981 | `ImageService::ImageService` | 绑定动画 QTimer（唯一在 tick 里驱动 `processImage` 的地方） | 23 |
| 元数据 | 983–988 | `availableFormats()` | 14 个导出格式，**顺序即 QML 下拉顺序** | 0 |
| 命令预览 | 990–1125 | `previewExportCommand(opts)` | 生成用户可读 FFmpeg 命令行；Qt 直写格式返回空 | 2 |
| | 1127–1129 | `largeExportArguments(opts)` | 转调 `buildLargeExportArgs` | 0 |
| | 1131–1317 | `buildLargeExportArgs(opts)` | 仅转换模式的 FFmpeg 参数（旋转/翻转/缩放/alpha 铺底/调色板/编码器表） | 1 |
| | 1319–1347 | `sourceInfo()` | 给 QML/测试的元数据 map（含 `warning`） | 21 |
| 解码 | 1349–1489 | `decodeImageFile(...)` | QImageReader 逐帧解码 + 预算 + FFmpeg 兜底 | 0 |
| | 1491–1527 | `probeImageDimensions(path)` | 头信息探测（QImageReader → ffprobe），不解全图 | 0 |
| | 1529–1536 | `isLargeImage(path)` | 是否超可编辑预算 | 0 |
| | 1538–1600 | `decodeLargePreview(path, out, err)` | ≤640 有界预览（Qt 缩放解码 → FFmpeg） | 0 |
| 门面/状态 | 1602–1657 | `activateLargeMode(...)` | 切「仅转换」状态并广播 6 个信号 | 29 |
| | 1659–1670 | `loadLargeImage(...)` | 解码预览 + 激活 | 2 |
| | 1672–1792 | `loadImage(path)` | 入口：扩展名 → 预算 → 解码 → 提交状态（失败保持旧状态） | 48 |
| | 1794–1823 | `clearImage()` | 复位全部状态 | 22 |
| 动画 | 1825–1843 | `setCurrentFrame(int)` | 切帧 + 重算预览 | 16 |
| | 1845–1865 | `setAnimPlaying(bool)` | 播放/暂停（≤1 帧直接忽略） | 15 |
| 笔画 | 1867–1877 | `beginStroke(...)` | 新建一次画笔（keep/smart/sensitivity/radius 归一化钳制） | 1 |
| | 1879–1889 | `addStrokePoint(x,y)` | 追加点（<1e-8 距离去重） | 3 |
| | 1891–1896 | `undoStroke()` | 撤销最后一笔 | 2 |
| | 1898–1903 | `clearStrokes()` | 清空 | 2 |
| 预览 | 1905–1926 | `updatePreview(opts)` | 预览缓存 + 大图模式只做 90° 对齐变换 | 9 |
| | 1928–1935 | `pickColorAt(x,y)` | 归一化坐标取色（吸管） | 3 |
| | 1937–1941 | `currentPreview(original)` | 原始/处理后预览 | 4 |
| 变换 | 1943–1968 | `applyCrop(src, opts)` | 裁剪 + 裁剪框旋转（反向旋转后裁正） | 0 |
| | 1970–2040 | `applyTransform(...)` | 翻转 + 90° 精确变换 + 自由角旋转（scale/crop 两策略） | 0 |
| 调色/滤镜 | 2042–2245 | `applyMatting(src, opts, strokesOverride)` | 区域框 + 键色/漫水/PPT 自适应 + 羽化 + 笔画 + alpha 回写 | 1 |
| | 2247–2296 | `applyColorAdjust(...)` | 亮度/对比度/饱和度/色相 | 0 |
| | 2298–2378 | `applyBoxBlur(src, radius)` | 可分离盒式模糊（O(w*h)） | 0 |
| | **2380–2424** | **`applyMotionBlur(src, radius)`（非成员！）** | 单向运动模糊（只做水平滑窗） | 0 |
| | 2426–2548 | `applyFilters(src, opts)` | 模糊 3 算法 + USM 锐化 + 预设/色调/暗角单遍合成 | 0 |
| | 2550–2571 | `applyRoundedCorners(src, pct)` | 圆角（QPainterPath 裁剪） | 0 |
| | 2573–2595 | `applyAlphaReplacement(src, mode, color)` | 导出前 alpha 铺底（棋盘/纯色） | 0 |
| | 2597–2693 | `scaleWithAlgorithm(...)` | single_pixel/box_average/neighbor 自实现 + FFmpeg + Qt 兜底 | 0 |
| 管线 | 2695–2779 | `processImage(src, opts, forPreview, strokesOverride)` | 8 步固定顺序：裁剪→抠图→调色→滤镜→圆角→变换→圆角→缩放 | 0 |
| ICO | 2781–2858 | `writeIcoFile(...)` | 方形化 + PNG 帧 + ICO 目录（QSaveFile 原子提交） | 0 |
| 导出 | 2860–2870 | `captureExportSnapshot()` | 供后台队列使用的值快照 | 7 |
| | 2872–2878 | `exportImage(opts)` | 快照 + 写回状态/信号 | 3 |
| | 2880–3361 | `exportImageWithSnapshot(opts, snap)` | 4 条导出路径：仅转换(FFmpeg/ICO)、动图(临时帧+FFmpeg)、静态(Qt 写)、静态(FFmpeg 编码表) | 1 |
| 图像提供器 | 3363–3376 | `ImagePreviewProvider::requestImage` | `original*` / `processed*` 前缀路由 | m_service |

`exportImageWithSnapshot` 内部子结构（拆分时按此对齐，不要重排）：
`2880-2914` 输入决策（大图判定/外部输入解码）、`2916-2935` 基础帧选择、`2940-2958` 临时文件与发布 lambda、
`2960-3025` 仅转换分支（ICO 走 Qt）、`3027-3048` GIF palette lambda、`3050-3074` ICO 分支、
`3076-3080` 尺寸校验、`3083-3168` 动图分支、`3170-3185` alpha 铺底、`3187-3220` Qt 直写（bmp/ppm/png）、
`3222-3340` FFmpeg 编码器表、`3342-3360` 执行与发布。

---

## 3. `ImageService.h` 公开面（必须 100% 保留）

`Q_PROPERTY`（27–49）：`sourcePath`(27) `sourceWidth`(28) `sourceHeight`(29) `largeSource`(34) `sourcePixels`(35)
`frameCount`(36) `isAnimated`(37) `currentFrame`(38) `animPlaying`(39) `previewRevision`(40) `strokeCount`(41)
`lastMessage`(42) `lastSuccess`(43) **`loadWarning`(46)** `sourceHasAlphaPixels`(49)。

`Q_INVOKABLE`：`availableFormats`(70) `isLargeImage`(74) `largeExportArguments`(79) `previewExportCommand`(83)
`sourceInfo`(84) `loadImage`(85) `clearImage`(86) `setCurrentFrame`(87) `setAnimPlaying`(88) `updatePreview`(89)
`pickColorAt`(90) `beginStroke`(93) `addStrokePoint`(95) `undoStroke`(96) `clearStrokes`(97) `exportImage`(99)。

公开结构体：`MattingStroke`(17–23)、`ExportSnapshot`(101–109)；公开方法 `captureExportSnapshot`(110)、
`exportImageWithSnapshot`(111)、`currentPreview`(113)。
信号：`sourceChanged`(116) `currentFrameChanged`(117) `animPlayingChanged`(118) `previewChanged`(119)
`strokesChanged`(120) `statusChanged`(121)。
`ImagePreviewProvider`(180–189)。

---

## 4. `CodeShotService.cpp` 结构逐块清单

### 4.1 常量与枚举（35–59）

`kMaxCanvasDimension=5120`(35)、`kMaxCanvasPixels=32000000`(36)、`kMaxPreviewDimension=1600`(37)、
`kMinReadableFontPx=9`(40)、`kMaxAutoCanvasLongEdge=65535`(43)、`kDefaultPageHeight=5120`(45)、
`kDefaultPageLines=100`(46)、`kDefaultMaxLineWidth=1600`(47)、`kMinMaxLineWidth=200`(48)；
`enum class Role`(50–59)：`Text/Comment/Keyword/String/Number/Function/Type/Preprocessor`（8 值，与配色表一一对应）。

### 4.2 静态数据表

| 行号范围 | 名称 | 规模 | 职责 |
| --- | --- | --- | --- |
| 61–65 | `struct Span` | 3 字段 | token 区间 + 角色 |
| 67–85 | `struct Theme` | 17 字段 | 运行时配色 |
| 87–104 | `struct ThemeDef` | 15 个 `const char*` | 静态配色定义 |
| 106–130 | `themeDefs()` | **10 套**（108–127） | one-dark/dracula/monokai/github-dark/github-light/nord/solarized-dark/solarized-light/tokyo-night/catppuccin-mocha |
| 132–152 | `makeTheme()` | — | `const char*`→`QColor`；`border` 由 dark 决定（150：白 38α / 黑 30α） |
| 154–163 | `allThemes()` | static 惰性 | 单次构建 |
| 165–172 | `themeById()` | — | 未知 id 回落 `themes.first()` |
| 174–200 | `struct LangDef` | 25 字段 | 语言词法配置（关键字/类型/常量/注释/引号/各种 key 模式） |
| 202 | `words(const char*)` | — | 空格切词 |
| 204–217 | `baseLang()` | — | 语言默认值工厂 |
| 219–606 | `buildLanguages()` | **28 种语言、388 行** | cpp/c/python/javascript/typescript/java/csharp/go/rust/kotlin/swift/php/ruby/html/xml/css/json/yaml/shell/sql/markdown/toml/cmake/dockerfile/ini/makefile/powershell/plain（按 `out.append` 顺序即 QML 下拉顺序） |
| 608–611 | `allLanguages()` | static 惰性 | 单次构建 |
| 613–624 | `languageById()` | — | 未知 id 回落 `plain` |

> 实测 `baseLang()` 调用 **28 次**（cpp c python javascript typescript java csharp go rust kotlin swift php ruby html xml css json yaml shell sql markdown toml cmake dockerfile ini makefile powershell plain）；
> `AGENTS.md` 里写的「内置 22 种语言」已与代码不符，拆分时以代码为准（28），不要按 22 去裁剪。

### 4.3 词法（token）簇

| 行号范围 | 名称 | 职责 |
| --- | --- | --- |
| 626–653 | `startsWith/isIdentStart/isIdentPart/isHexDigit/listContains/appendSpan` | 词法公共小工具（`appendSpan` 负责相邻同角色合并） |
| 655–662 | `struct LexState` | 跨行状态（块注释/三引号/Markdown 围栏/CSS 块） |
| 664–804 | `lexMarkupLine` | HTML/XML 行级词法（标签名/属性/实体/注释） |
| 806–916 | `lexMarkdownLine` | Markdown（围栏/标题/引用/列表/链接/强调） |
| 918–1153 | `lexCssLine` | CSS/SCSS/SASS/LESS（选择器/属性/变量/颜色/`@` 指令） |
| 1155–1383 | `lexGenericLine` | 通用语言行级词法（注释/字符串/数字/标识符/`$var`/`@decorator`/ini/toml/yaml/make 键） |
| 1385–1402 | `expandTabs` | Tab → 空格（按 column 对齐） |
| 1404–1427 | `escapeHtml` | `& < > 空格` 转义（供 `highlightHtml`） |
| 1429–1432 | `struct PreparedText` | `lines` + 每行 `spans` |
| 1440–1458 | `libraryLanguageFor(id)` | id → QSourceHighlite 语言（**20 条映射**） |
| 1464–1480 | `roleForLibraryFormat(format)` | Monokai 颜色 → `Role`（**7 条颜色映射**，css 色块背景特判） |
| 1485–1555 | `overlayLibraryTokens(...)` | 离屏 QTextDocument 跑库，把 format range 叠加到自研 spans 之上 |
| 1557–1594 | `prepareText(code, lang, tabSize)` | CRLF 归一 → 逐行词法 → 库叠加（入口） |

### 4.4 字体簇

| 行号范围 | 名称 | 职责 |
| --- | --- | --- |
| 1682–1707 | `pickDefaultFontFamily()` | 11 个首选等宽族 → `QFontDatabase::systemFont(FixedFont)` → 首个族 |
| 1709–1715 | `makeFont(options)` | 像素字号 + Monospace + PreferAntialias |
| 1721–1742 | `fallbackFontCandidates()` | **17 个 CJK 候选**（等宽优先） |
| 1744–1750 | `findFamily()` | 大小写不敏感查族 |
| 1752 | `rawFontSupports()` | `QRawFont::supportsCharacter` 包装 |
| 1756–1784 | `pickFallbackFontFamily(primary)` | 中/日/韩三点覆盖检测 + 全表扫描（上限 256） |
| 1790–1807 | `struct FontSet` | 主/回落字体 + 各自 metrics/raw + `usesFallback()` |
| 1809–1838 | `makeFontSet(options)` | `"none"` → `NoFontMerging`；显式族 → 用之；空 → 自动挑 |
| 1841–1851 | `codePointLength/codePointAt` | 代理对安全取码点 |
| 1853–1863 | `textNeedsFallback` | 任一字缺字即 true |
| 1865–1891 | `advanceText` | 逐 run 度量（测量与绘制必须同源） |
| 1893–1925 | `drawTextRuns` | 逐 run 绘制 |
| 1927–1945 | `elideTextWithFallback` | 带省略号截断 |

### 4.5 布局簇

| 行号范围 | 名称 | 职责 |
| --- | --- | --- |
| 1947–1951 | `blendColor(front, back, w)` | 线性混色 |
| 1953–1973 | `roleColor(role, theme)` | 角色 → 颜色 |
| 1975–1981 | `measureLine(line, spans, fonts)` | 逐 span 累计宽度 |
| 1986–1999 | `struct RowLayout / LayoutRows` | 可见行（续行 lineNumber=0）+ 逻辑行数 + 截断数 + `firstRowByLine` |
| 2001–2015 | `sliceSpans` | 按区间裁 span |
| 2017–2024 | `appendRow` | 追加一行 |
| 2027–2116 | `layoutRows(...)` | nowrap 二分截断(2043–2069) / wrap 软换行(2071–2111) |
| 2118–2133 | `struct NaturalLayout` | 自然尺寸全套几何 |
| 2135–2178 | `computeNaturalLayout(...)` | 行高 1.38 倍、行号槽、标题栏高、外留白、卡片/图像尺寸 |
| 1596–1635 | `struct ParsedOptions` | 40 行选项聚合（含分页内部字段 `showTitleBar/forcedContentWidth/forcedLineNumberCount`） |
| 1637–1680 | `parseOptions(map)` | 全部 `qBound` 钳制 + 非法枚举回落；`width/height` 上限 5120 并记录 `widthClamped/heightClamped` |
| 2182–2188 | `scaleOptions(base, scale)` | 字号/padding/maxLineWidth 同倍缩放 |
| 2211–2226 | `struct LayoutPlan` | 一次渲染的全部中间态 |
| 2228–2247 | `buildPlan(map)` | parse → theme/lang/text → natural → baseSize |

### 4.6 分页簇

| 行号范围 | 名称 | 职责 |
| --- | --- | --- |
| 2193–2196 | `struct PageSlice` | 逻辑行区间 |
| 2198–2206 | `struct PagePlan` | 页数/页宽/各页高/切片/共享内容宽 + 行号位数 |
| 2209 | `computePagePlan` 前置声明 | 与 `LayoutPlan` 的循环依赖 |
| 2249–2345 | `logicalCanvasSize(...)` | 3 种画布策略（分页只按宽度 / 自动可读下限 / 显式） + 4 个警告码 `autoCanvasExpanded`(2296) `longEdgeClamped`(2308) `singleSideClamped`(2327) `pixelBudgetClamped`(2338) |
| 2347–2439 | `computePagePlan(...)` | `height` 模式按像素高贪心切页(2386–2412)、`lines` 模式按行切并均分末页(2413–2427)；`forcedContentWidth/forcedLineNumberCount` 取自整篇 |

### 4.7 渲染簇

| 行号范围 | 名称 | 职责 |
| --- | --- | --- |
| 2441–2599 | `paintNatural(options, theme, text)` | 单卡绘制：背景渐变(2475–2478)/边框/rounded 顶部强调条(2486–2498)/窗口标题栏(2500–2556)/行号 + 分隔线(2568–2594) |
| 2604–2628 | `renderCodePage(plan, slice, pages, scale, firstPage)` | 每页独立卡片；仅首页 `showTitleBar`；按 `pages.pageWidth` 等比缩放 |
| 2630–2654 | `paintPlan(plan, canvas, scale)` | 画布合成（等比居中） |
| 2656–2703 | `renderWithPreviewLimit(...)` | 预览/导出一体入口（预览限 1600，导出限 0=不限） |

### 4.8 类方法（`m_` 引用数）

| 行号范围 | 方法 | 职责 | `m_` |
| --- | --- | --- | --- |
| 2707 | 构造函数 | 空 | 0 |
| 2709–2718 | `languages()` | id+name 列表（顺序即下拉顺序） | 0 |
| 2720–2739 | `themes()` | 含 10 个颜色字段 | 0 |
| 2741–2755 | `frames()` | plain/rounded/window | 0 |
| 2757–2764 | `fontFamilies()` | 系统族 + 首选族前插 | 0 |
| 2766 | `defaultFontFamily()` | 转调 | 0 |
| 2768–2771 | **`fallbackFontFor(family)`** | 空族回车默认族再挑回落 | 0 |
| 2773–2780 | `resolvedFallbackFont(family, setting)` | `"none"`→空；显式→原样；空→自动 | 0 |
| 2782–2803 | `updatePreview(options)` | 渲染 ≤1600 预览并写 6 个成员 | **9** |
| 2805–2853 | `exportImages(options, path)` | 单页直写；多页用 `Sysfetch::formatIndexedStem` 命名 | 0（经 `setStatus` 间接） |
| 2855–2857 | `exportImage(options, path)` | 兼容包装 | 0 |
| 2859–2884 | `layoutMetrics(options)` | 11 个确定性指标键 | 0 |
| 2886–2900 | `copyToClipboard(options)` | 全尺寸渲染 + 剪贴板 | 0 |
| 2902–2989 | `languageForPath(path)` | 文件名表(2907–2914，6 条) + 后缀表(2923–2986，62 条) | 0 |
| 2991–2998 | `isCodeFile(path)` | `languageForPath != "plain"` | 0 |
| 3000–3032 | `readCodeFile(path)` | ≤512 KB(3009) + 拒绝 NUL(3021) + `errorKey` 语义 | 0 |
| 3034–3059 | `highlightHtml(...)` | >300000 字符返回空(3038)；逐 token `<span>` | 0 |
| 3061 | `clearStatus()` | 转调 | 0 |
| 3063–3065 | `renderImage(options)` | `renderWithPreviewLimit(...,0,...)` | 0 |
| 3067–3080 | `CodeShotPreviewProvider::requestImage` | 预览图按需缩放 | m_service |
| 3082–3087 | `setStatus(msg)` | 去重后发 `statusChanged` | 2 |

---

## 5. `CodeShotService.h` 公开面（必须 100% 保留）

`Q_PROPERTY`：`previewRevision`(23) `previewWidth`(24) `previewHeight`(25) `naturalWidth`(26) `naturalHeight`(27)
`pageCount`(29) `lastMessage`(30) `previewWarning`(34) `previewWarningCodes`(37)。
`Q_INVOKABLE`：`languages`(53) `themes`(54) `frames`(55) `fontFamilies`(56) `defaultFontFamily`(57)
**`fallbackFontFor`(61)** `resolvedFallbackFont`(64) `highlightHtml`(68) `languageForPath`(72) `isCodeFile`(73)
`readCodeFile`(74) `updatePreview`(77) `exportImages`(81) `exportImage`(84) `copyToClipboard`(85) `clearStatus`(86)
`layoutMetrics`(90)。
公开方法：`renderImage`(94)、`previewImage`(97)；信号 `previewChanged`(100) `statusChanged`(101)；
`CodeShotPreviewProvider`(118–127)。

---

## 6. 公开符号保全清单（grep 证据）

### 6.1 QML 实际调用（`qml/`，4 个文件）

| 文件 | 引用数 | 说明 |
| --- | --- | --- |
| `qml/pages/PicturesPage.qml` | 69 处 `imageService.` | 含 `availableFormats`(121) `sourceHasAlphaPixels`(230) `previewExportCommand`(615) `isLargeImage`(631) `largeExportArguments`(634) `pickColorAt`(1127,1141) `loadWarning`(1743,1764) `image://imgpreview/processed`(1104,1571) `image://imgpreview/original`(1551) |
| `qml/pages/CodeShotPage.qml` | 97 处 `codeShot.` | `previewRevision`(644,688,689) `image://codeshot/preview`(689) `resolvedFallbackFont`(16) |
| `qml/components/FontPicker.qml` | 1 | `codeShot.fontFamilies()`(32) |
| `qml/MainWindow.qml` | 3 | `codeShot.isCodeFile()`(29,125,129) — 拖入路由 |

QML 用到的 `CodeShot` 方法（带括号调用，实测）：`copyToClipboard` `defaultFontFamily` `exportImages`
`fontFamilies` `highlightHtml` `isCodeFile` `languages` `readCodeFile` `resolvedFallbackFont` `themes` `updatePreview`。
QML 用到的 `CodeShot` 属性：`previewRevision previewWidth previewHeight naturalWidth naturalHeight pageCount
lastMessage previewWarning previewWarningCodes`。`codeShot.frames()` 目前**无 QML 调用**（仅测试），但仍是公开 API，保留。

### 6.2 测试实际调用

| 测试文件 | 行数 | 关键符号 |
| --- | --- | --- |
| `tests/unit/tst_image_service.cpp` | 2612 | （以下调用计数为 `tst_image_service`+`tst_image_large`+`tst_image_extreme`+`tests/gui` 合并统计）`loadImage`(98) `currentPreview`(87) `exportImage`(79) `updatePreview`(68) `lastMessage`(110) `lastSuccess`(30) `beginStroke`(16) `frameCount`(13) `currentFrame`(11) `sourceWidth`(10) `strokeCount`(8) `setAnimPlaying`(8) `pickColorAt`(5) `sourceHasAlphaPixels`(5) `setCurrentFrame`(4) `sourceInfo`(3) `loadWarning`(3) `previewRevision`(2) `availableFormats`(1)；`ImagePreviewProvider`(386,1334)；信号 `sourceChanged/statusChanged/previewChanged/currentFrameChanged/strokesChanged` |
| `tests/unit/tst_image_large.cpp` | 355 | `isLargeImage`(60) `largeExportArguments`(105,137) `loadWarning`(59,339) + 断言 FFmpeg 参数串 `scale=320:240`(108) `flags=lanczos`(109) `transpose=1`(139) `scale=240:320`(140) + 环境钩子 `FFCHAN_MAX_EDITABLE_PIXELS`(51,84,124,198,233,270,294) `FFCHAN_MAX_SOURCE_PIXELS`(322) |
| `tests/unit/tst_image_extreme.cpp` | 1618 | `currentPreview`(416,420,557,566,1157,1163,1319,1522,1526) 等 |
| `tests/unit/tst_codeshot.cpp` | 1181 | `renderImage`(25) `languageForPath`(19) `previewHeight/Width`(25) `highlightHtml`(13) `updatePreview`(12) `pageCount`(8) `previewImage`(6) `exportImages`(6) `fallbackFontFor`(5) `layoutMetrics`(4) `readCodeFile`(3) `previewWarningCodes`(3) `frames`(1) |
| `tests/gui/tst_codeshot_ui.cpp` | 312 | `CodeShotPreviewProvider`(163)、`previewRevision`(177) |
| `tests/gui/tst_qml_smoke.cpp` | — | `ImagePreviewProvider`(529)、`CodeShotPreviewProvider`(530)、按名读属性：`imageService` 侧 `isAnimated lastMessage lastSuccess loadWarning sourceWidth largeSource`；`codeShot` 侧 `naturalHeight naturalWidth previewHeight previewWidth previewRevision`；`loadWarning`(1491) |

### 6.3 只被 `src/` 使用的公开 API（不在 QML/测试中，但**必须保留**）

`ImageService::captureExportSnapshot` / `exportImageWithSnapshot` / `ExportSnapshot`：
唯一调用点 `src/core/TaskQueueManager.cpp:1059-1064`（后台批量导出，跨线程按值快照）。
`TaskQueueManager.h:24` 前置声明 `class ImageService;`，`TaskQueueManager.cpp:4` 包含头文件——**头文件路径不得变动**。

### 6.4 结论

**`ImageService.h` 与 `CodeShotService.h` 保持逐字节不变**：本方案只移动 `.cpp` 中的定义，
`Q_PROPERTY`/`Q_INVOKABLE`/信号/结构体/QML 上下文属性名（`Loader.cpp:203,205`）/图像提供器 id
（`imgpreview` `codeshot`，`Loader.cpp:204,206`）全部不受影响。

---

## 7. 无状态工具簇与 `m_` 耦合矩阵

### 7.1 ImageService 侧

| 工具簇 | 成员/函数 | `m_` 依赖 | 可独立模块 |
| --- | --- | --- | --- |
| 像素谓词 | `imageHasTransparentPixels` | 无 | `ImageInternal` |
| 预算/限制 | `maxSourcePixels` `maxEditablePixels` `animFrameBudgetBytes` `ensureProcessImageAllocationLimit` `kMaxExportPixels` | 无（读环境变量/全局 API） | `ImageInternal` |
| 进程 I/O | `startProcess` `processFailureMessage` `resolvedFFmpegPath` `resolvedFFprobePath` | 无（`resolvedFFmpegPath` 读 `getSetting`） | `ImageInternal` |
| 文件读写 | `tempOutputSuffix` `commitTempOutput` `formatLabel` | 无 | `ImageInternal` |
| 几何/尺寸 | `estimateExportSize` `validateExportSize` | 无 | `ImageInternal` |
| 色彩 | `colorDistanceRgb` `BgCluster` `sampleBorderPalette` `minPaletteDistance` | 无 | 抠图模块 |
| 掩膜 | `boxBlurMaskPass` `applySpatialEdgeFeather` `applyBrushStrokes` | 无（`strokes` 由参数传入） | 抠图模块 |
| 旋转采样 | `catmullRomWeight` `rotateAffineWithAlgo` | 无 | 变换模块 |
| EXIF 旋转 | `flippedImage` `applyImageTransformation` | 无 | `ImageInternal`（解码与变换都用） |
| ICO 编码 | `writeIcoFile` | 无（调 `scaleWithAlgorithm` 成员） | ICO 模块 |
| 格式表 | `isAllowedImageExt` `availableFormats` 列表 `ffmpegScaleFlags` `gifPaletteFilterGraph` | 无 | `ImageInternal`/导出 |

> 关键事实：**`decodeImageFile`(141 行)、`probeImageDimensions`、`decodeLargePreview`、`isLargeImage` 的 `m_` 引用数都是 0**，
> 它们只需要 `filePath` + 全局 Settings 就能工作；`m_` 只出现在把它们的结果写回状态的门面里。

### 7.2 CodeShotService 侧

| 工具簇 | 行号 | `m_` 依赖 | 可独立模块 |
| --- | --- | --- | --- |
| 主题表 | 61–172 | 0 | `CodeTheme.cpp` |
| 语言表 | 174–624 | 0 | `CodeLanguage.cpp` |
| 词法 token | 626–1594 | 0 | `CodeLexer*.cpp` + `CodeHighlightLibrary.cpp` |
| 选项解析 | 1596–1680 | 0 | `CodeLayout.cpp` |
| 字体/度量 | 1682–1945 | 0 | `CodeFonts.cpp` |
| 布局测量 | 1975–2247 | 0 | `CodeLayout.cpp` |
| 分页 | 2193–2439 | 0 | `CodePaging.cpp` |
| 渲染 | 2441–2703 | 0 | `CodeRender.cpp` |
| 文件识别 | 2902–3032 | 0 | `CodeFileTypes.cpp` |
| 状态 | 2782–2803、3082–3087 | 9 / 2 | 留在门面 |

> 结论：CodeShot 侧**只有 `updatePreview`/`setStatus`/`clearStatus` 是"有状态"的**，
> 其余全部只依赖参数，跨 TU 拆分不需要任何成员访问授权。

---

## 8. 目标文件划分

### 8.1 ImageService（`src/services/`）

| 目标文件 | 内容（真实行号来源） | 预计行数 | 类型 |
| --- | --- | --- | --- |
| `services/ImageService.cpp`（门面，保留） | 965–988、1319–1347、1602–1823、1825–1903、1905–1941、2860–2878、3363–3376 | ~450 | 纯移动（原文件瘦身） |
| `services/image/ImageInternal.h` | §9.1 的声明清单 | ~95 | **新增内部头** |
| `services/image/ImageInternal.cpp` | 34–48、53–168、172–255、260–272、277–311、313–350、956–961 | ~320 | 纯移动 |
| `services/image/ImageDecode.cpp` | 1349–1600（`decodeImageFile` `probeImageDimensions` `isLargeImage` `decodeLargePreview`） | ~285 | 纯移动 |
| `services/image/ImageTransform.cpp` | 1943–2040 + 770–777 + 782–954（`applyCrop` `applyTransform` `catmullRomWeight` `rotateAffineWithAlgo`） | ~305 | 纯移动（helper 随使用者一起进新 TU 的匿名 namespace） |
| `services/image/ImageAdjustments.cpp` | 2247–2296、2298–2378、**2380–2424**、2426–2548、2550–2571 | ~350 | 纯移动（`applyMotionBlur` 一并搬入并**降为文件内 static/匿名 namespace**） |
| `services/image/ImageMatting.cpp` | 2042–2245 + 354–373 + 379–525 + 529–587 | ~455 | 纯移动 |
| `services/image/ImageMattingBrush.cpp` | 589–767（`applyBrushStrokes`） | ~200 | 纯移动 |
| `services/image/ImageMattingInternal.h` | `double colorDistanceRgb(QRgb, QRgb);` | ~15 | **新增（仅因 Brush 拆分）** |
| `services/image/ImageResize.cpp` | 2597–2693（`scaleWithAlgorithm`） | ~130 | 纯移动 |
| `services/image/ImagePipeline.cpp` | 2695–2779（`processImage`） | ~110 | 纯移动 |
| `services/image/ImageExportPlan.cpp` | 990–1129、1131–1317（`previewExportCommand` `largeExportArguments` `buildLargeExportArgs`） | ~360 | 纯移动 |
| `services/image/ImageExport.cpp` | 2872–2878、2880–3361（`exportImage` `exportImageWithSnapshot`） | ~515 | 纯移动（**首个 >500 行文件，仍 <600**） |
| `services/image/ImageIco.cpp` | 2781–2858（`writeIcoFile`） | ~100 | 纯移动 |

> `applyAlphaReplacement`(2573–2595，`m_`=0，唯一调用点在导出的 3107/3181) 归 `ImageExport.cpp`。

### 8.2 CodeShotService（`src/services/`）

| 目标文件 | 内容（真实行号来源） | 预计行数 | 类型 |
| --- | --- | --- | --- |
| `services/CodeShotService.cpp`（门面，保留） | 2707–2884、2886–2900、3034–3065、3067–3087 | ~255 | 纯移动 |
| `services/codeshot/CodeShotInternal.h` | §9.2 的 13 个结构体 + 声明 | ~230 | **新增内部头（本方案最大结构改动）** |
| `services/codeshot/CodeTheme.cpp` | 61–172、1947–1973 | ~150 | 纯移动 |
| `services/codeshot/CodeLanguage.cpp` | 174–624 | ~470 | 纯移动 |
| `services/codeshot/CodeFileTypes.cpp` | 2902–3032（`languageForPath` `isCodeFile` `readCodeFile`） | ~150 | 纯移动 |
| `services/codeshot/CodeLexer.cpp` | 626–662、664–804、806–916、1385–1427、1557–1594（`prepareText`） | ~385 | 纯移动 |
| `services/codeshot/CodeLexerGeneric.cpp` | 918–1153、1155–1383 | ~485 | 纯移动 |
| `services/codeshot/CodeHighlightLibrary.cpp` | 1440–1480、1485–1555 | ~135 | 纯移动（`qsourcehighliter.h` 只出现在此文件） |
| `services/codeshot/CodeFonts.cpp` | 1682–1945 | ~270 | 纯移动 |
| `services/codeshot/CodeLayout.cpp` | 1596–1680、1975–2247、2249–2345 | ~450 | 纯移动 |
| `services/codeshot/CodePaging.cpp` | 2347–2439 | ~115 | 纯移动 |
| `services/codeshot/CodeRender.cpp` | 2441–2703 | ~290 | 纯移动 |

**合计**：ImageService 侧 11 个 `.cpp`（最大 ~515）+ 2 个内部头；CodeShot 侧 11 个 `.cpp`（最大 ~485）+ 1 个内部头。
所有文件均 < 600 行；`ImageExport.cpp`（515）与 `CodeLexerGeneric.cpp`（485）是下次再拆的候补，
但**不要**在本轮顺带拆 `exportImageWithSnapshot`（见 §11）。

---

## 9. 内部头文件设计

### 9.1 `services/image/ImageInternal.h`

```cpp
namespace FFChan::image_detail {
// 预算/限制（kMaxExportPixels 用 inline constexpr，避免 ODR）
inline constexpr qint64 kMaxExportPixels = 100000000;
qint64 maxSourcePixels();
qint64 maxEditablePixels();
qint64 animFrameBudgetBytes();
void ensureProcessImageAllocationLimit();          // 定义只在 ImageInternal.cpp，保持“全进程一次”
bool imageHasTransparentPixels(const QImage &);
bool isAllowedImageExt(const QString &ext);
QString resolvedFFmpegPath();
QString resolvedFFprobePath();
bool startProcess(QProcess &, const QString &, const QStringList &, QString *);
QString processFailureMessage(QProcess &, const QString &, bool);
QString tempOutputSuffix(const QString &);
bool commitTempOutput(const QString &, const QString &);
QString formatLabel(const QString &);
QString ffmpegScaleFlags(const QString &);
QImage flippedImage(const QImage &, Qt::Orientations);
QImage applyImageTransformation(const QImage &, QImageIOHandler::Transformations);
QString gifPaletteFilterGraph(const QVariantMap &, bool);
QSize estimateExportSize(const QSize &, const QVariantMap &);
bool validateExportSize(const QSize &, const QVariantMap &, QString *);
} // namespace
```

要点：
- 头文件只 `#include <QImage> <QSize> <QString> <QStringList> <QVariantMap> <QImageIOHandler> <Qt>`，`class QProcess;` 前置声明。
- `ImageService.h` **不包含**此头（保持公开头零改动）；`MattingStroke` 由各 `.cpp` 自己 `#include "services/ImageService.h"`。
- `resolvedFFmpegPath()` 的定义留在 `ImageInternal.cpp` 并包含 `app/Settings.h` → 其余 10 个调用点不再需要 `Settings.h`。

### 9.2 `services/codeshot/CodeShotInternal.h`

必须搬入（原来是匿名 namespace 的 TU 私有类型）：
`Role` `Span` `Theme` `ThemeDef` `LangDef` `PreparedText` `LexState` `ParsedOptions` `FontSet` `RowLayout`
`LayoutRows` `NaturalLayout` `PageSlice` `PagePlan` `LayoutPlan` + 9 个 `inline constexpr` 常量。

跨 TU 函数声明（按所属文件分组，便于 review）：
- `themeDefs/allThemes/themeById/blendColor/roleColor`
- `allLanguages/languageById`
- `languageForPath`
- `prepareText/escapeHtml`
- `mergeLibraryTokens(const QString &id, PreparedText &)` — **签名刻意不出现 `QSourceHighlite` 类型**，把第三方头关在 `CodeHighlightLibrary.cpp` 里
- `pickDefaultFontFamily/makeFont/pickFallbackFontFamily/makeFontSet/textNeedsFallback/advanceText/drawTextRuns/elideTextWithFallback`
- `parseOptions/measureLine/layoutRows/computeNaturalLayout/scaleOptions/buildPlan/logicalCanvasSize`
- `computePagePlan`
- `paintNatural/renderCodePage/paintPlan/renderWithPreviewLimit`

命名空间建议：`namespace FFChan::codeshot`（而不是直接塞进 `FFChan`）。理由：`Theme`/`Span`/`ParsedOptions` 是极通用名，
今天 `src/` 内没有 `FFChan::Theme`（只有 `ThemeManager`），但放进 `FFChan` 顶层会留下未来冲突口子。
这些都是 TU 私有类型，改命名空间**不改变任何对外行为**。

---

## 10. 风险点

### 10.1 Qt 版本差异（Qt 6.8 vs 6.9+）

- **唯一版本分支**：`ImageService.cpp:274-283` `flippedImage()`
  ```cpp
  #if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return image.flipped(orientations);
  #else
    return image.mirrored(orientations.testFlag(Qt::Horizontal), orientations.testFlag(Qt::Vertical));
  #endif
  ```
  本机 Qt 6.12.1 走 `flipped()`；CI/打包 kit 仍可能是 6.8（`.clang-tidy` 注释明确提到 Qt 6.8 头文件）。
  **搬迁时必须逐字保留 `#if` 与两条分支**，否则 6.8 构建直接编译失败（`QImage::flipped` 不存在）。
- 其余 API 无版本分支，但拆分后每个新 TU 必须**显式**包含自己用到的 Qt 头（现在靠单个 TU 的 25 个 include 兜底）：
  例子：`QDataStream/QBuffer`（仅 ICO）、`QTemporaryDir/QTextStream`（仅动图导出）、`QQueue`（抠图漫水/智能 BFS）、
  `QPainterPath/QPen`（圆角、画笔掩膜、卡片）、`QtMath`（`qCeil/qDegreesToRadians`）、`<algorithm>`（`std::sort/std::swap/std::min`）、
  `<cmath>`、`<memory>`（`std::unique_ptr`）、`<optional>`（`FontSet`/`libraryLanguageFor`）、`<utility>`。
  漏 include 在 GCC 上通常直接报错（不是静默），但会浪费一轮构建。

### 10.2 静态表

- `ImageService::availableFormats()`（984–987，14 项）与 `isAllowedImageExt`（957–959，27 项）是**两张不同的表**，语义不同
  （前者是导出目标，后者是导入白名单），不要合并；顺序影响 QML 下拉（`PicturesPage.qml:121`）。
- CodeShot：`themeDefs`(10)、`buildLanguages`(22)、`libraryLanguageFor`(20)、`roleForLibraryFormat`(7 色)、
  `fallbackFontCandidates`(17)、`pickDefaultFontFamily` 的 preferred(11)、`languageForPath` 的 byFileName(6)/bySuffix(62)。
  这些全部是 `static`/函数内 static，**线程安全的一次性初始化**；若提升到 `inline` 函数必须保持"函数内 static"写法
  （C++17 保证 inline 函数内 static 在程序内唯一），不要改成全局变量（会引入静态初始化顺序问题）。
- `roleForLibraryFormat` 的 7 个颜色硬编码的是 **QSourceHighlite Monokai 主题**的取色。若未来升级 vendored 库，
  这张表与 `libraryLanguageFor` 的枚举**必须一起 review**——拆分时把它和 `overlayLibraryTokens` 放同一文件（`CodeHighlightLibrary.cpp`）正是为此。

### 10.3 测试依赖的具体数值/字符串

拆分是纯移动，理论上不会碰这些；但**任何"顺手优化"都会撞上**：

| 断言 | 位置 |
| --- | --- |
| `rows == 3`（nowrap 截断） | `tst_codeshot.cpp:815` |
| `truncatedLines == 1`、`rows == 1` | `tst_codeshot.cpp:838-839` |
| `pageCount == 3`、每页等宽 | `tst_codeshot.cpp:904,922-923,962,975` |
| 画布 `5120x100`、`480x240`、`640x480`、`10x10` | `tst_codeshot.cpp:296,322,243,303` |
| 警告码 `singleSideClamped` | `tst_codeshot.cpp:641` |
| FFmpeg 参数串 `scale=320:240` / `flags=lanczos` / `transpose=1` / `scale=240:320` | `tst_image_large.cpp:108-111,139-140` |
| 用户消息子串 `超过` / `过大` / `仅加载` / `尺寸` / `超大图片` | `tst_image_large.cpp:326,339`；`tst_image_service.cpp:2124,2160,2604` |
| ICO 默认尺寸 `{16,32,48,64,128,256}`、非法尺寸过滤 `{8,512,16,16}` | `tst_image_service.cpp:1756,1783,1797` |
| 环境钩子 `FFCHAN_MAX_SOURCE_PIXELS` / `FFCHAN_MAX_EDITABLE_PIXELS` / `FFCHAN_ANIM_FRAME_BUDGET_MB` | `tst_image_service.cpp:2112-2119,2145-2152`；`tst_image_large.cpp`；`tst_qml_smoke.cpp:1481` |

→ 因此 `maxSourcePixels/maxEditablePixels/animFrameBudgetBytes` 必须**原样**搬进 `ImageInternal.cpp`，
且 `activateLargeMode` 里的中文文案（1643–1647）与 `loadImage` 的警告文案（1728–1732）必须**逐字**保留。

### 10.4 CMake / 构建系统

- `src/CMakeLists.txt` 第 1 行起的 `FFCHAN_CORE_SOURCES` 是**显式列表**（`services/ImageService.cpp` 在 27、
  `CodeShotService.cpp` 在 21）：**每个新增 `.cpp` 和 `.h` 都要登记**（`.h` 也登记，保持现有风格）。
- 无需新增 include 目录：`target_include_directories(ffchan_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})`（第 72 行 = `src/`），
  所以 `#include "services/image/ImageInternal.h"` 直接可用。
- `tests/` 是 glob（`tests/CMakeLists.txt:46 CONFIGURE_DEPENDS`）→ **测试无需任何改动**。
- lint 依赖 `compile_commands.json`：新增文件后必须重新配置（`cmake -B build ...`）再跑
  `python3 tools/lint/run_lint.py --cpp`，否则新文件不会进 `g++ -fsyntax-only` 与 `clang-tidy`（假绿）。
- 构建/测试命令遵守 `AGENTS.md`：并发 ≤4，且"构建 → 测试 → lint"**串行**，不要并发。
- LTO/`-ffunction-sections`、`-Wl,--gc-sections`、strip 都只对整个静态库生效，拆文件不影响产物体积目标。

### 10.5 ODR / 链接

1. **`FFChan::applyMotionBlur`（2380）是唯一外部链接的自由函数**（其余全部是成员或在匿名 namespace 内）。
   它目前只在 `ImageService.cpp` 一个 TU 里定义，所以没问题；一旦有人把它放进内部头文件而**不加 `inline`**，
   `ImageInternal.cpp` + `ImageAdjustments.cpp` 同时包含就会**重复定义链接错误**。
   建议：搬到 `ImageAdjustments.cpp` 的匿名 namespace（或加 `static`），并从函数指针可见面消失——行为不变（无任何头文件声明它）。
2. 匿名 namespace helper 若被 ≥2 个新 TU 需要，**必须只定义一次 + 头文件声明**，不要复制到多个 TU：
   复制能编过（内部链接），但会静默产生多份实现（后续修 bug 只改一份 → 行为漂移）。
   需要"只定义一次"的清单就是 §9.1 的 19 个函数。
3. `ensureProcessImageAllocationLimit()` 的函数内 static 语义是"**进程内只执行一次**"。若复制到 2 个 TU 会变成
   "每 TU 一次"——当前实现是幂等的（只在 `allocationLimit() < 1024` 时上调），所以行为不变，但语义退化；
   保持单一定义（`ImageInternal.cpp`）即可避免讨论。
4. 结构体提升到 `CodeShotInternal.h` 后，`Theme/LangDef/...` 从 TU 私有变为 `FFChan::codeshot::*`：
   只需保证**只有一个头文件定义它们**，且不要在任何 `.h` 里写 `Q_OBJECT`（会牵动 AUTOMOC，且这些是纯数据体）。
5. 静态数据（`themeDefs()` 等的函数内 static）跨 TU 通过 `inline`/单一定义共享，**不得**改成 `extern` 全局可写变量
   （会打破线程安全初始化保证，且导出任务在 worker 线程中执行）。
6. `ImageService::exportImageWithSnapshot` 在**后台线程**执行（`TaskQueueManager.cpp:1059-1064` 的 worker）。
   拆分时**不要**给 `image_detail` 引入任何可变全局/静态缓存（现在一个都没有，保持这个性质）。
   `resolvedFFmpegPath()` 已经从 worker 线程读 `getSetting`（既有行为，不是本次引入）。

### 10.6 语义陷阱（拆分时最容易"手滑"的点）

- `processImage` 的 8 步**顺序**就是行为：裁剪 → 抠图 → 调色 → 滤镜 → 圆角(可选,跟随旋转) → 变换 → 圆角(可选,不跟随) → 缩放。
  圆角在旋转**前**用的是 `preRotateMinDim`，旋转**后**要按比例重算 `percentAfter`（2732–2746）——不要"简化"。
- `exportImageWithSnapshot` 里**三份** GIF palette 逻辑语义不同：
  `gifPaletteFilterGraph`（313，自由函数，大图分支用）、`1027-1043`（`previewExportCommand` 内的 lambda）、
  `3028-3048`（`exportImageWithSnapshot` 内的 lambda，读 `effectiveOpts`）。**纯移动阶段禁止合并**。
- `previewExportCommand` 的 Qt 直写短路列表（1016–1025）决定"预览命令为空"，与真实执行路径必须一致；
  移动时保持顺序（`ico/bmp/ppm` → `png non-indexed8` → `jpg progressive without jpegtran`）。
- `estimateExportSize` 的 rotate 分支（184–201）区分"整 90° 交换宽高"与"自由角包围盒"，直接影响 `validateExportSize` 的拒绝边界。
- `applyMatting` 的 `origAlpha` 语义（2070–2080）：Keep 画笔必须恢复到**原始** alpha，绝不能把原生透明区涂黑；
  这条被 `tst_image_service.cpp:1150,1175,1199` 三个用例钉死。
- `qBound`/`qMax`/`qRound` 的钳制常量（如 blur `1..25`、`rotateDeg` 吸附 `1e-6`、`hueShift` 取模 360）都是行为，不是风格。

---

## 11. 拆分顺序（每步可独立编译）与 commit 切分

### 11.0 前置（不计入提交）

1. 记录基线：`tools/test/build_tests.sh tst_image_service tst_image_large tst_image_extreme tst_codeshot` 后串行跑
   `tst_image_service` `tst_image_large` `tst_image_extreme` `tst_codeshot` `tst_codeshot_ui` `tst_qml_smoke`（并发 ≤4）。
2. 记下 `wc -l` 与 `ctest -N` 数量，作为"行为不变"的对照。

### 11.1 ImageService 侧（先易后难）

| 步 | commit | 内容 | 独立性验证 |
| --- | --- | --- | --- |
| I0 | `refactor(image): 提取 image_detail 共享工具` | 新增 `ImageInternal.h/.cpp`（§9.1 的 19 个函数，**逐字搬**），`ImageService.cpp` 删除定义并 include 头；`applyMotionBlur` 暂不动 | `tst_image_service` `tst_image_large` `tst_image_extreme` 全绿 |
| I1 | `refactor(image): 拆出 ImageTransform` | 1943–2040 + 770–954 搬到 `ImageTransform.cpp` | 同上 + `tst_image_extreme` |
| I2 | `refactor(image): 拆出 ImageAdjustments` | 2247–2571 + `applyMotionBlur`（降为内部链接） | 同上 |
| I3 | `refactor(image): 拆出 ImageMatting` | 2042–2245 + 354–587 到 `ImageMatting.cpp`，新增 `ImageMattingInternal.h` | `tst_image_service` 抠图 6 例 |
| I4 | `refactor(image): 拆出 ImageMattingBrush` | 589–767 | 同上 |
| I5 | `refactor(image): 拆出 ImageDecode` | 1349–1600 | `tst_image_large`（环境钩子）+ `tst_image_extreme` |
| I6 | `refactor(image): 拆出 ImageResize` | 2597–2693 | `tst_image_service` 缩放/ICO 用例 |
| I7 | `refactor(image): 拆出 ImagePipeline` | 2695–2779 | 全量 image 测试 |
| I8 | `refactor(image): 拆出 ImageExportPlan` | 990–1317 | `tst_image_large:105,137` |
| I9 | `refactor(image): 拆出 ImageExport` | 2872–3361 + 2573–2595 | `tst_image_service` 导出矩阵 |
| I10 | `refactor(image): 拆出 ImageIco` | 2781–2858 | ICO 4 例（1737–1820） |

### 11.2 CodeShot 侧（结构改动集中在 C0）

| 步 | commit | 内容 | 独立性验证 |
| --- | --- | --- | --- |
| C0 | `refactor(codeshot): 提升内部类型到 codeshot 命名空间` | 新增 `CodeShotInternal.h`（§9.2 全部结构体 + `inline constexpr`），**先只在同文件内改命名空间，不拆文件** | `tst_codeshot` 全绿（这一步不产生任何二进制行为变化） |
| C1 | `refactor(codeshot): 拆出 CodeTheme` | 61–172、1947–1973 | `codeShot.themes()` 相关用例 |
| C2 | `refactor(codeshot): 拆出 CodeLanguage` | 174–624 | `languages()` 用例 |
| C3 | `refactor(codeshot): 拆出 CodeFileTypes` | 2902–3032 | `languageForPath` 19 处断言 + `readCodeFile` |
| C4 | `refactor(codeshot): 拆出 CodeLexer` | 626–916、1385–1427、1557–1594 | `highlightHtml`、`prepareText` 路径 |
| C5 | `refactor(codeshot): 拆出 CodeLexerGeneric` | 918–1383 | 28 语言 token 用例 |
| C6 | `refactor(codeshot): 拆出 CodeHighlightLibrary` | 1440–1555（`qsourcehighliter.h` 只留在此文件） | 高亮库叠加用例 |
| C7 | `refactor(codeshot): 拆出 CodeFonts` | 1682–1945 | `fallbackFontFor` 5 处 + CJK 用例 |
| C8 | `refactor(codeshot): 拆出 CodeLayout` | 1596–1680、1975–2247、2249–2345 | `layoutMetrics` 4 处 + 画布 4 例 |
| C9 | `refactor(codeshot): 拆出 CodePaging` | 2347–2439 | `pageCount == 3`、每页等宽、警告码 |
| C10 | `refactor(codeshot): 拆出 CodeRender` | 2441–2703 | `renderImage` 25 处 + GUI 截图测试 |

### 11.3 每步验证命令（实现者执行；并发 ≤4，串行）

```bash
# 1) 重新配置（让 compile_commands.json 收录新文件，lint 才不是假绿）
cmake -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DFFCHAN_ENABLE_LTO=ON \
      -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
# 2) 构建（≤4 并发）
cmake --build build -j4
# 3) 精准单测（每次只跑受影响的那个）
tools/test/build_tests.sh tst_image_service && tools/test/run_test.sh tst_image_service
tools/test/build_tests.sh tst_codeshot      && tools/test/run_test.sh tst_codeshot
# 4) 阶段收尾再跑 GUI/冒烟
tools/test/build_tests.sh tst_codeshot_ui && tools/test/run_test.sh tst_codeshot_ui
tools/test/build_tests.sh tst_qml_smoke   && tools/test/run_test.sh tst_qml_smoke
QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan 2>&1; echo "EXIT=$?"   # 期望 124
# 5) lint（C++ 部分）
python3 tools/lint/run_lint.py --cpp
```

**每个 commit 的完成判据**：`cmake --build` 零告警（`-Wall -Wextra -Wpedantic`）、目标测试全绿、`wc -l` 总和
与基线差值仅来自新增 include/namespace 头尾（允许 ±60 行噪声）。

---

## 12. 禁止项（本轮不要做）

1. ❌ 不要为拆分而修改 `ImageService.h` / `CodeShotService.h`（包括"顺便"把 `applyMotionBlur` 或内部 helper 加进头文件）。
2. ❌ 不要合并三份 GIF palette 构造、两份 FFmpeg 编码器表（`buildLargeExportArgs` vs `exportImageWithSnapshot`）。
   它们的默认值/取值来源不同，合并＝行为变更。
3. ❌ 不要在这轮拆 `exportImageWithSnapshot`（482 行）成多函数。若后续要做，必须先加"逐参数等价"测试，
   再引入 `ExportContext` 结构；本轮只把它整块搬进 `ImageExport.cpp`。
4. ❌ 不要改任何用户可见中文文案（`tst_image_large.cpp:326,339` 与 `tst_image_service.cpp:2124,2160,2604` 按子串断言）。
5. ❌ 不要把 `image_detail`/`codeshot` 的内部函数导出到头文件之外（`src/` 其他模块不应 include 内部头）。
6. ❌ 不要新增可变全局/静态状态（后台线程导出路径会读）。
7. ❌ 不要为了"文件数好看"把 `ImageInternal.cpp`（~320）与 `ImageDecode.cpp`（~285）合并——它们生命周期不同
   （预算/进程工具 vs 解码），后续还要各自长大。
8. ❌ 不要在同一 commit 里同时动 ImageService 与 CodeShotService（两套测试面不同，回滚粒度会变差）。

---

## 13. 附：拆分后目录预览

```
src/services/
├── ImageService.cpp              ~450   门面：状态/生命周期/预览缓存/笔画
├── ImageService.h                191    【不变】
├── image/
│   ├── ImageInternal.h            ~95   共享工具声明（19 个）
│   ├── ImageInternal.cpp         ~320   预算/进程/文件/几何/EXIF 工具
│   ├── ImageDecode.cpp           ~285   decodeImageFile/probeImageDimensions/decodeLargePreview/isLargeImage
│   ├── ImageTransform.cpp        ~305   applyCrop/applyTransform/rotateAffineWithAlgo/catmullRomWeight
│   ├── ImageAdjustments.cpp      ~350   调色/模糊/滤镜/圆角/运动模糊
│   ├── ImageMatting.cpp          ~455   区域框+键色/漫水/PPT+羽化+色距/边框聚类
│   ├── ImageMattingBrush.cpp     ~200   画笔描边 + Edge-Aware 智能扩展
│   ├── ImageMattingInternal.h     ~15   colorDistanceRgb
│   ├── ImageResize.cpp           ~130   scaleWithAlgorithm（6 种算法）
│   ├── ImagePipeline.cpp         ~110   processImage（8 步顺序即行为）
│   ├── ImageExportPlan.cpp       ~360   命令预览 + 仅转换模式参数
│   ├── ImageExport.cpp           ~515   导出主流程（4 条路径）
│   └── ImageIco.cpp              ~100   多尺寸 ICO 编码
├── CodeShotService.cpp           ~255   门面：元数据 API/预览/导出/剪贴板
├── CodeShotService.h             129    【不变】
└── codeshot/
    ├── CodeShotInternal.h        ~230   13 个结构体 + 跨 TU 声明
    ├── CodeTheme.cpp             ~150   10 套配色
    ├── CodeLanguage.cpp          ~470   22 种语言
    ├── CodeFileTypes.cpp         ~150   扩展名/文件名 → 语言
    ├── CodeLexer.cpp             ~385   markup/markdown 词法 + prepareText
    ├── CodeLexerGeneric.cpp      ~485   css/generic 词法
    ├── CodeHighlightLibrary.cpp  ~135   QSourceHighlite 桥接
    ├── CodeFonts.cpp             ~270   字体集/CJK 回落/度量/绘制
    ├── CodeLayout.cpp            ~450   选项解析/换行截断/自然尺寸/画布
    ├── CodePaging.cpp            ~115   height/lines 分页
    └── CodeRender.cpp            ~290   单卡/分页/画布合成
```
