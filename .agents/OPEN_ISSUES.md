# FFChan 未决问题台账（OPEN_ISSUES）

> **定位**：FFChan 唯一「活状态」台账。旧报告与截图已删除（git 历史可查），不要再新建轮次报告。
> **最后核对**：2026-12-22 01:46（Asia/Shanghai），基于 `96a7efd`（官方 nightly v26.12.21.3）；`66ea2a9..HEAD` 回归专项（重点 `07f8708`/`96a7efd`，并覆盖 HDR / HEIC / JFIF 新功能）。本地 HEAD `dbf59e5` 仅多 2 行 lint 守卫，未进该 nightly。
> **核对方式**：构建 + 离屏冒烟 + 隔离 Xvfb 真 GUI（xcb/OpenGL 与 software 双后端）+ `ctest`（6/6）+ 真实 `ffmpeg/ffprobe` + 独立 QML harness + 官方 Windows nightly v26.12.21.3（MSVC）在默认 `~/.wine` 下用 builtin D3D 实跑（见 §0）。Windows / macOS / 真机其余项只做代码核对，**不能算已验证**。
> **合并状态**：2026-12-12 已并入 `origin/main` `d2529b0`（合并提交 parents 为 `7dd07c0` + `d2529b0`）；验证结论仍只对应 `7dd07c0`。
> **台账是备忘，不是债务**：不追求清零。

---




## 0. 本轮核对（2026-12-21 22:20–2026-12-22 01:46，HEAD `96a7efd` = nightly v26.12.21.3，`07f8708`/`96a7efd` 回归专项）

**范围**：`66ea2a9..HEAD`，重点 `07f8708`（悬浮控件独立面板、GPU 图标、主题、触摸、动画、异步探测/安装）与 `96a7efd`；并覆盖同期新功能 HDR / HEIC / JFIF；Windows 侧以官方 nightly v26.12.21.3（MSVC，= `96a7efd`）为准。
**方法**：`cmake --build build -j2`（无工作）；离屏冒烟 `EXIT=124`；`ctest` 5 个单测 + 1 个 fixture 共 6/6；i18n 键集（1433）与 QML 引用核对；隔离 Xvfb 真 GUI（`run-isolated.sh` + xdotool；xcb/OpenGL 窗口截图与 software 交叉，规避 software 下 Shader/VideoOutput 假黑屏）；真实 `ffmpeg/ffprobe` 执行 HDR 滤镜与 VAAPI；独立 Qt 6.12/PySide6 QML harness 验证 Flickable 坐标；Windows 官方 nightly v26.12.21.3（MSVC，= `96a7efd`）在默认 `~/.wine` 下用 Wine builtin D3D 实跑；MinGW 交叉构建（Qt 6.8.3 + host Qt + winmain stub）只作编译检查。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 / 离屏冒烟 | 通过（真实 GUI 另有告警） | Linux 构建无工作；离屏 `EXIT=124`、0 QML。隔离 Xvfb 进入「音视频」后 stderr 出现 183 条 `HelpTip.qml:72 ReferenceError: Popup is not defined`（R12-UI-01） |
| 单测 / i18n | 通过 | `ctest` 6/6（8.78 s）；zh/en 各 1433 键相等、QML 引用 0 缺失 |
| 页面 / 主题 / 双后端 | 通过 | 7 页导航切换、明暗主题、转换检查器 6 个 tab、图片 EXIF 与原始标签折叠、视频元数据 tab、队列；已访问页面 0 条其它 QML 告警 |
| 转码 / 编码器列表 | 部分失败 | 载入视频后音频编码器仅「直接复制 / 无流」，等待 10 s 不变；改选 MKV 后列表恢复 AAC/Opus/MP3/FLAC 等（R12-UI-02）。官方 Windows nightly 上同样在 12 s 内复现，切 MKV 后恢复 |
| 悬浮控件（X11） | 通过（无 WM，仅结构） | 独立 `FFChanWidgetPanel` 窗口展开/收起、orb 拖动、右键菜单、面板拖动后收起；orb 位置保持。焦点/置顶/真实托盘留真机 |
| 图片 / HEIC / JFIF | 部分失败 | 带 EXIF 的 640×480 JPG → HEIC（合法、EXIF/Software 正确）与 JPG → JFIF（JFIF 1.02）通过；8×8 → HEIC 任务失败（R12-HEIC-02）；100000×16 grid 由当前 muxer harness 复现宽高截断（R12-HEIC-01） |
| HDR 滤镜链 | 失败 | HDR→SDR 输出偏暗（Hable 平均亮度 41.2 vs 参考链 94.7，R12-HDR-01）；HDR→SDR+VAAPI exit 218（R12-HDR-02）；HDR10/HLG + VAAPI 输出 8-bit yuv420p 却带 PQ 标签（R12-HDR-03） |
| 触摸 / 帮助提示 | 失败 | Flickable `contentY=120`、视口点 y=40 时 TapHandler 给出 y=160，再 `Flickable.mapToItem` 变 280（R12-UI-03）；`HelpTip` 见上 |
| Windows / Wine（官方 nightly v26.12.21.3，MSVC） | 部分通过 | 默认 `~/.wine` + Wine 11.23 + builtin D3D：3–4 s 出主窗；主页/音视频页、视频加载与预览、HelpTip、独立悬浮面板展开/收起/拖动（Win32 命中测试与 hover 验证）通过；R12-UI-02 在 Windows 侧复现（12 s 仍仅复制/无流，切 MKV 后恢复）。Wine 的 X11 画面/窗口坐标与 Win32 矩形不同步（黑块、位置不刷新），属环境假象。 |

> **Wine 环境判定**：官方 nightly / 旧包 v26.12.03.3（MSVC）在默认 DXVK + Xvfb 无 EDID 下都会 `Unhandled division by zero`，属 Wine/显示环境；本机 MinGW 交叉构建在 Wine 下不出现主窗（约 95% CPU），但官方 Windows 构建链是 MSVC，本环境无法判定其真机行为，未计入产品回归。官方 MSVC nightly 改用 Wine builtin `d3d11/dxgi` 后稳定运行。独立悬浮面板的点击/收起/拖动经 Win32 `WindowFromPoint`、hover 与窗口矩形验证生效；Wine 下 X11 窗口映射/画面黑块、坐标不同步是 Xvfb/Wine 的假象（Linux 原生下 0.5 s 内正常 IsUnMapped），未计为产品缺陷。

**未验证（不混入通过率）**：真实触摸屏手写/点按、真实声卡首帧消音（WASAPI）、真实 GPU/HDR 显示、真实托盘/无 WM 焦点语义、中英切换实点（无 WM 下设置页下拉未弹出）、首次向导 6 步逐项、Windows AMF/QSV/NVENC/MF 与 COM/注册表、HEIC 100000×16 的 GUI 导出（仅 muxer harness）、Live Photo HEIC 的 moov 布局、macOS。

---

## 0. 本轮核对（2026-12-14 23:15–23:35，`66ea2a9` + 工作树修正，R11-EXIF 二次验收）

**范围**：上一轮遗留的 `R11-EXIF-09`（AVIF 回归）、`R11-EXIF-21`（`theme.accentColor`）、`R11-EXIF-22`（IPTC 跨容器）的修正；回归复跑上轮 80 项验收。注意：本轮验证的是**工作树修正**（`ImageDecode.cpp`、`ImageExif.cpp`、`PicturesTabExif.qml`、`ConvertMetadataSection.qml`、`DocPdfMetadataCard.qml`、`MANUAL.md`、本台账），提交前结论只对应工作树。

**方法**：同一套独立 C++ harness（上轮归档，本轮临时放回 `tests/`，已撤出）80 项断言 + 额外的 IPTC 内容级校验（JPEG↔TIFF LE/BE↔PNG）+ 离屏真实 `PicturesPage` 9 项交互；素材重新独立生成。另用 `FFCHAN_MAX_EDITABLE_PIXELS=100` 强制转换模式复验超大图路径。未跑 ctest / lint。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟 | 通过 | 构建无工作；`EXIT=124`、0 条 QML 告警 |
| R11-EXIF-09（AVIF） | 通过 | `exifOrientationFallback` 限定 PNG/WebP；`load` 的 JPEG/PNG/WebP/TIFF/AVIF/HEIC 均 48×64；PNG/WebP/JPEG/TIFF→JPG 像素与方向正确参考一致；AVIF→JPG 48×64、Orientation=1；强制 >144 MP 后 PNG/WebP/AVIF/JPG/TIFF 的预览与导出也均 48×64 |
| R11-EXIF-21（QML 颜色） | 通过 | 6 处 `theme.accentColor` 改为 `theme.accentBorderColor`，`qml/` 无残留；实例化真实页面并新增自定义标签，`QWARN=0` |
| R11-EXIF-22（IPTC） | 通过 | `aux meta.jpg` 提取出 `iptcApp13=33`(含 Photoshop 头) / `tiffIptc=7`；JPEG→TIFF 33723 字节与源 IIM 逐字节一致；JPEG→PNG 写出 `Raw profile type iptc`（8BIM 块含 IIM）；TIFF→JPEG、PNG→JPEG 重新生成 APP13 且 IIM 保留；BE TIFF 无损编辑保持 `MM` 且 33723 不翻转；clear 对 JPG/PNG/TIFF 均剥离 IPTC（WebP 无 IPTC 块，MANUAL 已注明） |
| 回归复跑 | 通过 | 80/80 断言通过（上轮 78 + 2 条 AVIF）；UI 9/9；i18n 1413 键相等、QML 引用 0 缺失；上一轮其它 18 项修复未回退 |
| 未验证 | — | 真实相机 MakerNote（R11-EXIF-07）、短写/ENOSPC、真实 150 MP+ 样张、Windows/macOS、音视频/PDF 元数据、GUI 逐屏人工走查 |

