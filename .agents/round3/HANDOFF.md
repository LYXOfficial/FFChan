# FFChan Round-3 交接单：待修复 + 待用户决定

> **Round-4 修复已完成（2026-12-03 22:45）**：本单 §1 的 P0 与 §2 的全部 P1 已修复，§6 的 CTEST 超时/漂移测试已修；§5 的 U-01…U-17 仍需用户拍板（U-17 ZIP 换库已按用户决定完成）。逐条结果、验证命令与剩余项见 [`../FIX_ROUND4.md`](../FIX_ROUND4.md)。


> 交付时间：2026-12-03 19:00（Asia/Shanghai）
> 基线：`build/src/FFChan` sha256 `a28266746a78ae0a5ad95ee6f460ba9cb64086cbf63b8449e4756d8dd750de38`（17:35:51，MinSizeRel）
> 工作树：`04c7da3` + 约 8000 行未提交改动（编解码器/HLS/字幕/文档引擎/CodeShot/右键菜单/单实例等），**已冻结，未提交**。
> 本轮只读测试：**未修改任何产品代码、QML、翻译、测试、构建产物**；只新增 `.agents/round3/` 与 `.agents/review/` 的状态标注。
> 证据与完整报告：`.agents/round3/`（codec / subtitles / ui-ux / docs / docs-engines / features / lead-findings）。
> 本单是**给下一任修复 Agent 的浓缩版**：先按第 1 节读规则，再按 P0→P1→P2 修；第 5 节是必须由用户拍板的产品决策，不要自行实现。

---

## 0. 修复前必读

1. **不要 revert 工作树**：这 8000 行未提交改动是当前功能基线（字幕/HLS、文档多引擎、CodeSync 等都在里面）。
2. **构建/测试命令**：`make OFFLINE=1`（`build/`，MinSizeRel）与 `tools/test/build_tests.sh`（`build-tests/`，Debug）。交付前必须实际构建 `build/` 并跑无头冒烟：`env -u DISPLAY -u XAUTHORITY -u DBUS_SESSION_BUS_ADDRESS QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan`（期望 `EXIT=124`，无 QML 错误）。
3. **磁盘**：`/tmp` 是 12G tmpfs，大测试/矩阵务必 `TMPDIR=/media/Coding/.ffchan-tmp`。
4. **测试音频**：任何 GUI/手动测试先 `source tests/support/quiet-audio.env`，禁止从真实扬声器出声。
5. **GUI 测试**：自建 Xvfb（如 `:101`），清空 `DBUS_SESSION_BUS_ADDRESS/WAYLAND_DISPLAY/XDG_CURRENT_DESKTOP`，`QT_QPA_PLATFORMTHEME=none`，`FFCHAN_CONFIG_DIR` 用独立目录；不要用 `build/` 正在运行的可执行文件做覆盖写。
6. **LibreOffice 环境注意**：本机 LO 26.8.3.1 存在「body 以表格结尾的 docx 做 `--convert-to txt` 会挂起并写 300+ MB 临时文件」的行为（A/B 已验证：表格后补一个 `<w:p/>` 即恢复正常）。测试文档引擎时请给测试进程独立 `HOME`，否则并发 LO 会互相锁 profile。
7. **证据复用**：文档素材/探针在 `/tmp/ffchan-r3-*`（易失），长期证据已复制到 `.agents/round3/screenshots/*`；文档探针源码在 `/tmp/ffchan-r3-doceng/probe/probe.cpp`（链接 `build-tests/src/libffchan_core.a`，不重建仓库）。

---

## 1. P0（必须最先修）

### R3-P0-01 ZipMini 解压目标缓冲区无边界校验 / 可堆越界写（D1、D2）
- **位置**：`src/core/ZipMini.h:19-94`（`readAllEntries`）；`uncompSize` 直接 `QByteArray(static_cast<int>(uncompSize))`，`zs.avail_out = uncompSize`，接受 `Z_OK`（非 `Z_STREAM_END`）；无单条目/总量/压缩比预算。
- **证据（双重复现）**：
  - 独立 ASAN 探针：伪造中央目录 `uncompressed size=0xFFFFFFFF` 的 ZIP → `SEGV` on WRITE in `inflate`（`ZipMini.h:85`）。
  - 真实应用：文档页打开同名伪造 `.docx` → 进程消失；`journalctl -k` 有 `segfault ... error 7 in libz.so.1.4`（`.agents/round3/screenshots/docs/evidence/d1_segv_kernel.log`）。
  - `0x80000000` 同样崩溃；`0x7FFFFFFF` 会尝试分配 2 GB（内存炸弹）。
- **修复方向**：设硬预算（单条目 ≤64 MB、总量 ≤256 MB、条目/压缩比上限）；按实际分配尺寸设 `avail_out`；校验 `inflate()==Z_STREAM_END`、`total_out<=cap`、CRC；补畸形 ZIP 单测与 fuzz。
- **用户提出的备选方案（本轮只写文档、不改代码）：见下方「附：ZipMini 换库评估」与第 5 节 U-17。**

### 附：R3-P0-01 备选方案 —— ZipMini 是否换用成熟 ZIP 库（用户提出，2026-12-03）

> 现状：`src/core/ZipMini.h` 仅约 170 行的自研实现，只覆盖 store/deflate 解压与最小 ZIP 写入；**无 CRC 校验、无 zip64、无 UTF-8 name flag、无预算、错误分支少**。P0 的根因就在这段自研代码里。
> 结论：**换库是合理选项，但不是「换个库就安全了」**——zip bomb/资源预算仍必须由业务层做。请用户/下一任先拍板 U-17，再动手。

| 候选 | 许可证 | 依赖/体积量级 | 能力 | 评价 |
|---|---|---|---|---|
| **libzip** | BSD-3-Clause | zlib；静态链接约数百 KB | 内存 `zip_source_buffer`、zip64、CRC、加密、UTF-8 名、读写齐全；CMake | **推荐（若接受新增静态依赖）**；API 成熟，可直接替换 `readAllEntries/writeAllEntries` |
| **minizip-ng** | zlib | zlib；比 libzip 小 | zip64、AES 可选、C API、CMake | **推荐（体积优先）**；API 偏底层，需要薄封装 |
| **miniz**（单文件） | MIT | 自带 zlib 兼容，单文件易 vendoring | ZIP64、读写；文档/示例全 | **最省集成成本**；API 低层，安全预算仍要自己写 |
| libarchive | BSD-2 | 大（bzip2/lzma/zstd 等） | 全格式（zip/7z/rar/tar…） | 对「只处理 OOXML/EPUB/ODF」过重，不推荐 |
| Qt 私有 `QZipReader/QZipWriter` | Qt 许可 | 0 新依赖 | 基础 ZIP 读写 | **不推荐**：私有 API 跨 Qt 版本不稳定，zip64/加密/错误处理无保证 |

**选型建议**
1. 可接受新增静态依赖 + 需要成熟读写/内存流 → **libzip**（BSD-3，与 MIT 产品兼容，保留 notice 即可）。
2. 想控制产物体积、保持离线 vendoring → **minizip-ng** 或 **miniz**（单文件，最容易塞进仓库）。
3. 不建议为省依赖用 Qt 私有类。
4. 也可以继续自修：补预算/CRC/zip64/UTF-8 flag 约 100–150 行，但安全测试与维护成本高于换库。

**换库不能省掉的事**
- 业务层仍要限「单条目 ≤64 MB、总量 ≤256 MB、条目数、压缩比」，否则 zip bomb 照样 OOM。
- 输出仍要「临时文件 → 校验 → 原子 rename」；CRC/格式校验要真的执行，不能只看 `exists()`。
- 需要保留适配层：`ZipMini::readAllEntries/writeAllEntries` 签名不变，内部换实现；`DocumentService` 的 docx/pptx/xlsx/odf/epub/xps 6 处调用可不改。
- 构建/打包：vendored 源码或 FetchContent（离线需 `FETCHCONTENT_UPDATES_DISCONNECTED=ON`）；Windows x64/ARM64 静态编译；补 `LICENSE`/第三方 notice；LTO/strip 后体积增量需实测。
- 回归：畸形中央目录、zip64（>4 GB / >65535 entries）、UTF-8 中文名、损坏 deflate、CRC mismatch、压缩比炸弹、并发读写。

**本轮状态**：只记录，未改代码；是否换库列入第 5 节 U-17。

---

## 2. P1（数据丢失 / 崩溃 / 常见路径必然失败 / 用户可感知错误）

> 每条都给「位置 + 证据 + 修复方向」。修复顺序建议：文档引擎（A）→ 编解码/字幕（B）→ UI/队列（C）。

### A. 文档 / 引擎

#### R3-P1-01 原生 Markdown→TXT 把 `<…>` 当 HTML 标签剥离，正文静默丢失（DOC3-01）
- **位置**：`DocumentService.cpp:1209-1625`（`stripMarkup*` 正则族）、`:2946`、`:3050+`。
- **证据**：`rich.md` 的代码块含 `for (int i < 10; ++i) { std::cout << … }`；转 TXT 输出 528 B，在 `for (int i` 处断裂，其后的「引用/图片/结尾」整段被吞（`screenshots/docs/evidence/md2txt_rich_out.txt`）。
- **修复**：转换前保护代码块/行内代码；只对已知 HTML 标签白名单做剥离，不要裸正则匹配 `<...>`；补回归用例。

#### R3-P1-02 原生 OOXML 读取器对带前缀属性取值恒空 → 标题/颜色/字号/对齐/图片结构性丢失（DOCE3-18）
- **位置**：`DocumentService.cpp` 中 `attributes().value("val")` / `value("embed")` 一类调用（`QXmlStreamAttributes::value(QString)` 按限定名匹配，`w:val` 匹配不到 `val`）。
- **证据**：A/B 同一 docx，把 `w:val`/`r:embed` 改成无前缀后，native HTML 由 0 个 `h1`/0 个 `img` 变为 1 个 `h1`/3 个 `img`（docs-engines §3.1）。
- **修复**：改用 `value(QLatin1String(ns), QLatin1String("val"))` 或按 `localName()` 匹配；补带前缀/不带前缀两套单测。