**本轮未验证 / 不假装通过**：真实相机 MakerNote 兼容性、磁盘满短写、真实 >144 MP 文件、Windows/macOS、AV/PDF 元数据、人工视觉走查；`R11-EXIF-07` 仍只是代码层存疑，修复未涉及。

---

## 0. 本轮核对（2026-12-14 22:40–23:05，HEAD `66ea2a9`，R11-EXIF 修复验收）

**范围**：`66ea2a9` 对 `R11-EXIF-01…20` 的修复。覆盖 EXIF 读写/无损复制、常规重编码与 clear、>144 MP 转换路径、批量/重置/门禁/无损切换交互、TIFF 重写、方向、辅助元数据搬运。

**方法**：`cmake --build build -j4` + `run-isolated.sh --offscreen timeout 2s`（`EXIT=124`）；临时 C++ harness 直连 `ffchan_core`（`.agents/_work/`，已删）跑 78 项断言，Pillow / exiv2 / 自写 JPEG/PNG/WebP/TIFF 解析器交叉核对；离屏 Qt Quick 实例化真实 `PicturesPage` 跑 9 项交互断言；素材由独立生成器现场生成（多页/平铺/YCbCr TIFF、缩略图、BE、HEIC/AVIF、70 KB EXIF、重复 APP1、XMP/IPTC/ICC/COM 等）。未跑 ctest / lint。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟 | 通过 | 构建无工作；`EXIT=124`、0 条 QML 告警 |
| 修复复验（20 项） | 18 项通过；1 项部分通过；1 项仍存疑 | `R11-EXIF-01…06、08、10…20` 复验通过；`R11-EXIF-09` 的 PNG/WebP 通过但引入 AVIF 回归；`R11-EXIF-07`（MakerNote）未变，仍存疑 |
| 编码器 clear | 通过 | JPEG 的 Qt/mjpeg/jpegtran 三条路径与 TIFF clear 均无 `Lavc`/COM/Software；默认 420/444 亦无 |
| 超限与大图 | 通过 | 70 KB 单标签 EXIF 导出 JPG 现在明确失败且不发布半成品；`FFCHAN_MAX_EDITABLE_PIXELS=100` 强制 >144 MP 后 edit/preserve/clear 的 JPG/PNG/WebP/TIFF 均正确 |
| TIFF 重写 | 通过 | 多页 2→2、缩略图 edit 保留 / clear 移除、BE 保持 `MM`、平铺与 YCbCr 像素 0 差异、clear 后无旧元数据字符串 |
| 方向 | **部分失败** | PNG/WebP 已补旋转（48×64、像素与参考一致）；JPEG/TIFF/HEIC 正常；**AVIF 新回归**：`load test.avif` 为 64×48（应 48×64），导出 JPG 同样错误（见 R11-EXIF-09） |
| 编辑交互 | 通过（1 条 QML 警告） | 撤销回 preserve、批量差量 + 切图重同步、JPG→BMP 只读、无图禁用、无损恢复原格式、三个日期独立；自定义标签行 `theme.accentColor` 未定义（R11-EXIF-21） |
| 辅助元数据搬运 | 通过（有缺口） | JPEG 目标带 EXIF/XMP/IPTC/ICC/COM；PNG/WebP/TIFF 带 EXIF/XMP/ICC；JPEG APP13 IPTC 未转为 TIFF 33723/PNG/WebP（R11-EXIF-22） |
| 未验证 | — | MakerNote 厂商偏移（R11-EXIF-07）、短写/ENOSPC（R11-EXIF-08 仅代码核对）、真实 >144 MP 样张、Windows/macOS、音视频/PDF 元数据、GUI 逐屏截图 |

**本轮未验证 / 不假装通过**：真实相机 MakerNote、磁盘满短写、真实 150 MP+ 图片、Windows/macOS、音视频与 PDF 元数据、人工视觉走查；AVIF 回归已用 Qt `QImageReader`（declared 48×64、transform=0、read 48×64）确认属于产品兜底重复旋转。

---

## 0. 本轮核对（2026-12-14 14:35–15:05，HEAD `9cfab36`，EXIF 元数据专项）

**范围**：`9cfab36` 新增的图片 EXIF 读取/编辑/无损复制、常规重编码导出的 EXIF 注入与 `Software` 签名、EXIF 编辑交互（`PicturesPage` / `PicturesTabExif` / `PicturesOptions`），以及「清除元数据」与编码器自身元数据的冲突。音视频 / PDF 元数据本轮只做代码核对，**未逐项实测**。

**方法**：`cmake --build build -j4`（无工作）+ `run-isolated.sh --offscreen timeout 2s`（`EXIT=124`、无 QML 告警）；临时 C++ harness 直连 `ffchan_core` 跑 107 项容器/导出断言（`.agents/_work/`，已删）；素材由独立 Python TIFF/EXIF 构造器生成（LE/BE、JPEG/PNG/WebP/TIFF、HEIC/AVIF、IFD1 缩略图、多页 TIFF、YCbCr TIFF、70 KB 超限 EXIF、重复 APP1、XMP/IPTC/COM、截断/坏头），用 Pillow / exiv2 / 自写容器解析器独立核对；临时 Qt Quick 测试（离屏）实例化真实 `PicturesPage` 验证批量、重置、门禁与无损切换。未跑 ctest / lint（夜间手动口径）。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟 | 通过 | 构建无工作；`EXIT=124`、stderr 无 QML 告警 |
| EXIF 解析 / 序列化 | 通过 | LE/BE × JPEG/PNG/WebP/TIFF 25 个标签一致；UserComment UTF-16 LE/BE、GPS 符号/海拔、未知标签、IFD1 缩略图往返、字段编辑回环均通过；HEIC/AVIF 读取 25 个标签 |
| 单页容器注入 / 替换 / 清除 | 通过 | JPEG 始终 1 个 EXIF APP1（重复源也只留 1 个，JFIF/ICC/XMP/IPTC/COM 按模式保留或清除）；PNG `eXIf` CRC 正确；WebP 自动建/清 VP8X 标志且 RIFF 合法；TIFF 保持原字节序且像素流不变 |
| 常规重编码导出 | 部分失败 | preserve/edit 的 EXIF、Orientation=1、GPS、`FFChan v.dev with <编码器>` 签名在 JPG/PNG/WebP/TIFF 正确，过期缩略图被移除；**clear 在 JPEG/TIFF 残留 `Lavc63.24.100`（R11-EXIF-02）**；70 KB 单标签 EXIF 导出 JPG 静默全丢（R11-EXIF-03）；>144 MP 转换模式丢 EXIF（R11-EXIF-04） |
| 无损复制图片流 | 部分失败 | preserve 四格式 sha256 与原文件一致；edit/clear 像素流一致且 EXIF 正确；**多页 TIFF 2→1 页、TIFF 缩略图丢失（R11-EXIF-05）**；**TIFF clear 旧 EXIF 字节仍可字符串恢复（R11-EXIF-06）** |
| EXIF 编辑交互 | 部分失败 | 字段预填、逐项/原始标签重置、清空全部、无损锁定、批量开关可用；**批量编辑克隆预览图全部字段（R11-EXIF-01）**；撤销最后改动仍留在 edit（R11-EXIF-10）；JPG→BMP 仍可编辑（R11-EXIF-11）；关闭无损不恢复原输出格式（R11-EXIF-19） |
| 编码器 EXIF 冲突 | 失败 | clear 后 JPEG COM 与 TIFF `Software` 仍是 `Lavc…`（R11-EXIF-02）；preserve 输出同时带 `Lavc…` COM 与 `FFChan …` EXIF Software |
| 未验证 | — | MakerNote 厂商偏移（R11-EXIF-07 存疑）、短写/ENOSPC（R11-EXIF-08 存疑）、真实 >144 MP 样张、Windows/macOS、音视频/PDF 元数据、GUI 逐屏截图 |

**本轮未验证 / 不假装通过**：真实相机 JPEG 的厂商 MakerNote 兼容性、磁盘满/短写、真实 150 MP+ 图片、Windows/macOS 路径与编码器、音视频与 PDF 元数据、GUI 逐屏幕截图；EXIF 页在离屏 QML 引擎中完整实例化且 0 加载错误，但未做人工视觉走查。

---

## 0. 本轮核对（2026-12-11 04:05–04:40，HEAD `7dd07c0`，文字编码专项；只验证未改码）

**范围**：`76149ea` 新增「文字编码」页与 codec 集、`a0cb399` 分组下拉悬停修复、`7dd07c0` 字符集桥统一 / ASCII / 有损另存；相邻回归面：7 页标签重编号、托盘/悬浮控件「设置」入口、命令行文件路由、共享 `AppComboBox` / `AppContextMenu` / `SubMenuComboBox`、i18n 与文档。

**对象**：提交 `7dd07c0` 的构建产物（验证时 `build/src/FFChan` sha256 `ce72816c…`；冻结副本 `.agents/_work/lead-verify/bin/FFChan-7dd07c0`）。验证期间工作树曾出现另一会话的临时 QML 改动并多次重建 `build/src/FFChan`（该改动已撤回，未提交）；所有结论只对 `7dd07c0`。

**方法**：`cmake --build build -j4`（开局，无工作）+ 离屏冒烟；headless harness 直连 `ffchan_core`（隔离 config/TMPDIR）；隔离 Xvfb GUI 10 次运行（私有 DISPLAY、独立 config、清 DBus/Wayland、静音）；静态 QML↔C++ 契约 / i18n / 文档核对。未跑 ctest / 全量 lint（夜间口径）。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟（HEAD 主窗口） | 通过 | `cmake --build build -j4` 无工作；预置 config 后 `run-isolated.sh --offscreen timeout 3s` → `EXIT=124`；stderr 仅 FFmpeg/VDPAU/PipeWire/PulseAudio 环境噪声，**0 条 QML 告警** |
| 摘要 / HMAC（15 + 6） | 通过 | 2169 项断言：MD4/MD5/SHA-1/224/256/384/512/SHA3-256/512/BLAKE2b-256/512/BLAKE2s-256/CRC32/CRC32C/Adler-32 与 HMAC-MD5/SHA-1/224/256/384/512 对空/1B/55/56/63/64/65B/1KiB/1MiB/非 ASCII/GBK/UTF-16 写字符集/raw 文件字节逐字节一致；行序、位数、Base64、keyed 标记正确 |
| 字符集编解码 | 失败（1 根因，R9-TEXT-01）；其余 798 项通过 | 通过项：19 个字符集 × 空/ASCII/中日韩/西欧/emoji/非 BMP/NUL 样本；编码字节对 Python（UTF/ASCII/Latin-1/CP1252）与 glibc `iconv`（GB18030/GBK/GB2312/Big5/Shift_JIS/EUC-KR）；有损 `?` 回退、BOM、空输入、非法字节 lossy、另存字符集均过；**5 项失败全部是 Windows-1252 编码（R9-TEXT-01）** |
| 字节 / 文本格式矩阵 | 通过 | 1354 项：24 种字节/Base 格式 × 长度（Z85 对齐、大数 Base）/大小写/空格/填充/折行，编码逐字符对参考实现、解码回环；8 种文本格式编码对参考、解码回环；非法输入错误码稳定；大数 Base 8KB 限 |
| 桥 / 步骤 / 文件 | 通过 | 71 项：文本↔字节 1 步、同侧 0 步、`viaBytes` 2 步、raw 源/目标、`spellLiterals`、另存与 `suggestedPath`；51 项文件：32MiB / 32MiB+1、1M 字符边界、4M 输入、64K 预览、8K hexdump、只读目录、非 ASCII 路径、显式字符集 |
| 自动探测（真实文件） | 通过 54 / 失败 8 | BOM(UTF-8/16/32)、ASCII、UTF-8(BMP)、GBK、Big5、无 BOM UTF-16、二进制→raw、空文件、MANUAL 基线 `c4 e3 ba c3`→你好·GB18030 通过；非 BMP UTF-8 与 Shift_JIS/EUC-KR/带变音符 Latin-1/CP1252 误判（R9-TEXT-02/03） |
| GUI（隔离 Xvfb，10 次运行） | 7 项通过 / 2 缺陷 / 1 存疑；另 1 项按决定保持现状 | 页面渲染、hello→`68 65 6C 6C 6F`、你好+GBK→`C4 E3 BA C3`、hex+Auto→你好·识别 GB18030、摘要 15/21 行与 Base64/复制、GBK 文件对话框载入、7 页切换与输出框选择/滚动/追加；全部运行 **0 QML 告警**；缺陷 R9-SHELL-01、R9-TEXT-14，存疑 R9-TEXT-15；R9-TEXT-07 按用户决定保持现状（§6） |
| 相邻回归 | 通过 | CLI 打开 `.txt`→办公文档、`.py`→代码截图、`.png`→图片、`.mp4`→音视频均落到正确页并载入；侧栏 7 项顺序与设置最后一项正确；`toolTipWhenNotElided` 无残留引用；`SubMenuComboBox` hover 切组、点击外部关闭正常 |
| i18n / 注册 / 文档 | 通过（另有漂移） | zh/en **1323** 键相等、QML 引用 0 缺失；`textCodec.*` 173 键；所有 C++ 错误码与格式 id 均有键；`qml.qrc` 8/8、`src/CMakeLists.txt` 11/11、`Loader` 注册齐全；文档/i18n 漂移见 R9-TEXT-16 |

**本轮未验证（环境限制）**：Windows 代码页分支与 macOS iconv 构建（WIN-12）；真实托盘宿主（「设置」入口仅悬浮控件动态复现，托盘同路径只做代码核对）；字段点击单次关闭的时序归类（R9-TEXT-15 存疑）；哈希模式有损警告/文件错误两项只做服务层+代码复核（GUI 未逐屏截图）；GUI「另存为」对话框与「反向」按钮未逐屏验证（服务层另存/桥语义已逐字节验证）；XDND 拖放未注入（路由分支仅代码核对，CLI 路由已实测）。

---

## 0. 历史修复轮（2026-12-09 18:35–18:55，HEAD `47be539` + 工作树）

**范围**：§2 的 7 条 R8 欠账逐条修复并复测：合成解码上限与超限文案（R8-COMPOSE-01/03）、合成输出覆盖输入（R8-COMPOSE-02）、矩阵取消粒度（R8-COMPOSE-04）、ODT/OTT 首项本地头（R8-DOC-01）、失败日志暂存名清洗（R8-DOC-02）、`DocComposePanel.rotation` 属性覆盖（R8-QML-01）。方法：`cmake --build build -j4` + 离屏冒烟 + headless harness 直连 `ffchan_core`（`.agents/_work/harness`，隔离 config/TMPDIR）+ 私有 Xvfb/xdotool + LibreOffice 26.8 headless 复开。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟（首次向导） | 通过 | `cmake --build build -j4` 无告警；`run-isolated.sh --offscreen timeout 2s` → `EXIT=124`，stderr 空 |
| 主窗口 QML（已有配置） | 通过 | 预置 `ffchan_config.yaml` 启动主窗口，stderr 0 条 QML 告警；Xvfb 下打开「办公文档 → 图片转 PDF」，旋转按钮 0°→90° 高亮切换，面板本身不旋转 |
| R8-COMPOSE-01 64–160 MP | 通过 | 64 MP（8000²）0.65 s、72 MP（9000×8000）0.70 s（修复前失败）、159.997 MP（12649²）1.31 s 均 `ok=true`，PDF 1 页且 `qpdf --check` 通过；合成路径改为调用 `image_detail::ensureProcessImageAllocationLimit()`（1024 MiB），不再依赖是否先打开图片页 |
| R8-COMPOSE-03 >160 MP 文案 | 通过 | 13000×13000 → `图片尺寸过大（13000×13000），超过 1.6 亿像素的处理上限`（en 同键为 `%3 limit`，`formatPixelLabel` 输出 `160 MP`）；同时去掉「1.6 亿像素 的」多余空格 |
| R8-COMPOSE-02 输出覆盖输入 | 通过 | 服务层矩阵 `[a.pdf,b.pdf] → b.pdf` 与图片转 PDF 同场景均 `ok=false`「输出路径不能与输入文件相同，请选择其他文件名」，b.pdf md5 不变；队列 `enqueueDocumentComposeTask` 41 ms 判定失败并补发 `taskCompleted`，b.pdf 不变；reselect/rerun 分支同保护（rerun 实测 78 ms 拒绝） |
| R8-COMPOSE-04 矩阵取消 | 通过 | 4×4、16 张 12 MP、100 ms 取消 → 120 ms 返回「已取消」，无输出/无 `.ffchan-*` 残留（修复前需等整张 sheet，约 1.5 s）；同素材不取消 1.49 s 正常出 1 页 |
| R8-DOC-01 ODT/OTT 本地头 | 通过 | 首项 `mimetype` flags=0x0000、csize=usize=39/48、CRC 非零、无 extra（修复前 flags=0x0808、尺寸/CRC=0）；LibreOffice 26.8 复开 ODT/OTT 均成功（1 页 A4），页面中心像素 ≈ 源图 `#2277cc`，非空白 |
| R8-DOC-02 暂存名清洗 | 通过 | 输出目录只读时 `doc.docx → ro/out.pdf`：message 与 log 均为 `无法写入目标输出路径: ro/out.pdf`，无 `.ffchan-`（修复前 log 泄露 `.out.ffchan-<pid>-N.pdf`）；`convertDocument` 返回前统一 redact message+log |
| 回归 | 通过 | 矩阵正常出页（2×1 与 4×4）、图片转 PDF A4/跟随图片、DOCX 路径未动；i18n 1147 键 en/zh 相等，`services_en.json` 229 条（删 1 个已无引用的重复键、改 1 个键），QML 引用 0 缺失 |
| 单元测试 / lint | 未跑 | 按 AGENTS 夜间 / 发版口径 |

**本轮未验证**：Windows / macOS 构建与真机（只在 Linux 全量实测；ODT 首项修复是 Qt `QSaveFile` seek + miniz 回调，跨平台代码路径相同）；队列 reselect 分支（GUI 冲突解决弹窗）只做代码复核，enqueue/rerun 已实测；英文界面运行时输出未逐字截图（复用 `formatPixelLabel`，目录条目已核对）。macOS 适配改动在同批另一提交（`src/CMakeLists.txt`、`Loader`、`TaskbarProgress`、`packaging/macos/**` 等），非本轮范围。

---

## 0.1 上一轮核对（2026-12-09 17:46–18:36，HEAD `47be539`）

**范围**：上次精确核对（`5e46233`，2026-12-09 04:00）之后的两个提交：
- `64243df` fix：§2 欠账（P2-6、R7-DOC-01…10、R7-MEDIA-01/02、R7-IMG-01/02、R7-SHELL-01/02、R7-QML-01、R7-DROP-01）。
- `47be539` feat：文档「图片转 PDF / 矩阵讲义」多输入合成 + 实时预览；预览 80 px 平移夹紧、`ScaledSurface`/着色器缩放插值；转换/代码截图实时 FPS 徽标、音频源黑屏占位、CodeShot 灯箱黑边点击关闭；队列合成任务。