#### R3-P1-03 GBK 中文 RTF 在默认路径必乱码（D10 + DOCE3-02 + DOC3-03）
- **位置**：`DocumentService.cpp:1496-1500`（native 对 `\'xx` 直接 `QChar(byte)`，不解析 `\ansicpg`）；`:3941-3947`/`:4090-4096`（auto 把 `rtf` 放进 `pandocFriendly`，默认先走 Pandoc）。
- **证据**：`gbk.rtf`→html/docx/odt 默认 Pandoc 输出 `ÄãºÃ£¬ÊÀ½ç…`（关键词 0/5）；同一文件 `--prio libreoffice` = 5/5；native 0/5。
- **修复**：把 `rtf` 从 `pandocFriendly` 移除（Pandoc RTF reader 不认 codepage）；native 按 `\ansicpgN` 累积 `\'hh` 字节后用 `QStringDecoder("GB18030"/"windows-1252")`；补中文 RTF 用例。

#### R3-P1-04 引擎输出「存在即成功」：旧文件/0 字节/垃圾文件都报成功（DOCE3-01 + D16 + D6）
- **位置**：`DocumentService.cpp:3269-3280`（Pandoc 只看 `QFileInfo::exists(outPath)`）、`:3311-3323`（LO 只看临时目录出现同名文件后 `QFile::remove(outPath); QFile::copy(...)`）；`writeAllText` 直接截断写（`:2955`）。
- **证据**：预置 `SENTINEL-OLD-CONTENT` 的旧目标，假 pandoc 退出 0 不写文件 → `ok=true, engine=Pandoc`，目标仍是旧内容；假 soffice 写 21 B `GARBAGE-PDF`/16 B 残 PDF → `ok=true, engine=LibreOffice`。
- **修复**：统一「临时文件 → 校验魔数/最小大小/可解析 → 原子 rename」；写前不碰目标；`write()` 校验字节数；失败删除临时文件并报错。

#### R3-P1-05 LibreOffice 无 profile 隔离 + 超时不 kill + 原生 docx 表格结尾导致 LO 挂起（D4、D7、DOCE3-04、DOCE3-09；Lead L-01）
- **位置**：`DocumentService.cpp:3282-3324`（`tryLibreOfficeConvert`：无 `-env:UserInstallation`；`waitForFinished(60000)` 失败后直接 return，**不 kill**）；`writeMinimalDocx` 输出 body 以表格结尾。
- **证据**：
  - 2 并发 `docx→pdf`（同 HOME）：q1 = LibreOffice（2 页/4 图），q2 = Native（1 页/0 图），`log` 为空，**静默保真降级**；用户已开 LO 时同理。
  - `tst_document_service` 首轮超时 300 s 后，`soffice.bin --headless --convert-to txt` 孤儿存活 **94 分钟**；隔离 HOME 重跑仍看到 `QWARN: QProcess: Destroyed while process ("/usr/bin/soffice") is still running.` 与 `soffice.bin <defunct>`。
  - docx→txt：`elapsedMs=60059`，最终 `engine=Native`（先等 LO 60 s 再回退）；A/B 证明把 `generated.docx` 的 `</w:tbl>` 后补 `<w:p/>` → LO `--convert-to txt` 从「挂起 + 300 MB 临时文件」变为 **rc=0 / 162 B 正常**。
- **修复**：(1) 每次 LO 调用分配独立临时 profile（`-env:UserInstallation=file://<tmp>/lo_<id>`）+ `--norestore --nolockcheck --nofirststartwizard`，或全局串行化；(2) 超时 `kill()+waitForFinished(1s)`，写 trace 到 log/message；(3) native docx writer 在最后一个 `</w:tbl>` 后补空段落，保证 body 以 `w:p` 结尾；(4) docx→txt 优先 native（LO 只做后备）。

#### R3-P1-06 Pandoc 不落地外部资源：docx/epub→html 图片断链、md/html→docx 图片静默丢失（DOCE3-03）
- **位置**：`tryPandocConvert` `:3269-3280`（只 `pandoc in -o out`）。
- **证据**：`docx→html`（auto=Pandoc）生成 `<img src="media/...">` 但目录无文件；`epub→html` 同；`md→docx`/`html→docx` 的 `word/media` 为空（LO 同任务 3 图）。
- **修复**：`--extract-media=<outdir>/<base>_files` 或 `--embed-resources --standalone`；docx 目标加 `--resource-path=<输入目录>`；补图片断言。

#### R3-P1-07 无外部引擎时 docx→pdf 静默降级 native，UI 不提示（DOCE3-05）
- **位置**：`missingEngineFor` `:2456-2470`（只覆盖 Office 输出/旧格式，不覆盖 pdf 目标）。
- **证据**：native-only 下 `rich.docx→pdf`：UI 无提示（截图 09/11），产物 1 页/0 图/无页眉页脚；LO 同一输入 2 页/4 图/页码/脚注。
- **修复**：pdf 目标也返回 `office` 提示；提供「安装 LibreOffice」/「继续内置引擎（会丢失版式）」二选一。

#### R3-P1-08 引擎安装/长任务进程生命周期（D7、DOCE3-09/10）
- **位置**：`DocumentService.cpp:2199-2318`（`m_installProc` 无 `errorOccurred`）；Pandoc/LO `QProcess` 超时不 kill；引擎崩溃静默。
- **修复**：连接 `errorOccurred`；超时 kill + 记录 `CrashExit/exitCode`；安装失败清理 `m_installProc` 并 emit `installFinished(false, ...)`。

#### R3-P1-09 富预览线程池任务持有裸 `this`，析构不等待 → 退出 UAF（D5）
- **位置**：`DocumentService.cpp:2723-2813`、`:1661-1676`。
- **修复**：`QPointer`/`shared_ptr` + 析构等待（`QThreadPool` 专用池 `waitForDone`）或 `QFuture`。

#### R3-P1-10 动图/长 PDF 无内存预算（D8、D9）
- **位置**：`ImageService.cpp:239-255`（240 帧全分辨率 ARGB）；`DocumentService.cpp:2832-2875`（全部页位图后再拼长图，DPI 上限 1200）。
- **修复**：按总像素/字节预算限帧；PDF 逐页渲染即保存/流式拼长图；超限给明确提示。

### B. 编解码 / 字幕

#### R3-P1-11 字幕烧录路径转义不完整（M-03 / S-01）
- **位置**：`FFmpegService.cpp:50-78`（只转义 `\` 与 `'`，不转义 `:`；`force_style` 引号嵌套不安全）。
- **证据**：`C:/x.srt` → `No option name near '/x.srt...'`；`Bob's.srt` → 引号被吃掉，均 exit 234；普通/中文路径正常。
- **修复**：按 FFmpeg filtergraph 规则同时转义 `\`、`:`、`'`；或复制到无特殊字符临时路径；补 Windows 盘符/引号/中文/空格/逗号用例。

#### R3-P1-12 烧录 + 视频编码器「直接复制」在 WebM/OGV 必然失败（M-05 / S-03）
- **位置**：`FFmpegService.cpp:2058-2061`（burn 时 copy → 硬编码 libx264）。
- **证据**：WebM + copy + burn → `Only VP8 or VP9 or AV1 ... supported for WebM`，exit 234。
- **修复**：按容器从 `compatibleVideoCodecs(container)` 选软件编码器（webm→libvpx-vp9、ogv→libtheora、m1v→mpeg1video、amv→amv）；UI 给「将重新编码」提示。

#### R3-P1-13 MXF + 44.1 kHz 源默认必失败（M-01）
- **位置**：`FFmpegService.cpp:2435-2500`（采样率修正漏了 mxf）。
- **证据**：44.1k 源 → `[mxf] only 48khz is implemented`，exit 255，0 字节。
- **修复**：`container=="mxf"` 时强制 `-ar 48000`（或把采样率选项限制为 48k 并提示）。

#### R3-P1-14 预览/兼容代理进程启动失败无 `errorOccurred` → busy 永久卡住（M-04）
- **位置**：`FFmpegService.cpp` 的 `m_proxyProc`/`m_previewProc`/poster 进程（仅主任务 `m_process` 连了 `errorOccurred`，`:3189`）。
- **修复**：三个进程统一连接 `errorOccurred`，失败置 busy=false、清临时文件、发失败信号；补超时兜底。

#### R3-P1-15 RV10/RV20 默认参数在 720p 仍失败（新发现，R-EXT-03 收尾不完整）
- **位置**：`FFmpegService.cpp:205-231`（RealVideo 上限 1280×720）+ 默认码率 4000k。
- **证据**：1080p 源 → cap 1280×720、`-b:v 4000k` → `[rm] Muxing packets larger than 64 kB (68726)`，exit 176；720p@1000k、540p@4000k 正常。
- **修复**：RV 上限降到 960×540，或按码率联动（>2000k 时 ≤960×540）；同步 `retroSpecHint` 与回归用例。

### C. UI / 队列 / 基础设施

#### R3-P1-16 `ConvertPage` 两个完全相同的 Space 快捷键 → 空格播放/暂停失效（review ui P1-1）
- **位置**：`ConvertPage.qml:375-379` 与 `:609-614`（两个 `Shortcut` 同时 enabled）。
- **证据**：暂停在 00:02.1、焦点非输入框按 Space，1.2 s 后截图逐像素无变化（UI 截图 18）。
- **修复**：删掉一个/合并；保留 `hasOwnProperty("cursorPosition")` 守卫的那份。

#### R3-P1-17 失败/取消清理会删除运行前已存在的用户输出（infra P1-3）
- **位置**：`TaskQueueManager.cpp:699-730`（failed/cancelled 分支无条件 `QFile::remove(outPath)`）。
- **证据**：代码仍无「运行前是否已存在」快照；只排除了 `outPath == inputPath`。
- **修复**：入队时记录目标是否存在；仅当本次真的创建/写过才清理；或统一写临时文件 + 原子 rename。

#### R3-P1-18 入队不拒绝 `output == input`，`-y` 会截断源文件（infra P1-4）
- **位置**：`TaskQueueManager` 入队路径（无规范化路径比较）；`FFmpegService` 参数始终 `-y`。
- **修复**：入队前 `QFileInfo::canonicalFilePath` 比较并拒绝/提示；文档转换同修（DOCE3-16）。

#### R3-P1-19 批量抽帧任务的 outputPath 是目录，垃圾桶确认后整目录进回收站（infra P1-5）
- **位置**：`ConvertPage.qml` 批量抽帧用 `batchOutputDir` 作 target；`QueueFlyout.qml` 删除调用 `sysfetch.deleteFile(outputPath)`；`Sysfetch.cpp:532` 未区分目录。
- **修复**：目录输出禁止整目录删除（或只删本次生成的文件）；UI 明确提示。