**环境**：Linux x86_64（16 核 / 23 GB）；Qt 6.12.1、FFmpeg 8.1、LibreOffice 26.8.3.1、Pandoc。方法按 [`TEST_METHODOLOGY.md`](TEST_METHODOLOGY.md)：构建 + 离屏冒烟；隔离配置/TMPDIR 下真实服务调用；私有 Xvfb（xcb/llvmpipe）+ xdotool。未跑 ctest / lint（夜间手动口径）。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟 | 通过（另有启动告警 R8-QML-01） | `cmake --build build -j4` 通过；`run-isolated.sh --offscreen timeout 2s` → `EXIT=124`、stderr 为空（首次向导）；**已有配置加载主窗口时**多一条 `DocComposePanel rotation` 告警（R8-QML-01） |
| 图片转 PDF（新） | 功能通过；边界缺陷 R8-COMPOSE-01/03 | 150 个产物 `qpdf --check` 全过；纸张（含跟随图片）/方向逐页 auto/边距 0–120/fit 4 种/统一比例/旋转与逐图旋转/裁白边/透明压白/页眉页码/DPI 与 maxDpi/EXIF6/AVIF·SVG/FFmpeg 回退/2000 页与 2001 拒绝/失败保留原文件；64 MP 成功、72–160 MP 解码失败，>160 MP 文案单位错 |
| 矩阵讲义（新） | 功能通过；数据安全 R8-COMPOSE-02、取消 R8-COMPOSE-04 | 预设与自定义行列（rows=0 自动）、row/column 颜色位置、gap 0/4/60、边框、序号/文件名标注、docx/pptx/pdf 逐页、5001 页上限、错误文案；预览与导出同页 meanAbsDiff 0.08–0.49；sheetIndex/zoom/viewport 钳制 |
| 合成 GUI（Xvfb） | 通过 | 「图片转 PDF / 矩阵讲义」标签渲染；添加文件后实时预览 A4 纵版 100%、缩放/翻页控件；自动输出名；入队后队列浮层「已完成 · Image → PDF」；产物 A4 1 页且内容正确 |
| 队列合成集成 | 通过 | enqueue→完成→历史含 `inputs`→重跑→输出冲突→运行中取消（273 ms，补发 taskCompleted、无输出/无残留）→排队取消（补发 taskCompleted） |
| R7-DOC-01/08 流式 ZIP / ODF | **失败（P1）** | DOCX 正常；扫描 PDF→ODT/OTT 的包 LibreOffice 打不开（R8-DOC-01） |
| R7-DOC-06 暂存名清洗 | **部分失败（P3）** | message 已干净；任务 log 仍泄露 `.ffchan-*`（R8-DOC-02） |
| R7-DOC-03/04/09/10 + P2-6 | 通过 | DPI 36/150/300/600 → 298/1240/2479/4958 px，夹取与 16 MP 降采样文案与实际一致；文本只在第 10 页也识别为文本层，扫描件 txt/md 87–91 ms 拒绝；0 字节/伪扩展名 9 类 0.34–0.60 s 明确报错无输出；Rusticl 单行/跨行横幅剥离、真实错误保留；200 ms 中止 220 ms 返回「已取消」、无输出、无 `soffice.bin`/`oosplash` 残留 |
| R7-DOC-02 空页 | 仅代码审查 | 已从 `continue` 改为报错返回；本机构造不出 `QImage::isNull` |
| 文档回归 | 通过 | md/html/docx/pdf/txt/csv/xlsx/OFD 互转 12 条内容断言、非 ASCII+空格路径、扫描 PDF 嵌图 docx；扫描 PDF→OFD/XPS、OFD→PNG 长图通过 |
| R7-MEDIA-01/02 + R7-IMG-01/02 | 通过 | 101→100、127→126、128→128、129→128、crop 1×1→2×2、1 px 源→100×100；start≥end 与 start≥duration 均拒绝；末端 start=1.999/end=2.0 产出 262 B 无流 mp4 → 队列标失败「输出为空…」且不提交；GIF 5 帧导出精确 5 帧（每帧 0.200 s），非均匀 0.1–0.5 s 输入总时长保持；像素单位 zh 显示 亿/万像素、en 显示 MP |
| 媒体回归 | 通过 | `-c copy`（mp4→mkv/mp4）、mp4→webm（vp9+opus）、mp4→avi（mpeg4+mp3）、音频→mp4 合成 1280×720 黑帧视频；逐项 ffprobe + 完整解码；reverse+trim（0.5–1.5 s 裁后反转）首帧 luma=0、zcr=0.0183 与源段一致 |
| 预览缩放/平移/着色器/FPS/灯箱 | 通过（真机 GPU 语义未验证） | PanClamp 越界余量 Pictures 75 px（横）/80 px（纵）、Convert 79/79 px，继续拖拽逐像素差 0；604% 缩放视口 900×830 无棋盘空洞（棋盘色仅 36 px、unique colors 13009），Lanczos↔Bilinear 差异 438901 px（59%）证算法生效；播放显示「● 30.0 fps」、暂停隐藏；音频→MP4 显示「纯音频源 · 生成黑场画面」纯黑 1280×720/60 fps；CodeShot 灯箱点黑边关闭、点图片不关闭、Esc 关闭 |
| R7-QML-01 退出 | 通过 | WM_DELETE 关闭 → `EXIT=0`，stderr 无 `appShell` null 告警 |
| R7-SHELL-02 / 单实例 | 通过 | 第二次无参启动弹窗、确认后退出 0；带文件转发到已有实例并切到图片页，第二进程退出 0，无挂起 |
| R7-SHELL-01 托盘批处理 | 队列侧通过；托盘仅真机 | 取消/排队取消/冲突跳过均补发 `taskCompleted`；真实托盘宿主本环境不可验证 |
| R7-DROP-01 | 代码审查通过 | `replace("%1", () => name)` 已生效；新增「合成标签页接收拖放」分支无法注入 XDND，未实测 |
| GUI / i18n | 通过 | 6 页切换、明暗主题、960×620 窄窗、设置页；i18n **1147** 键 en/zh 键集相等、QML 引用 0 缺失；`src/qml.qrc` 含 8/8 新合成文件 |
| 单元测试 / lint | 未跑 | 按 AGENTS 夜间手动口径；发版前另行执行 |

**未验证（本环境）**：Windows 注册表/COM/CLI、真实托盘通知与关闭到托盘、Wayland 置顶/最小化唤醒、真实 GPU 硬编与着色器、XDND 拖放、Windows/WPS 下的 ODT 复开、无 Qt PDF 的 `pdftoppm` 回退分支、HEIC 真解码。

**存疑（待复测 / 待产品决定）**：视频检查器的「视频编码器 / 视频尺寸」下拉在无 WM 的 Xvfb 下 xdotool 点击不弹出（同次运行音频检查器下拉正常，疑环境，需真机复核）；`endTime` 超过源时长时未被拒绝而是自然截短（2 s 源 start=0/end=99 → 输出 2.000 s 完整可解码，行为可接受，是否补显式校验待定）；提升 64–160 MP 上限后的 160 MP 全量通过未测（仅证 72 MP 在 mini 程序提升上限后可解）。

---

## 0.2 更早核对（2026-12-09 02:55–04:00，HEAD `5e46233`）

**范围**：本轮改动 = 托盘完成通知与隐藏提示、扫描件 PDF 直接嵌图导出（DOCX/HTML/ODT/RTF 等）、MIDI 拖放拦截、DesktopShortcut 拆分、文档与翻译更新。按 [`TEST_METHODOLOGY.md`](TEST_METHODOLOGY.md) 夜间手动慢测执行：真实服务调用 + 隔离 Xvfb GUI，不跑全量 ctest / lint。

| 项目 | 结论 | 证据 |
|---|---|---|
| 构建 + 离屏冒烟 | 通过 | `cmake --build build -j4` 无增量；`run-isolated.sh --offscreen timeout 2s` → `EXIT=124`，stderr 为空 |
| 扫描件 PDF → docx/docm/dotx/dotm/doc/rtf/odt/ott/html/htm | 功能通过；ODT 包规范问题见 R7-DOC-01 | 按 1/2/12 页、横版与 DPI 72–600 抽样真实转换；LibreOffice 打开页数正确、嵌图尺寸与源页一致（首/中/末页主色实测相同） |
| 文本层 PDF 回归 → txt/md/html/docx/odt/rtf | 通过 | 内置引擎与 LibreOffice 两条路径正常，文本内容完整；文本 PDF 仍走原引擎链，未被新嵌图分支截走 |
| 扫描件 → txt/md 拦截、加密 PDF、取消、同路径、失败不覆盖 | 通过 | 均快速失败并给出可读文案；预置的既有目标文件在失败后内容保持原样；无 `.ffchan-*` 暂存残留 |
| DPI 72/150/300/600 与 16 MP/页上限 | 通过（语义问题见 R7-DOC-03） | 600 dpi A4 实测 3363×4758（≈407 dpi，被上限压回）；72/150/300 像素尺寸符合预期 |
| 扫描件 → OFD/XPS | 通过（既有 native 路径） | 2 页、页面图 200 dpi、颜色一致；新嵌图器不含 ofd/xps，文档表述见 R7-DOC-07 |
| MIDI 文件拦截 | 通过 | `.mid/.midi/.kar/.rmi`（含大写）均拒绝；mp4/mkv/mp3/wav/gif 与“未知扩展名 + 有效媒体内容”的探测回退仍接受；`.mod` 由 libopenmpt 当音频接受，属既有能力 |
| 设置键默认/往返/GUI 开关/中英切换 | 通过 | 默认 `true`；旧 YAML 缺键、`off`、`1`、非法值均正确规范化；GUI 开关即时落盘并在重启后保持；中英切换后新标签即时刷新 |
| Linux 桌面快捷方式 / 打开方式（隔离 XDG） | 通过 | 创建/删除/匹配、含空格与中文路径的 `Exec` 引号、`%U`、注册/注销均正常 |
| 队列事件与取消语义 | 通过 | 实测 `taskCompleted` 触发时 `taskStatus/taskTitle` 已就绪（completed / failed / cancelled）；取消后的后续任务继续执行 |
| 托盘通知 / 隐藏到托盘提示 | 本环境不可验证（仅真机） | Xvfb 无真实托盘宿主；代码级问题见 R7-SHELL-01 |
| QML 运行期 | 通过（退出期告警见 R7-QML-01） | 向导 6 步可走完；设置页新开关渲染/切换/禁用态、960×620 窄窗正常；`qmllint` 对 2 个改动 QML 文件无输出 |
| i18n | 通过 | `i18n OK: 1061 keys`（en/zh 键集相等，QML 引用 0 缺失）；`services_en.json` 190 条覆盖本轮新增文案 |