#### R3-P1-20 Windows 非 ASCII 路径下 YAML 配置读不出来（infra P1-7）
- **位置**：`Settings.cpp:29` `YAML::LoadFile(path.toStdString())` + yaml-cpp `std::ifstream` 窄字符。
- **修复**：Windows 用 `_wfopen`/宽字符读取后 `YAML::Load(std::string)`；补中文用户名用例（需 Windows 真机/CI）。

#### R3-P1-21 文档/图片任务在 GUI 线程外调用服务对象，且 ImageService/DocumentService 成员无同步（infra P1-1/P1-2）
- **现状**：`TaskQueueManager` 把 `imgSvc/docSvc` 指针传给 worker 线程直接调用 `exportImageWithSnapshot/convertDocument`；`m_libreOfficePath` 等成员由 GUI 线程 `detectEngines()` 写入。
- **备注**：review 的 P1-1「worker 读全局 QSettings」已不在 worker 出现（代码里已无 `getSetting` 调用），但服务对象线程安全问题仍在。
- **修复**：定线程模型（服务只在 GUI 线程；worker 只跑快照 + 纯函数），或给服务加明确锁/只读快照接口。

---

## 3. P2（按子系统浓缩；完整条目见对应报告）

### 文档 / 引擎（`.agents/round3/docs.md`、`docs-engines.md`）
- **多工作表丢失（D11/DOC3-04/DOCE3-07）**：xlsx→csv/tsv/json/html 只出第一张表；LO CSV 也丢；预览只首表、日期显示 `45678`。
- **畸形 XML 静默成功（D12/DOCE3-12）**：截断 docx 转 txt/html/pdf `ok=true` 但内容缺失；非法 XML→txt 0 字节仍成功。
- **PDF→DOCX 结构破坏（DOCE3-14）**：LO 逐 run 文本框、93 个 drawing；native 仅纯文本；需在 UI 说明「仅还原版面/文本」。
- **md/epub→pdf 永远 native（DOCE3-06）**：装了 LO/Pandoc 也不改善，表格拍平、图片丢失、脚注错位。
- **错误透传英文 stderr + 无建议（DOCE3-08）**：`Error: source file could not be loaded` 原样进中文 UI。
- **输出路径写失败误报「格式不支持」（DOCE3-11）**。
- **源文本/CSV 无编码探测（DOCE3-13）**：GBK 全部乱码且报成功。
- **富文本预览图片全部失败（DOC3-02）**：相对图被解析成 `qrc:/qml/pages/logo.png`，docx 内嵌图 `qrc:/qml/media/file0.png`（一次预览 19 行 QML 报错）。
- **预览/临时文件（D14/DOCE3-17）**：`ffchan_pdf_preview_*.png` 残留；空/加密 PDF 预览空白无提示；富预览 xlsx 仅首表。
- **手动引擎路径只 `exists()`（D29/DOCE3-15）**：目录也显示「已就绪」。
- **docx→pdf 无引擎提示（DOCE3-05，已列 P1）**、**PDF→Word 保真说明（DOCE3-14）**。
- **RTF 原生写出缺 `{\rtf1\ansi` 头（DOC3-07）**；**批量「文件已存在」无「全部替换」（DOC3-06）**；**失败原因 UI 截断（DOC3-05）**；**损坏文档预览空白（DOC3-08）**；**非法列号 int 溢出静默错位（DOC3-09/D3）**。
- **大文本/PDF 内存（D15/D9）**：未实测；代码仍 `readAll()` + 全页位图。

### 编解码（`.agents/round3/codec.md` 第 5 节）
- **M-06 trim + 字幕不随 `-ss` 偏移**（软字幕晚 startTime，烧录错位）。
- **M-08 sidecar 入队即写**（失败/取消留孤儿；用户已要求移除该模式，见 U-01）。
- **M-09 批量忽略字幕与 HLS 参数**（`buildBatchArgsForEntry` 无 `subtitle*`/`hls*`，面板仍可见）。
- **M-10 DNxHR 10-bit/444 必失败**（profile 固定 `dnxhr_hq`）。
- **M-11 MXF + VC-2 必失败**（mxfenc 无 essence UL，UI 仍提供）。
- **M-12 自定义 ffmpeg 路径无有效性校验**；**M-13 probe/refresh 在 GUI 线程同步阻塞**。
- **M-14 超大 crop 仍失败**（奇 crop 已自动对齐，部分）。
- **M-16/M-17 AudioPreviewEngine 错误信号未连、QAudioSink 状态不处理**（混音失败静默/活性卡住）；**M-15** 强制 Int16。
- **M-18 复制命令非 shell 安全**（含引号/`$()` 粘贴报错）。
- **M-21 APV 探测用 nv12，实际需 yuv422p10le** → 本机硬件支持但 APV 输出被整体隐藏。
- **M-22 已修复**（vc2 caps → `supportsCrf=false`）。
- **M-23/M-24/M-25/M-26/M-27/M-28**：stderr 不消费、抽帧 prefix 未净化、日志按 UTF-16 截断、未探测 libass、预览/导出特效顺序不一致、`hwaccel=none` 被当 auto。

### UI（`.agents/round3/ui-ux.md`）
- **P2-1** 图片/文档任务暂停/取消仍是死按钮（QML 无 category 守卫 + C++ 对无 process 任务直接 return）。
- **P2-2** `setMaxConcurrency` 非 `Q_INVOKABLE` → 设置页改并行数必抛 QML TypeError（已动态复现）。
- **P2-3** 日志面板每个 stderr chunk 重取整段日志（无展开门控）。
- **P2-4 / P2-5** 暂停后切「硬件解码」/退出反向预览，播放位置被 `position>200→0` 归零（动态复现 00:02.1→00:00.0）。
- **P2-7** 起止时间手输无校验（负数/start>end/超时长直接进 FFmpeg）。
- **P2-8** 批量删到 1 个文件时参数被重置（动态复现输出名回退）。
- **P2-9** 图片棋盘 Canvas 尺寸=图片×缩放（16× 上限），高倍缩放绘制/内存风险。
- **P2-10** 文档页加载即同步 `previewDocument`，大文件阻塞 GUI。
- **P2-11** CodeShot 每次按键对 <60k 文本全量高亮（同步）。
- **P2-12** 图片批量并发：实际单线程串行，原「8 路 OOM」不成立 → 建议重定级 P3。
- **UI3-01** 英文界面硬编码中文：`FFmpegService.cpp` 约 10 处 `"…(硬件)"`；`ConvertPage.qml:3088` `["目标码率 kbps", …]`。
- **UI3-03** `h263` 无规格提示（`retroSpecHint` 无分支），但后端会静默改 352×288@25；h261/amv 提示也不完整。
- **编辑：拖入清空参数不完整（用户现场问题）**：`loadInputFile(preserveParams=false)`（`ConvertPage.qml:917-943`）只清 trim/滤镜/EQ/混音/裁剪/尺寸，**不清容器、编码器、码率/CRF、帧率、HLS、字幕**；且改这些不置脏（P3-5）→ 「只改容器再换文件」既不重置也不弹确认。`removeBatchItem` 同类（P2-8）。
- **h263/h261 等约束只提示不限幅**：用户可把分辨率设成 4K 再选 h261/h263，导出静默变 352×288、无事后说明；AMV 未锁音频采样率/声道。

### 新功能 / 队列（`.agents/round3/features.md`）
- **FEAT3-01 P2** CodeShot 长文件（77 KB/3200 行）自动画布塌缩为 23×5120，预览空白、导出文字约 1px、无提示。
- **FEAT3-02 P2** CSS 高亮覆盖不足：选择器/`:hover`/`::after`/`#hex`/`!important`/`--var` 全部无色；SCSS/SASS/LESS 复用 CSS 词法。
- **FEAT3-03 P2** TOML/Dockerfile/CMakeLists.txt 静默识别为 Plain Text（零高亮）；常见扩展名映射缺失清单见 FEAT3 §2.4。
- **FEAT3-06 P2** 单实例锁只按 homePath（`src/main.cpp:33-40`），不同 `FFCHAN_CONFIG_DIR` 也不能并行；对话框只提示、不激活已有窗口。
- **FEAT3-04..05/07..11 P3**：Markdown 高亮弱、画布 6000 未回写、`_out` 双后缀、批量条删到 1 消失、关闭硬件解码后编码器仍 `h264_vaapi`、并发数 UI 1..6、CodeShot 字体无搜索/预览。

### 基础设施（`.agents/review/infra.md`，Round-3 复核）
- **P1-1** worker 读全局 QSettings：代码中已无（静态确认，视为已修复）。
- **P2-6** 退出等待 worker：`TaskQueueManager` 析构已 `waitForDone`（部分修复）；`DocumentService` 富预览仍 UAF（D5）。
- 其余 **P1-3/P1-4/P1-5/P1-6/P1-7、P2-1/P2-2/P2-3/P2-4/P2-5/P2-7/P2-8/P2-9、P3-1..8** 未见修复痕迹（P2-2 已动态确认；P3-6 单实例上下文缺失已确认）。

---

## 4. P3（低优先，可批量顺手修）

- UI：P3-1 并发下拉 1..6 vs 1..8；P3-2 命名规则重置不回写；P3-3 PillButton/导航无键盘可达性；P3-4 预设缺失编码器静默选第 0 项；P3-5 改容器/编码器不置脏；UI3-02 切语言不刷新已建下拉模型；UI3-04 1280 占位符截断；UI3-06「清除」无二次确认。
- 文档：DOC3-05 失败原因截断；DOC3-06 批量「全部替换」；DOC3-07 RTF 缺文件头；DOC3-08 损坏预览空白；DOC3-09 非法列号错位；DOCE3-15 引擎路径校验；DOCE3-16 output==input；DOCE3-17 预览临时文件/加密 PDF 提示。
- 编解码：M-19 失败早退不清缓存；M-20 空能力缓存放行全量；M-23 stderr；M-24 prefix；M-25 日志截断；M-26 libass 探测；M-27 预览/导出特效顺序；M-28 `none` 当 auto；M-15/16/17（可归 P2）。
- 文案/工程：`formatCommand` 非 shell 安全；`README/AGENTS/CODEC` 与实现漂移；`xvfb.pid`/`aqtinstall.log` 仓库卫生。

---

## 5. 待用户决定（不要自行实现）

> 这些是**用户已提出或必须由用户拍板**的产品方向；修复 Agent 请先问用户。