**未验证（本环境）**：Windows 注册表 / COM / 托盘、Wayland 置顶与最小化唤醒、真实托盘通知、真实 GPU 预览与硬编、首次向导各步内容（只验证了 6 步导航）；另无 Qt::Pdf 的 `pdftoppm` 回退分支未覆盖（当前构建启用 Qt PDF，只做了代码核对）。

**按决定不修 / 已知取舍**：`.doc` 输出沿用既有“RTF 内容 + .doc 扩展名”做法（LibreOffice/Word 均可打开）；扫描件文本层只抽样前 3 页（见 R7-DOC-04）。

### 0a. 补充回归（历史遗漏项，2026-12-09 03:00–04:00）

按 `docs/arch/<模块>.md` 的验证清单补测历史项；通过项只在这里留证据，失败/存疑项写入 §2。

| 项目 | 结论 | 证据 |
|---|---|---|
| 媒体容器×编码矩阵（21 组） | 通过 | mp4/mkv/webm/mov/avi/flv/ts/m4v/ogv/wmv/mpg/gif/mp3/flac/wav/opus/ogg/m4a/aac 真实转码 + 完整解码全部通过；另测 rm/rv20、3gp/h263、m1v、dts、spx、mxf 长尾格式 |
| `-c copy` | 通过（UI 守卫） | mp4→mkv、mp4→mp4 通过；mp4→webm 由 UI 的 `canStreamCopy()` 拦截，`validateCombination()` 本身不覆盖该组合 |
| 内容正确性（reverse+trim） | 通过 | 黑白双色 + 440/880 Hz 素材，裁 0.5–1.5s 再 reverse：黑段首帧 luma=0、440Hz、zcr≈0.055；白段 luma=255、880Hz、zcr≈0.11 |
| 硬编与极端参数 | 通过 | AMD VA-API `h264_vaapi`/`hevc_vaapi` 真实编码并完整解码；crop/rotate/flip/pad/reverse/eq/blur/sharpen/5 段 EQ/混响/压缩/限幅/loudnorm/fps/stripMetadata/extraArgs 叠加成功；libx265 10-bit、libx264 444 通过 |
| 尺寸/时长边界 | 部分通过 | 4K、0.1s、101/127/129、1px 能出片；pad 奇数目标与 crop 1×1 失败（R7-MEDIA-01） |
| 音频边界 | 通过 | 8k/48k/96k、1/2/6 ch、8–512 kbps、volume、atempo、纯音频→视频容器合成、视频→无音轨均正常 |
| 字幕 | 通过 | SRT 烧录（中文/样式）、MKV 内嵌软轨 `-c:s srt`、MP4 `mov_text`、FLV 回退烧录 |
| GIF / 抽帧 / 批量 / HLS | 通过 | GIF 2s@10fps=20 帧；抽帧 101×101 OK，越界时间戳无输出（`commitOutput()` 会报“输出文件未生成”）；批量 2fps=4 帧；HLS 播放列表 + 2 段可完整解码 |
| 图片加载/导出 | 通过（动图见 R7-IMG-01） | 18 个样本（PNG/JPG/WebP/GIF/BMP/TIFF/ICO/RGBA/EXIF 6/8/1×1/100000×1/损坏）判定正确；14 种格式全部导出成功；PNG 压缩档体积单调、JPG 质量/4:4:4/渐进式、WebP 无损、ICO 多尺寸、AVIF 通过；抠图笔刷 remove 后中心 alpha=0、角点 alpha 不变 |
| 图片预览 vs 导出 | 通过 | crop/rotate 15°/blur/sharpen/corner/cropAngle 组合 RMSE=0 |
| 大图/动画边界 | 通过（GIF 帧数见 R7-IMG-01） | `FFCHAN_MAX_EDITABLE_PIXELS=1000` 下 2000×2000 进入转换模式、640px 预览、FFmpeg 导出 2000×2000；`FFCHAN_MAX_SOURCE_PIXELS` 拒绝；`FFCHAN_ANIM_FRAME_BUDGET_MB=20` 截断为 10/60 帧并返回 `pictures.loadWarning.animTruncated` |
| 文档转换矩阵（39 组） | 通过 | md/html/txt/csv/json/yaml/docx/odt/rtf/xlsx/xls/pdf 互转；输出用 LibreOffice 重新打开校验页数/内容 |
| PDF 提取 / 图片导出 | 通过 | 10 页文本 PDF→txt：12 个页标记、478 行完整；逐页 PNG 命名 `_pNN` 与自定义 `{n:03d}`；长图约 9.79MP |
| OFD | 通过 | PDF→OFD→PDF（1 页）、OFD→PNG 长图、文本型 OFD→TXT 均正常 |
| 大文档 | 通过（取消/超时见 P2-6） | 18MB body docx→PDF native 23s、→txt 0.3s；80MB body native→txt 1.4s；139MB body 被 128MiB 预算拒绝后回退 LO 成功（36s）；18MB body 强制 LO 52.6s |
| 文档边界 | 部分通过 | 截断文件报错可读、非 ASCII 路径通过、xls 遗留表格通过；0 字节/伪扩展名 docx 被 LO 当空文档转换成功（R7-DOC-09） |
| 队列 | 通过 | 冲突 rename/overwrite/skip/reselect、暂停/恢复、取消行状态与进度切换、历史开/关/损坏备份均验证；QUEUE-90 仅代码路径核对；trim 越界空输出见 R7-MEDIA-02 |
| GUI / 历史项 | 通过（个别告警另记） | 单实例无参弹窗/带文件转发/未知类型 toast；960×620 各页；CodeShot 分页 4 页、复制长图 11046px、第 2 页行号从 101 起；大图转换模式；关闭到托盘/重开/退出/`--tray`；R6-21/R7-CODE-01/R7-SCROLL-01/R6-07/R6-11/R6-19/D9 复测通过，QUEUE-90 仅代码路径核对 |

**仍未验证**：Kindle MOBI/AZW3（无样本）、加密 OFD、无 Qt::Pdf 构建的 `pdftoppm` 回退分支、Windows/真实托盘/Wayland（见 §4、§4b）。

---

## 0.3 历史核对（2026-12-05 22:00）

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

**§2 历史状态（2026-12-05）**：当时仅剩 P2-6「服务内部同步解析段不可中断」（引擎子进程现在会被整棵树杀掉）。M-13 按决定不修；P2-10 与 M-11 已修。2026-12-09 夜间验证新增 R7-DOC-01…08、R7-QML-01、R7-DROP-01、R7-SHELL-01，见 §2。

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
| （无） | 当前无未修缺陷 | — | — | — | — | 2026-12-22 本轮已清空 §2（R12 全部 12 项 + R11-EXIF-07 修复；R7-SHELL-01 / R10-TEXT-01 用户真机确认关闭）。 |

> 2026-12-22 已修复并移入 §6：`R12-UI-01`–`06`、`R12-FFMPEG-01`、`R12-HDR-01`–`03`、`R12-HEIC-01`–`02`（共 12 项）。
>
> 2026-12-13 已修复并移入 §6：`R9-SHELL-01`、`R9-TEXT-01`–`06`、`R9-TEXT-08`–`16`（共 16 项）。Windows / 真机类未验证项见 §4、§4b。
>
> 2026-12-14 已修复并移入 §6：`R11-EXIF-01`–`06`、`R11-EXIF-08`–`22`（共 21 项；`R11-EXIF-07` 仍存疑，留在 §2）。

## 3. 待用户拍板 / 权衡

**2026-12-21 本轮新增：**

- **JFIF 输入默认格式**：`.jfif` 载入后当前选中 JFIF 输出（建议 `.jfif`），`ImageContainer` 内部规范为 JPG；若期望像 `.jpeg` 一样统一为 JPG，需要改 `PicturesFiles.js` / `PicturesPageActions.js`。本轮未按缺陷计。
- **HDR「SDR · BT.709」语义**：当前只改写色彩元数据、不做像素转换；若要作为真正的 HDR→SDR 转换，需与 tone map 使用同一转换链或调整选项文案。本轮未按缺陷计。