| # | 决策项 | 现状 | 需要用户定什么 |
|---|---|---|---|
| U-01 | **移除字幕「仅外挂字幕 / Sidecar」模式** | 仍是第 4 种模式，入队即复制字幕（失败/取消留孤儿） | 确认移除；同步删 `subtitleHint` 文案与 `writeSubtitleSidecar` 入口 |
| U-02 | **字幕字号改用 SpinBox** | `AppTextField + IntValidator(8..96)` | 是否新增统一 `AppSpinBox` 组件、范围/步进 |
| U-03 | **字幕专用字体选择框** | 自由文本输入，写错静默回退 | 是否复用系统字体列表 + 搜索 + 预览；是否记忆最近字体 |
| U-04 | **双语字幕开关 + 双语支持 + 双语字号** | 完全没有 | 两份文件还是单文件双语言？主/副字号是否独立？上下排布规则？ |
| U-05 | **字幕阴影/描边/颜色 + 预览** | `force_style` 只写 FontName/FontSize，无预览 | 需要哪些参数（颜色/描边宽/阴影/边距）、预览用首帧还是实时灯箱 |
| U-06 | **CodeShot 字体选择框同款专用选择框** | 普通下拉，系统字体全量，无搜索/预览 | 与字幕字体组件是否共用；是否记忆最近使用 |
| U-07 | **CodeShot 高亮覆盖范围** | CSS 仅属性名/数字/字符串/注释；TOML/Dockerfile/CMake 无高亮 | 是否引入选择器/颜色值/`!important`/SCSS 独立词法；是否允许轻量高亮库（当前零依赖约定）；补哪些语言 |
| U-08 | **CodeShot 长文件策略** | >5120 高度等比缩到 23 px 不可读 | 分页导出？限制并提示？按块导出？ |
| U-09 | **引擎优先级策略** | auto = Office→Pandoc→LO→Native；rtf/docx→html 默认 Pandoc，导致中文乱码/图片断链 | 是否改为「LO 优先 / native 优先 / 按格式对细分」；测试断言同步更新 |
| U-10 | **APV 输出** | 本机硬件支持，但探测用 nv12 导致整体隐藏 | 修探测（yuv422p10le）开放输出，还是继续隐藏 |
| U-11 | **RV10/RV20 上限策略** | 1280×720 + 默认 4000k 仍失败 | 降到 960×540？按码率联动？UI 提示文案 |
| U-12 | **PDF→Word 定位** | LO 产物不可编辑（逐 run 文本框），native 仅纯文本 | 是否在 UI 明示「仅还原版面/文本」，或只提供 PDF→文本/Markdown |
| U-13 | **并发数 UI 范围** | 后端 1..8，UI 1..6 | 统一 1..8 还是后端收窄到 6 |
| U-14 | **单实例行为** | 只按 homePath 锁；不同配置目录也不能并行；不激活已有窗口 | 是否按 `FFCHAN_CONFIG_DIR` 隔离；是否实现「激活已有窗口」 |
| U-15 | **批量命名去重** | `sample_hevc_out.mp4` → `sample_hevc_out_out.mp4` | 去重/提示/可配置后缀 |
| U-16 | **用户可感知的 UX 反馈清单**（需权衡是否改） | 见下 | 逐项决定是否纳入下一轮 |
| U-17 | **ZipMini：换成熟库 or 加固自研**（用户提出） | 自研 170 行，P0 越界；无 CRC/zip64/UTF-8 flag | 选 libzip / minizip-ng / miniz；或保留自研但补预算+CRC+zip64；是否接受新增静态依赖与体积/许可证 notice |

**U-16 细项（用户会困惑但没有明确需求）**：
1. 固定规格编码器（h261/h263/dv/amv/svq1/rv）静默改分辨率/帧率/采样率，控件不限幅；h263 连提示都没有。
2. MXF+44.1k、WebM+copy+burn、RV10 默认码率、DNxHR 10bit、MXF VC-2 都是 UI 可选组合，入队前无禁用/警告，失败只有「FFmpeg 执行失败」。
3. 批量模式字幕/HLS 面板可编辑但实际不生效。
4. 复制命令不可直接粘贴（引号/`$()` 解析错误）。
5. APV 硬件支持却被隐藏且无说明。
6. 队列失败原因被省略号截断，无全文/无引擎/退出码。
7. 文档批量「文件已存在」逐条确认，无「全部替换」。
8. 「清除」按钮无二次确认（设置里已有 confirm-clear）。
9. 运行时切语言，已实例化的下拉模型不刷新（部分项仍旧语言）。
10. 英文界面硬编码中文「(硬件)」「目标码率 kbps」。
11. 拖入新文件「清空参数」只清一部分（容器/编码器/码率/字幕/HLS 不清），且这些修改不置脏、不弹确认。

---

## 6. 测试 / CI 需要修（不是产品功能，但会持续误报）

1. **CTest 超时**：`tst_codec_matrix` 单跑 264 s、`tst_document_service` 477 s，默认 300 s → 提高到 900–1800 s（或按 label 统一）。
2. **4 条漂移测试**（修实现或改测试，见 L-02）：
   - `tst_hw_params::vaapiArgConstruction` 仍断言默认 `-qp 23`（实现已改默认目标码率）。
   - `tst_round2_features::markdownPreviewConfiguration` 仍匹配 QML 源码字面量（应是行为断言）。
   - `tst_document_service::native_csv` 断言 `<table>`，LO 输出 `<table border=...>`。
   - `tst_document_service::pdf_pipeline` 断言 `<pre>`，LO 输出 `<p>`。
3. **文档测试隔离 HOME**：`tst_document_service` 用默认 HOME 会与用户/并行 LO 抢 profile，建议 CTest 注入临时 `HOME` + `-env:UserInstallation`（同时补 LO 超时 kill 的回归）。
4. **Windows CI 覆盖不足**：目前 Windows 只跑 `tst_core_utils`，而 P1 里有多条 Windows 专属缺陷（YAML 非 ASCII、AMF、单实例、COM/WPS）。
5. **补回归用例**：ZipMini 畸形输入、LO profile 并发、docx 表格结尾 → LO txt、GBK RTF、批量字幕、字幕路径转义、RV10 720p@4000k、APV 探测 pixfmt。

---

## 7. 历史报告已标记结果（已写回 `.agents/review/`）

| 报告 | Round-3 结论 |
|---|---|
| `review/ui.md`（18 条） | ✅ 已修复 1（P2-6 输出名换文件正确更新，动态验证）；⚠️ 重定级 1（P2-12 图片任务实际单线程串行）；其余 16 条仍存在 |
| `review/media.md`（28 条） | ✅ 已修复/不成立 3（M-02/M-07 为审阅误报，app 走 mp4 muxer；M-22 已修复）；⚠️ 部分 1（M-14）；其余 24 条仍存在 |
| `review/docs.md`（30 条） | ❌ 全部未修复；D1 已实机 SIGSEGV 复现，D10/D11/D14 实测存在，D3/D12 部分复现 |
| `review/infra.md`（24 条） | ✅ 静态确认修复 1（P1-1 worker 已不读全局 QSettings）；⚠️ 部分 1（P2-6 队列析构等待，但富预览仍 UAF）；其余未见修复痕迹 |
| `review/OVERVIEW.md` | 已加 Round-3 复核说明（100 条中 5 条解决/误报、2 条部分/重定级，其余仍存在或未复核；新增 40+ 条见各分报告） |

> 说明：`ISSUES.md`（Round-1）与 `ISSUES_ROUND2.md` 的所有条目在报告里已标记「已解决」，本轮未发现回退（除测试漂移）；不需要重复标记。

---

## 8. 证据与完整报告索引

| 报告 | 内容 |
|---|---|
| [`codec.md`](codec.md) | HLS/字幕/复古编码/约束/门控真实出片矩阵；media.md 28 条状态；RV10/APV 等新发现 |
| [`subtitles.md`](subtitles.md) | 烧录效果截图、软/烧录/sidecar/HLS 字幕实测；S-01…S-08；用户改造项 U-01…U-06 |
| [`ui-ux.md`](ui-ux.md) | 六页 × 主题/语言/分辨率、Wizard、队列、约束反馈、拖入清空参数；UI3-01…07 |
| [`docs.md`](docs.md) | 69 个文档转换产物、DOC3-01…09、D1–D30 状态、D1 实机崩溃证据 |
| [`docs-engines.md`](docs-engines.md) | 170 次真实转换、4 套引擎环境、DOCE3-01…18、保真度对比、引擎优先级 |
| [`features.md`](features.md) | CodeShot/批量/右键/单实例/队列/并发；FEAT3-01…11；CSS 高亮逐项 |
| [`lead-findings.md`](lead-findings.md) | Lead 复核：ZipMini P0、LO 60 s/孤儿、docx 表格结尾根因、测试漂移、拖入清空参数 |
| 截图 | `.agents/round3/screenshots/{subtitles,ui,docs,docs-engines,features}/`（共 134 张） |

**关键可重跑证据**：
- ZipMini ASAN：`/tmp/ffchan-r3/probes/zipprobe_asan` + `bad_ff.zip`（若已清理，按 `lead-findings` 重建）。
- 文档探针：`/tmp/ffchan-r3-doceng/probe/probe.cpp`（只读链接 `build-tests/src/libffchan_core.a`）。
- 编码参数探针：`/tmp/ffchan-r3/codec/ffargs`（`--query` + JSON 参数生成真实命令）。
- 真实产物：`/tmp/ffchan-r3/codec/out/`、`/tmp/ffchan-r3-docs/out/`、`/tmp/ffchan-r3-doceng/out/`、`/tmp/ffchan-r3-feat/out/`。

---

## 9. 未覆盖 / 下一轮建议

- Windows 真机（YAML 非 ASCII、AMF/QSV、COM/WPS、单实例、路径转义）；Wine/WPS 转换未实测。
- 视频预览画面与成片的像素级 diff；HLS 在 VLC/hls.js 的播放验证。
- 超大 PDF（>1000 页）预览/内存、zip bomb 真爆炸、GB 级文本、60 页 PDF→长图。
- 图片导出极端参数（D8/D9/D20–D22）本轮未跑。
- CodeShot 键盘输入（Xvfb 无 WM 时的焦点限制）、剪贴板读回。
- 队列失败注入（磁盘满、输出被占用）、退出时 worker 等待、历史损坏恢复。
- 文档引擎真实 WPS/COM 分支、加密/扫描 PDF 的完整矩阵。