原七条（DEC-03/04/07、R6-09、R6-20/21/22）已于 2026-12-05 全部拍板：六条已关闭 / 已实现，`R6-DEC-04` 转为 §2 的实现任务。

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
| WIN-10 | 桌面快捷方式 / 打开方式（DesktopShortcut 拆分后）的 Windows COM 实现 | P3 | 仅 Windows 可验证 | HEAD `5e46233` | `src/core/shell/DesktopShortcut.cpp`、`OpenWithRegistry.cpp`、`OpenWithRegistryInternal.h` | Linux 隔离路径已实测创建/删除/匹配与含空格、中文的 `Exec` 引号；`IShellLink`/注册表路径仅在 Linux 编译通过，未真机验证。 |
| WIN-11 | 老 Intel 核显（Gen7 及更早，如 HD 4000 / Ivy Bridge）QSV 硬编不可用；MediaFoundation 兜底已接入候选 | P3 | 真机已验证（结论：救不了核显） | 2026-12-10 用户反馈（朋友机：Intel HD 4000 + AMD 独显，FFmpeg gyan 8.1.1 full） | `src/services/ffmpeg/FfmpegCapabilityProbe.cpp`、`FfmpegVideoArgs.cpp` | `h264_qsv` 已在 `-encoders` 里但空编码必失败：现代构建走 oneVPL，媒体运行时最低第 5 代 Broadwell；AMF 正常。`h264_mf` / `hevc_mf` / `av1_mf` 已接入 Windows 候选（探测与转码都带 `-hw_encoding 1`，输入像素格式按 MFT 实测选择）。朋友机实测 `h264_mf -pix_fmt nv12 -hw_encoding 1` 空编码成功，MFT 为 `AMDh264Encoder`（AMD 独显驱动）——mf 落到独显、不是 Intel 核显；核显 QSV 在本机无解，libmfx 老 FFmpeg 是否再试由用户决定。 |
| WIN-12 | 文字编码 Windows 代码页分支与 macOS iconv 构建 | P2 | 仅 Windows / macOS 可验证 | 2026-12-11 验证 | `src/services/textcodec/TextCodecCharset.cpp`（`windowsCodePage` / `MultiByteToWideChar` / `WideCharToMultiByte` 分支）、`CMakeLists.txt`（`find_package(Iconv)`） | Linux 已实测 glibc iconv 路径；Windows 代码页的严格 / permissive 重试、`WC_NO_BEST_FIT_CHARS` 与代理对，以及 macOS iconv 构建均未编译验证。最低复测：Windows 上 GBK / GB18030 / Big5 / Shift_JIS / EUC-KR 往返 + ASCII 有损另存各一次。 |
| WIN-13 | Windows 系统强调色改为优先读 Explorer\Accent\AccentColorMenu | P3 | 仅 Windows 可验证 | 2026-12-21 代码复核 | `src/core/sysfetch/SystemAppearance.cpp`（getSystemThemeColor 的 Windows 分支） | 优先级改为 `Explorer\Accent\AccentColorMenu` → `DWM\AccentColor` → 初始调色板；需真机核对键缺失/为 0/与 DWM 不一致时设置页色板与首启默认主题色，Wine 下未覆盖。 |

### 4b. 其他真机 / 真实桌面无法验证（非 Windows 专项）

| 编号 | 标题 | 级别 | 状态 | 来源 | 源码位置（原报告原样） | 说明 |
|---|---|---|---|---|---|---|
| REAL-01 | KDE Wayland 悬浮控件置顶 / 去任务栏（KWin 脚本）、展开与移动 | P1（按需求重要性） | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L76-77、L81）、§3 第 4 步（L58-62） | `src/app/AppShell.cpp`、`qml/components/FloatingDropWidget.qml` | Qt 6.12 Wayland 无 layer-shell / keep-above / skip-taskbar，只能靠 KWin 脚本；非 KDE 合成器无等价手段。2026-12-05 深夜重写拖拽/展开/收起的两阶段几何与阴影（见 `docs/arch/shell.md`），待用户在真实桌面复测拖拽、松手、收起动画。 |
| REAL-02 | 拖文件到悬浮控件（XDND / Wayland DnD） | P2 | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L78） | `FloatingDropWidget.qml` DropArea → `appShell.openFiles()` | 下游路由由 GUI 测试覆盖，控件入口未实测。 |
| REAL-03 | 真实桌面系统托盘 | P2 | 未验证（仅真实桌面） | `HANDOFF_RESIDENT_TRAY.md` §5（L79） | `src/app/AppShell` 托盘 / DBus StatusNotifier | Xvfb 无托盘宿主；关闭到托盘、`--tray` 隐藏启动只在 Xvfb 验证。HEAD `5e46233` 新增任务完成/隐藏到托盘通知：本环境开关可渲染、配置可持久化，但通知输出无宿主，仍需真实托盘复测。 |
| REAL-04 | 真实 GPU 预览/着色器/HDR/10-bit、真实声卡混音；M-pause 黑屏复测 | P2 | 未验证（仅真实硬件） | `REGRESSION_ROUND6.md` §7 第 6 条、§3.2 M-pause（L138） | `qml/pages/convert/ConvertVideoStage.qml`、`ConvertPlayback.qml`；`AudioPreviewEngine`；`shaders/video_fx.frag` | llvmpipe/null sink 下无法判断；M-pause 疑环境，需原生 GPU 复测。 |
| REAL-05 | 首次向导 6 步完整走查 | P3 | 未验证（仅真实桌面） | `REGRESSION_ROUND6.md` §3.5（L213）、§5.2 | `qml/Wizard.qml` + `qml/wizard/` | 2026-12-09 在 Xvfb 用 xdotool 点击 Next 已走完 6/6 步（按钮坐标点击可用）；各步内容、FFmpeg 下载与系统集成未逐项核对。 |
| REAL-06 | Wayland 最小化窗口唤醒（新的 hide/show remap） | P2 | 未验证（仅真实桌面） | HEAD `5e46233` | `src/app/AppShell.cpp:264-282` | Qt 6.12 Wayland 无 unset_minimized，改为 `hide()` + `show()` 重映射。需在 KDE/GNOME Wayland 验证还原、焦点、最大化状态与第二实例 / 悬浮控件激活路径。 |

## 5. 自动化基线现状（快照）

> `AGENTS.md` 明确不要写死「N/N 全绿」；下表只是**时间点快照**，交付前以自己实跑的 `ctest -N` / `ctest` / `run_lint.py` 为准。

| 项 | 最近一次数字 | 时间 / 出处 | 备注 |
|---|---|---|---|
| 离屏冒烟 | `EXIT=124`；stderr 空（向导） | 2026-12-12 18:37 合并后 | 预置 config 的主窗口冒烟同样 `EXIT=124`，仅环境类音频 / portal 噪声，0 条 QML 告警 |
| 全量 ctest | 未跑（夜间手动测试按方法论不跑；只做真实服务调用） | — | 发版前按需跑 |
| 严格 lint | 未跑（本轮只做 i18n 键集静态检查） | — | 发版前跑 `run_lint` |
| 当前工作树 | 合并提交（parents `7dd07c0` + `d2529b0`）；工作树干净；5 个纯逻辑单测未跑 | 2026-12-12 18:40 合并后复核 | 合并时补了 `OpenWithRegistry.cpp` 的 `Q_OS_MAC` 守卫（远端版本在 Linux 上编不过） |
| i18n 键 | **1350**（`en.json` 与 `zh_CN.json` 键集相等，QML 引用 0 缺失；本地 1323 + 远端 27） | 2026-12-12 18:35 合并后实测 | `translations/services_en.json` 条数未重数 |
| 构建产物 | 4,515,416 B（约 4.31 MiB，MinSizeRel + LTO，合并后 Linux 构建） | 2026-12-12 18:37 | 以实际打包为准 |
| 文字编码专项（本轮） | 4510 断言：摘要 2169 / 字符集 803 / 格式 1354 / 桥 71 / 文件 51 / 探测 62；GUI 10 次运行、0 QML 告警 | 2026-12-11 04:40 | 明细见 §0；缺陷 R9-* 见 §2 |
| 手动夜间覆盖 | **2026-12-11 文字编码专项**：转换 / 桥 / 字符集 / Base / 摘要 / 文件上限 / 自动探测 / 7 页与设置入口 / CLI 路由；**历史**：合成、文档矩阵、媒体、队列、单实例 | 2026-12-11 | 未验证项见 §4、§4b 与 §0 末段 |

## 6. 已修 / 已关闭索引

| 编号 | 一句话 | 轮次 / 提交 |
|---|---|---|
| R11-EXIF-07 | `ExifDocument` 记录原 TIFF 字节序与 `MakerNote(0x927C)` 偏移，`serializeInternal` 保留字节序并以避让保留槽把 `MakerNote` 钉回原偏移（超限时降级紧凑/剥离） | 2026-12-22 工作树 |
| R7-SHELL-01 | 托盘批处理通知在取消/跳过/入队拒绝时的汇总与计数修复，用户真机确认关闭 | 2026-12-22 用户确认 |
| R10-TEXT-01 | 文字编码页改为 `Flickable` + `TextArea.flickable` 并在更新后保位轻推重绘，用户真机确认关闭 | 2026-12-22 用户确认 |
| R12-UI-01 | `HelpTip.qml` 补 `import QtQuick.Controls` 并改用 `Popup.CloseOnPressOutsideParent`，消除 `Popup` 未定义告警且避免二次点按先关后开 | 2026-12-22 工作树 |
| R12-UI-02 | `ConvertGlue.qml` 监听 `ffmpeg.onHwEncodersChanged()` 重新同步编解码器列表（未改动参数时重选默认，已改动时保留当前选择） | 2026-12-22 工作树 |
| R12-UI-03 | `TextCodecInputPanel.qml` 与 `CodeShotEditorPane.qml` 改为从 `TapHandler.parent` 映射到 `editor`，消除滚动偏移二次叠加 | 2026-12-22 工作树 |
| R12-UI-04 | `FloatingDropWidget.qml` 移除对 `panelWin.width/height` 的命令式赋值以保留高度绑定，并在 `onHeightChanged` 夹紧后同步 `panelPosX/Y` 与 `anchorX/Y` | 2026-12-22 工作树 |
| R12-UI-05 | `SettingsPage.qml` 在 `applyFfmpegPath`/`verifyCurrentPath` 统一 `trim()`，首尾空白路径验证通过后正常落盘 | 2026-12-22 工作树 |
| R12-UI-06 | `Wizard.qml` 增加 `verifyingFFmpeg`/`userSelectedFFmpeg` 状态与 `selectFfmpegPath()`，后台扫描不再覆盖在途校验或用户刚选/刚装的路径 | 2026-12-22 工作树 |
| R12-FFMPEG-01 | `FfmpegCapabilityProbe.cpp` 缓存命中分支递增 `m_probeGeneration`，作废切回前的在途探测回调 | 2026-12-22 工作树 |
| R12-HDR-01 | `FfmpegVideoArgs.cpp` HDR→SDR 改用 `zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=...,zscale=t=bt709:m=bt709:r=tv`，HDR10/HLG 实测亮度正常 | 2026-12-22 工作树 |
| R12-HDR-02 | `FfmpegVideoArgs.cpp` 将 tonemap 滤镜链插入 `hwUploadInsertPos()` 之前（VAAPI 下不冗余追加 `yuv420p`），实测 `h264_vaapi` 通过 | 2026-12-22 工作树 |
| R12-HDR-03 | `FfmpegFilters.cpp` 10-bit VAAPI HDR 上传 `format=p010`（实测 `hevc_vaapi` 输出 `yuv420p10le`+PQ），`FfmpegValidation.cpp` 与 UI 拦截 8-bit 编码器/显式 8-bit `pixFmt` 搭配 HDR10/HLG | 2026-12-22 工作树 |
| R12-HEIC-01 | `ImageHeicMux.cpp` 对宽或高 >65535 的 grid 设 `flags=1` 并以 32 位写入宽高（`iloc` 同步改为 12 字节） | 2026-12-22 工作树 |
| R12-HEIC-02 | `ImageHeic.cpp` 将 `padImageForHevc`/大图路径编码尺寸下限提升至 16×16（复用 `clap` 盒裁回原始尺寸），解决 <16 px 图片导出失败 | 2026-12-22 工作树 |
| R11-EXIF-01 | 批量 EXIF 改为差量映射 + 切图重同步；UI 实测只发 `artist`，第二张相机/无 GPS 字段不被克隆 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-02 | FFmpeg 图片编码加 `-fflags +bitexact`，clear 走容器清洗；JPEG（Qt/mjpeg/jpegtran）与 TIFF clear 均无 `Lavc`/COM/Software | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-03 | 超 64 KB EXIF 导出 JPG 改为返回错误并中止，无半成品；直接注入同样报错 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-04 | >144 MP 的 preserve/edit 经 `applyExportExif` 注入 EXIF，clear 仍清洗；QA 钩子四格式复验通过 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-05 | TIFF 重写保留多页/缩略图/原字节序/平铺与 YCbCr 像素；多页 2→2、缩略图 edit 保留 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-06 | TIFF 从空白头重拼，clear 后无旧 EXIF/GPS/Artist 字符串残留 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-08 | `rewriteEncodedFile` 校验 open/write/flush，失败在发布前中止（短写本身未能在本环境复现） | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-10 | `recomputeExifMode()` 按当前值回收 edit/preserve；字段/原始标签/自定义标签重置与纯 EXIF 脏标记 UI 复验通过 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-11 | 新增 `exifWritable`：目标不支持 EXIF 时页签只读，`buildOptions` 强制 preserve/空字段；JPG→BMP 复验通过 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-12 | 非法 GPS 文本保留原坐标；显式空串才删除；非法 ISO/海拔同样保留旧值 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-13 | 拆分为 dateTimeOriginal/dateTimeDigitized/dateTime 三项独立字段，C++ 与 UI 复验通过 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-14 | `isSoftwareRawEditEntry()` 统一识别 `0x0131`/`0131`/`Software`/数字 tag，三种写法复验通过 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-15 | `extractPngExif` 统一 unwrap，带 `Exif\0\0` 前缀的 PNG eXIf 可读并保留 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-16 | 无损写/直拷校验目标扩展名与源格式一致（jpg/jpeg、tif/tiff 互通）；错配返回错误且不落盘 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-17 | 原地保存继承原文件权限，0644 实测保持 0644 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-18 | `exifTabSupported` 要求已加载图片，无图时页签禁用 | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-19 | 记录 `preLosslessFormatIndex`，关闭无损后恢复原输出格式（PNG→开→关仍 PNG） | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-20 | 常规重编码 preserve/edit 搬运辅助元数据：JPEG 目标 EXIF/XMP/IPTC/ICC/COM 完整；PNG/WebP/TIFF 的 XMP/ICC 已带（IPTC 跨容器缺口见 R11-EXIF-22） | 2026-12-14 复验（`66ea2a9`） |
| R11-EXIF-09 | 方向兜底限定 PNG/WebP（AVIF/HEIC/JXL 已自行摆正），超大图路径先取 format；AVIF/PNG/WebP/JPG/TIFF 预览与导出 48×64 | 2026-12-14 工作树复验（基于 `66ea2a9`） |
| R11-EXIF-21 | 6 处 `theme.accentColor` 改 `theme.accentBorderColor`，自定义标签页零 QML 警告 | 2026-12-14 工作树复验（基于 `66ea2a9`） |
| R11-EXIF-22 | 新增 APP13/8BIM ↔ IIM ↔ PNG Raw profile iptc 转换；JPEG↔TIFF(LE/BE)↔PNG 内容级校验通过，clear 全剥离，WebP 无 IPTC 块已写入手册 | 2026-12-14 工作树复验（基于 `66ea2a9`） |
| R9-SHELL-01 | `AppShell::openSettings()` 改为 `selectTab(6)`，隔离 Xvfb 实测悬浮控件右键设置正确进入「设置」页 | 2026-12-13 工作树 |
| R9-TEXT-01 | 修复 `encodeWindows1252()` 区间分支，27 个 CP1252 专用字符编解码及 C1 拒编实测通过 | 2026-12-13 工作树 |
| R9-TEXT-02 | `printableRatio` 与 `scanUtf8` 按 UCS-4 码点计算，含 emoji / 扩展 B 非 BMP UTF-8 自动探测与往返通过 | 2026-12-13 工作树 |
| R9-TEXT-03 | `detectLegacyCharsetOnSample` 多维度字频评分并淘汰 C1/PUA、并列竞选西文单字节，Shift_JIS / EUC-KR / GB18030 / Big5 / Latin-1 / CP1252 / 随机二进制全过 | 2026-12-13 工作树 |
| R9-TEXT-04 | `TextCodecPage.qml` `runHashes()` 读取 `warningCode` 并在 `TextCodecHashPanel.qml` 展示替换 `?` 警告 | 2026-12-13 工作树 |
| R9-TEXT-05 | `TextCodecOutputPanel.qml` 错误横幅去掉 `mode === "convert"` 限制并清理 `TextCodecHashPanel.qml` 重复红字，摘要模式载入 >32 MB 报错提示可见 | 2026-12-13 工作树 |
| R9-TEXT-06 | 新增 `decodeFileBytesWithCharset()` 采样探测 + 流式 UTF-8/16/32 扫描 + 64 KiB 缓冲 `iconvConvert`，32 MiB ASCII/GBK/随机二进制实测耗时降至 28 ms / 120 ms / 18 ms | 2026-12-13 工作树 |
| R9-TEXT-08 | `TextCodecPage.qml` 补回 `loadedKind` 并在 `applyLoaded`/`closeFile` 同步，二进制文件页脚显示 `· 二进制 ·` | 2026-12-13 工作树 |
| R9-TEXT-09 | 0 步字节↔字节与哈希字节输入跳过 `readCharset` 重拼写，`spellLiteralsInCharset` 有损替换传播 `charsetEncodeLossy` 警告 | 2026-12-13 工作树 |
| R9-TEXT-10 | 新增 `TextCodecService::estimateSaveBytes()` 并响应 `saveCharset`，信息行显示真实 `saveByteCount` | 2026-12-13 工作树 |
| R9-TEXT-11 | `TextCodecPage.qml` `flushPendingConvert()` 在 `saveOutput`/`copyOutput`/`swapFormats` 前立即冲刷 `convertTimer` | 2026-12-13 工作树 |
| R9-TEXT-12 | `decodeUrlUnicodeToText` / `appendLiteral*` 拒绝孤立代理项，`encodeTextStrict` UTF 分支拒绝孤立代理项使 UTF-16/32 另存正确替换 `?` 并报 `lossy=true` | 2026-12-13 工作树 |
| R9-TEXT-13 | `encodeBigInt()` 对空字节直接返回空串，5 个大数 Base 空输入编解码幂等通过 | 2026-12-13 工作树 |
| R9-TEXT-14 | `SubMenuComboBox.qml` `Popup` 设置 `focus: true` 与 `onClosed` 清焦点，Esc 关闭实测通过 | 2026-12-13 工作树 |
| R9-TEXT-15 | `SubMenuComboBox.qml` 改在 `onAboutToHide` 记 `closedAt` 并配合 `pressedWhileOpen`，连续 6 次点击本体 0/6 重开 | 2026-12-13 工作树 |
| R9-TEXT-16 | 同步 `MANUAL.md` §7、`docs/arch/textcodec.md` 与 `TextCodecCharset.h`/`TextCodecService.h` 注释，并清理 `zh_CN.json`/`en.json` 中 23 个无引用/过时 `textCodec.*` 键（含 `warning.charsetEncodeFailed`） | 2026-12-13 工作树 |
| R9-TEXT-07 | 旧字符集下隐藏 6 种 Unicode 目标格式并重置目标：**按用户决定保持现状（wontfix）**——Unicode 目标格式不经过桥，与字符集选择同屏无意义 | 2026-12-11 用户决定 |
| R8-COMPOSE-01 | 合成解码前提升进程级 Qt 图像分配上限到 1024 MiB（复用 `ensureProcessImageAllocationLimit`），64 / 72 / 160 MP 实测通过 | 2026-12-09 工作树 |
| R8-COMPOSE-02 | 服务层与队列对全部 `inputs` 做输出同路径保护（enqueue / reselect / rerun），命中即拒绝并补发 `taskCompleted` | 2026-12-09 工作树 |
| R8-COMPOSE-03 | 超限文案改用 `formatPixelLabel`（`1.6 亿像素` / `160 MP`），并去掉单位与「的」之间多余空格 | 2026-12-09 工作树 |
| R8-COMPOSE-04 | 矩阵 sheet 内逐格检查 `isConversionAborted()`，16 格 100 ms 取消 120 ms 响应、无残留 | 2026-12-09 工作树 |
| R8-DOC-01 | `ZipMini::StreamWriter::addStoredEntryWithKnownSize()`：ODF `mimetype` 首项本地头回填真实尺寸/CRC 并清 bit3，LO 复开 ODT/OTT 通过 | 2026-12-09 工作树 |
| R8-DOC-02 | `redactStagingPath()` 统一替换 `convertDocument` 返回的 message / log 中的 `.ffchan-*` 暂存路径 | 2026-12-09 工作树 |
| R8-QML-01 | `DocComposePanel` 属性改名 `rotationDeg`（同步 `DocComposeLogic.js` / `DocComposeImageOptions.qml`），主窗口与图片转 PDF 页零 QML 告警 | 2026-12-09 工作树 |
| P2-6 | `ScopedConversionAbort` 协作中止 + 固定超时截止，引擎链中止后不再回退 native/catch-all，native 解析与排版循环按片检查中止 | 2026-12-09 工作树 |
| R7-DOC-01 | `ZipMini::StreamWriter` 首项无压缩写 `mimetype`（`MZ_NO_COMPRESSION`）并给 `manifest.xml` `/` 补 `manifest:version="1.2"`，实测 `file --mime-type` 为 `application/vnd.oasis.opendocument.text`；**2026-12-09 复测：扫描 PDF→ODT/OTT 的 LO 复开失败 → 已由 R8-DOC-01 修复（首项本地头写真实尺寸/CRC）** | 2026-12-09 工作树 |
| R7-DOC-02 | 代码审查确认：Qt PDF / pdftoppm 单页渲染失败时立即报错中止，不再 `continue` 静默丢页 | 2026-12-09 工作树 |
| R7-DOC-03 | 图片/嵌图 DPI 下限对齐 36、`DocExportFooter` 不再把图片 DPI 传给非图片目标、夹取/16 MP 降采样时在完成文案明确提示实际 DPI | 2026-12-09 工作树 |
| R7-DOC-04 | `probePdfTextLayer()` 扫描全部页（>500 页步长抽样含末页）且 `pdftotext` 全文复核，4 页后置文本样本实测识别为 `HasText` | 2026-12-09 工作树 |
| R7-DOC-05 | HTML 扫描件导出媒体上限按 base64 膨胀率折减为 `kMaxTextEncodedMediaBytes * 3 / 4`（72 MiB 原图 ≈ 96 MiB 输出） | 2026-12-09 工作树 |
| R7-DOC-06 | `PdfImageEmbedOptions::displayOutputPath` + 报错替换 `workPath → outputPath`，不再暴露 `.ffchan-*` 暂存文件名；**2026-12-09 复测：message 已清洗，log 仍泄露（R8-DOC-02）** | 2026-12-09 工作树 |
| R7-DOC-07 | 同步修正 `DOCUMENTS.md` 与 `docs/arch/documents.md` 中 `probePdfTextLayer` 目标清单、全页探测及扫描件 PDF→OFD/XPS 走 200 DPI 封包路径的描述 | 2026-12-09 工作树 |
| R7-DOC-08 | `ZipMini::StreamWriter` 直接通过 `mz_zip_writer_init` 自定义写回调流式写入 `QSaveFile`，DOCX/ODT 嵌图不再整包驻留 `QMap` + miniz 堆 | 2026-12-09 工作树 |
| R7-QML-01 | `Loader.cpp` 调整 `AppShell` 早于 `QQmlApplicationEngine` 声明并加 `ShellUiGuard::shutdown()`，销毁 QML 窗口后再销毁引擎，实测退出零 `appShell` null 告警 | 2026-12-09 工作树 |
| R7-DROP-01 | `MainWindowDropRouter.qml` toast 文件名替换改用函数替换 `() => name`，免疫 `$&`/`$`/`$'` 模式 | 2026-12-09 工作树 |
| R7-MEDIA-01 | `FfmpegVideoArgs` 在 `buildVideoFilters` 前对需偶数尺寸的编码/像素格式预先偶数对齐 `width`/`height`/`cropW`/`cropH`，修复 `pad 101×101` / `crop 1×1`，并在 `ConvertVideoQualitySections` 提示自动对齐 | 2026-12-09 工作树 |
| R7-MEDIA-02 | `buildTranscodeArgs` / `buildBatchFramesArgs` / `buildGifArgs` 拒绝越界/`start>=end` trim，且 `QueueJobs` 捕获 `Output file is empty, nothing was encoded` 标失败不提交空容器 | 2026-12-09 工作树 |
| R7-IMG-01 | GIF 动图导出不再追加重复末尾帧，改用 `-final_delay` 保留末帧时长，实测 5 帧 GIF 导出精确 5 帧 | 2026-12-09 工作树 |
| R7-IMG-02 | `formatPixelLabel()` 按当前语言格式化 `亿像素` / `万像素` / `MP`（实测 600MP 中文报 `6 亿像素` / `1 亿像素`，英文报 `600 MP` / `100 MP`） | 2026-12-09 工作树 |
| R7-DOC-09 | `validateInputDocument()` 拒绝 0 字节文件及与魔数不符的伪 ZIP/PDF/RTF/XML 文档，实测 0B/伪 `.docx` 明确报错 | 2026-12-09 工作树 |
| R7-DOC-10 | `cleanEngineOutput()` 剥离单行与跨行 `=== Rusticl (perf )?warning: … ===` 噪声，保留真实错误信息 | 2026-12-09 工作树 |
| R7-SHELL-02 | `Loader.cpp` 仅在 `socket.state() != QLocalSocket::UnconnectedState` 时调用 `waitForDisconnected(200)` | 2026-12-09 工作树 |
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
| DOC-BIG-01 | 超大正文文档全引擎失败：26 MB docx 的 `document.xml` 解压后 304 MB，LibreOffice 要分钟级，60 s 超时被掐断，原生解析 >128 MiB 预算后报「文档内容过大」（2026-12-09 复测：80MB body 通过、139MB body 被拒） | `documentBodyBytes()`（只读 zip 目录）+ `engineTimeoutMs()`（正文 ≤32 MiB 60 s，之后 2 s/MiB，媒体另加 0.5 s/MiB，上限 10 min）；引擎链不精简；原生解析改报「内容过大」 | 2026-12-05 工作树 |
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

---

## 7. macOS 待修（2026-12-12 合并 `origin/main` `d2529b0` 时并入；原文是远端把本文件覆盖成的「待修问题」清单，内容原样保留）

### macOS：offscreen 平台下 popupPolish 定时器段错误（已兜底，根因待查）

- **现象**：`QT_QPA_PLATFORM=offscreen` 启动约 3 秒后，主线程在 `objc_opt_isKindOfClass` 里 `EXC_BAD_ACCESS / address=0x1e` 崩溃，栈为 `QTimer::timeout → AppShell::start 的 lambda → mac::makeWindowClear → nsWindowFor`。cocoa 平台（真机）未复现。
- **原因**：非 cocoa 平台下 `QWindow::winId()` 不是 `NSView`，值可能是 0 或内部句柄；`nsWindowFor()` 的 `isKindOfClass:` 对这类指针属于未定义行为。
- **已做**：`AppShell::start` 的 popup 打磨定时器在非 cocoa 平台直接返回（`src/app/AppShell.cpp`），CI 冒烟不再崩。这层部署前的根因（winId 生命周期）没有深挖。
- **验证**：`packaging/macos/smoke-launch.sh <app>/Contents/MacOS/FFChan 8` 连续 3 次通过。

### macOS：popupPolish 循环里的 `return` 应该是 `continue`

- `src/app/AppShell.cpp` 的 `for (QWindow *window : windows)` 里，遇到第一个非 Popup 窗口就 `return` 整轮退出。主窗口永远排在最前且不是 Popup，所以「把 QML Popup 的 NSWindow 背景清成透明」这件事实际上几乎不生效——与注释里「Popups only」的意图不符。
- 没改：改成 `continue` 会让这段 macOS 专有路径真正跑起来，属于未实测的行为变化（macOS 是尽力而为支持），要改先在真机上开一轮 popup 视觉确认。
