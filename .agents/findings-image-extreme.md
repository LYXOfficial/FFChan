# ImageService 极端参数 / 损坏输入容错测试报告（task-6）

- 任务：在 task-2 基础上追加图片极端参数、损坏输入、参数叠加容错测试。
- 测试文件：`tests/unit/tst_image_extreme.cpp`（42 通过 / 2 失败 / 1 跳过）
  - 跳过项 `childScenario` 是隔离子进程专用槽，正常进程内运行按设计 QSKIP。
  - 3 个 `isolated*` 内存隔离用例在非 Unix 环境会自动 QSKIP（依赖 bash + `ulimit`）。
- 结论：**2 个缺陷**（P2 × 1、P3 × 1）；无 P0 / P1。极端参数、损坏输入、全参数叠加均未崩溃、未长时间卡死。
- 本报告只记录问题，**未修改 `src/`、`qml/`，未 revert 任何用户未提交改动**。

---

## 1. 快照 / 环境

| 项目 | 值 |
| --- | --- |
| 报告快照时间 | 2026-12-02T02:21+08:00（task-6 开始于 2026-12-02T02:09+08:00） |
| 仓库 HEAD | `b22795a feat: restructure project, add workbench pages and version label (v0.2)` |
| 工作树状态 | 存在用户并发编辑（其他 `src/`、`qml/`、根 CMake/Makefile 文件被并发修改）；本任务只新增测试与 `.agents/` 报告，未触碰/回滚这些改动 |
| `src/services/ImageService.cpp` | md5 `771a99f3a73483427996b19760d81c0f`，mtime `2026-12-02 00:34:29 +0800`（本任务期间未变） |
| `src/services/ImageService.h` | md5 `e91a4421f3fcf4c939e02a210271dec0`，mtime `2026-12-02 00:33:13 +0800`（本任务期间未变） |
| Qt | 6.12.1（`QImageReader::allocationLimit()` 默认 **256 MiB**） |
| FFmpeg | n9.1，`/usr/bin/ffmpeg`；png/gif/libwebp/libwebp_anim/libaom-av1/targa/tiff/jpeg2000/qoi/exr/hdr 编码器可用 |
| 平台 | Linux x86_64，16 核；`QT_QPA_PLATFORM=offscreen`（ctest 已设置） |
| 运行内存 | 系统 23 GiB 总内存，测试时约 4 GiB 可用，`/tmp` 12 GiB 可用 |
| 内存隔离 | 子进程由 bash 设置 `ulimit -v 3145728`（3 GiB 地址空间）、`ulimit -f 2097152`、`ulimit -t 170` |
| 构建 | `tools/test/build_tests.sh` → `build-tests/`（Debug + ccache + Ninja） |
| fixtures | `build-tests/test-fixtures`（`sample_image.png`、`sample_anim.gif` 等） |

### 覆盖内容概览（tst_image_extreme）

1. **导出极端参数**：crop 负数/越界/0 宽高/极小区域；目标尺寸 0/1/100000/16384/负数；rotate 45/360/−90/1e9；cornerRadius 100/200/1000/−50；blur/sharpen/vignette/tint 1000；alpha 填充非法模式/颜色；ICO `{16,256}`/`{512}`/重复/空/非法；GIF colors 0/2/256、loop −1/0/5/1000/70000、非法 dither/stats；GIF 帧延时 0 与 0xFFFF（按有符号即 −1）；JPG/WebP/PNG quality 0/100；AVIF speed 0/10；动图 GIF/WebP 1×1 极端输出。
2. **损坏/异常输入**：空文件、0 字节 GIF、垃圾文本伪装 png/gif、截断 png/jpg/webp、仅 GIF 文件头、PNG 改名 .jpg / .mp4、SVG、单帧 GIF、3000×3000 头部损坏 PNG、12000×12000 有效 PNG（隔离子进程）。
3. **参数叠加**：抠图（global + Keep 笔刷）+ 裁剪 + 45° 旋转 + 水平翻转 + 亮度/对比度/饱和度/色相 + warm 滤镜 + 模糊/锐化/色调/暗角 + 40% 圆角 + PNG/JPG/GIF/ICO 格式参数同时开启；以及“极端叠加到 1×1 输出”。
4. **内存风险隔离**：100000×100000 导出、16384×16384（UI IntValidator 上限）导出、12000×12000 有效源图加载，均在带 RLIMIT 的子进程中执行，崩溃/OOM 不会带崩测试进程。

全部输出使用 `QTemporaryDir`，测试可重复运行（连续两次结果一致）。

---

## 2. 失败用例表

### 缺陷 F-EXT-02（P2）：PNG 压缩滑块完全无效，所有 PNG 均以“无压缩”写出（体积约放大 30 倍）

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `tst_image_extreme: pngCompressionParameterHasEffect` |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_extreme pngCompressionParameterHasEffect` |
| 输入 | `sample_image.png`（640×480），`format=png`，分别设置 `pngCompression=0/6/9`（6 为 PicturesPage 默认值） |
| 期望 | 压缩档位影响输出体积；9 档应显著小于 0 档（QML 滑块的用户预期） |
| 实际 | 三档输出**字节数完全相同**：`comp0=1231349 B`、`comp6=1231349 B`、`comp9=1231349 B`，即全部按无压缩写出（640×480 ARGB 裸数据约 1,228,800 B + PNG 头开销）。用户拖动“PNG 压缩”滑块没有任何效果。 |
| 证据 | 用例 QINFO 直接测得三档大小相同；独立 Qt 6.12.1 探针（同一张图、仅 QImageWriter）：`setCompression(0..9)` 单独调用 → 923643 B（无压缩）；仅 `setQuality(1)` → 32476 B、`setQuality(50)` → 33708 B；`setCompression(9)+setQuality(1)` → 923643 B。说明 PNG 插件不支持 `setCompression()`，且调用它会覆盖/压制 `setQuality()` 的效果。 |
| 源码位置 | `src/services/ImageService.cpp:1140-1152`（PNG 分支）：1146 行 `writer.setCompression(pngComp)` 先调用（PNG 不支持该选项），1147 行 `writer.setQuality(100 - pngComp * 11)` 因而失效；UI 入口 `qml/pages/PicturesPage.qml:1250`（`pngCompression` 滑块 0–9，默认 6） |
| 影响 | 默认导出 PNG 体积约为应有的 30 倍（本机 1.23 MB vs 约 32 KB），且压缩设置对用户不可见地失效；不崩溃、不影响可读性，但明显浪费磁盘/传输体积。 |
| 是否长尾 | 否（所有 PNG 导出都会触发，PNG 是默认导出格式之一） |
| 修复优先级 | **P2**（去掉 PNG 分支上的 `setCompression()`，只保留 `setQuality()`；或改用 FFmpeg/zlib 显式控制压缩级别） |

### 缺陷 F-EXT-01（P3，长尾）：有效 12000×12000 PNG 被 Qt 默认分配上限拒绝，且错误信息误导

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `tst_image_extreme: isolatedHugeSource`（子进程场景 `huge-source`） |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_extreme isolatedHugeSource` |
| 输入 | 用 FFmpeg 生成的**有效** `12000×12000` PNG（RGB24，文件约 451 KB，解码后 ARGB32 约 576 MiB） |
| 期望 | `loadImage()` 成功；或至少以明确的“图片过大/内存不足”失败信息拒绝（不崩溃、不长时间卡死） |
| 实际 | `loadImage()` 返回 false，`lastSuccess=false`，`lastMessage = "无法解码该图片文件"`；子进程耗时约 4.9 s，峰值 RSS 仅约 55 MiB（说明解码在分配前就被拒绝）。随后 `updatePreview` 无对象可处理。 |
| 证据 | 子进程 CHILD_RESULT：`loadOk=0 generationOk=1 elapsedMs=4889 peakRssKb=55680`；错误详情：`canRead=1 declared=12000x12000 readerErr=Unable to read image data allocLimit=256MiB`。独立 Qt 探针确认：`QImageReader::allocationLimit()=256` 时读取失败，`setAllocationLimit(2048)` 后可正常读取 `12000x12000`。 |
| 源码位置 | `src/services/ImageService.cpp:96-120`（`QImageReader reader(filePath); ... img = reader.read()`，未调整 `allocationLimit`）；回退路径 `src/services/ImageService.cpp:122-135`（FFmpeg 解码到临时 PNG 后 `img.load(tmpName)`，仍受同一 256 MiB 限制，白白多花约 4.5 s）；统一失败分支 `src/services/ImageService.cpp:137-142`（只给出“无法解码该图片文件”） |
| 影响 / 判定 | 144 MP 源图属于长尾输入；当前行为“安全失败”不崩溃，但（a）合法图片无法打开；（b）错误信息误导（实际是尺寸/内存超限，不是格式损坏）；（c）FFmpeg 回退路径被浪费。建议在加载大图时设置 `QImageReader::setAllocationLimit()`（如 1–2 GiB）或预先读取 `reader.size()` 并给出“图片过大”提示；若决定维持保护策略，也应返回可理解的错误文案。 |
| 是否长尾 | **是**（12000×12000 ≈ 144 MP，常规截图/照片不会触发；但相机全景、扫描地图/海报可达到） |
| 修复优先级 | P3（不阻断普通流程；若产品定位支持超大图则升为 P2） |

---

## 3. 通过项中的观察与资源/耗时记录

> 以下均**不是失败**，用于回答“耗时与内存风险”；数值来自本机 2026-12-02 快照的一次稳定运行。

### 3.1 极端尺寸导出（隔离子进程，3 GiB AS 限制）

| 场景 | 结果 | 耗时 | 峰值 RSS / 文件 |
| --- | --- | --- | --- |
| 100000×100000 PNG 导出 | 优雅失败：`lastSuccess=false`，`lastMessage="Image is empty"`，无崩溃 | 约 57 ms | 峰值 RSS ≈ 57 MiB |
| 16384×16384 PNG 导出（`scaleAlgo=neighbor`, pngCompression=1；UI 允许的最大宽高） | 成功，文件可读（用 `QImageReader::size()` 头部验证） | 约 4.6–5.0 s | 输出文件 **1,075,454,245 B ≈ 1.00 GiB**；峰值 RSS ≈ **1.05–1.10 GiB** |
| 12000×12000 有效 PNG 加载 | 失败（见 F-EXT-01） | 约 4.9 s（含 FFmpeg 回退解码） | 峰值 RSS ≈ 55 MiB |

**内存风险提示**：`PicturesPage` 的宽/高 `IntValidator` 允许到 16384（`qml/pages/PicturesPage.qml:1461,1476`），因此普通用户可触发 1 GiB 级内存分配 + 1 GiB 级 PNG 文件；本次机器（约 4 GiB 可用）可完成，但低内存设备/磁盘空间不足时存在 OOM 或写盘失败风险，`ImageService` 没有像素数上限或磁盘空间预检。100000×100000 的失败信息 `"Image is empty"` 为 Qt 英文原文，未本地化。

### 3.2 极端参数（进程内，均为快速成功）

| 场景 | 结果 |
| --- | --- |
| crop 负数/越界/0 宽高/0.001 比例 | 全部夹取为 1×1，预览与 PNG 导出一致可读 |
| 目标尺寸 0/0 | 保持 640×480 |
| 目标尺寸 1×0 / 0×1 | 1×1（约 66–73 ms） |
| 目标尺寸 100000×1 / 1×100000 | 可读，约 169 ms / 83 ms |
| 目标尺寸 16384×1 | 可读，约 147 ms |
| 目标尺寸 −5×−5 | 视为不缩放，640×480 |
| rotate 45° | 793×792，约 14–18 ms；预览/导出无异常 |
| rotate 360° / −90° | 640×480 / 480×640，约 5 ms |
| rotate 1e9° | 584×715，约 8 ms（无崩溃；未做角度归一化，长尾但无实际影响） |
| cornerRadius 100/200/1000 | 内部夹取 50%，四角 alpha=0、中心不透明；−50 为 no-op |
| blur/sharpen/vignette/tint/brightness 等 1000 | 夹取后导出 320×240，约 0.32–0.35 s |
| alphaFillMode 非法 / 颜色非法 / `#00000000` | JPG 输出始终可读且不透明（无效颜色回退白色），无崩溃 |
| ICO `{16,256}` | 2 帧，尺寸正确 |
| ICO `{512}` / `{0,-5,1000}` / `{}` | **静默回退为 6 个默认尺寸**（16/32/48/64/128/256），不报错；`tst_image_service` 的契约按当前实现（默认尺寸）通过，属长尾行为观察 |
| ICO `{32,32,32}` | 去重为 1 帧 |
| GIF colors 0/2/256 | 全部成功（0/2 夹取为 4 色），可读 64×48 |
| GIF loop −1/0/5/1000/70000（静态单帧） | 全部成功可读；**静态 GIF 忽略 `gifLoop`**（输出 loop 恒为 0），动图导出则正确写入 loop（task-2 已验证 loop=2），单帧场景无视觉影响，仅记录 |
| GIF 非法 dither / 非法 statsMode | 明确失败，`lastSuccess=false`、`lastMessage` 非空，无崩溃 |
| 动图 GIF 1×1 + colors 2 + loop −1 + bayerScale 1000 | 成功，多帧、1×1、loop=0 |
| 动图 WebP 1×1 | 成功可读（libwebp_anim） |
| GIF 帧延时 0（0x0000） | 载入 10 帧；0 ms 被夹取为 80 ms，`currentFrame` 正常推进 |
| GIF 帧延时 0xFFFF（按有符号即 −1） | 载入 10 帧、`animPlaying=true`；动图导出成功（约 0.53 s），无除零/崩溃；注意无上限夹取，输出每帧时长可达约 655 s（长尾风险，非缺陷） |
| JPG quality 0/100 | 451 B / 1436 B，均 64×48 可读（quality=0 夹取为 1） |
| WebP quality 0/100 | 212 B / 1276 B，均 64×48 可读 |
| PNG quality 0/100 | 均 12437 B（PNG 的 quality 语义见 F-EXT-02；实际全部无压缩） |
| PNG pngCompression 0/6/9（64×48） | 均 12437 B；640×480 复测均 **1,231,349 B**（见 F-EXT-02，失败） |
| AVIF speed 0/10 | 32×24 均成功可读，约 122 ms / 108 ms（10 夹取为 8） |

### 3.3 损坏 / 异常输入（均为快速失败或被容错读取，无卡死）

| 输入 | 结果 | 耗时 |
| --- | --- | --- |
| 空 PNG / 空 GIF | `loadImage=false`，`lastSuccess=false`，`lastMessage="无法解码该图片文件"` | 39–56 ms |
| 垃圾文本 .png / .gif | 同上 | 39–41 ms |
| 截断 PNG（前 512 B） | false + 错误信息 | 37 ms |
| 截断 JPEG（前 500 B） | **Qt 容错解码成功**（`loadImage=true`，640×480，stderr 有 `Corrupt JPEG data` 警告，`lastMessage` 为空） | 0 ms |
| 截断 WebP（前 400 B） | false + 错误信息 | 38 ms |
| 仅 GIF 文件头（10 B） | false + 错误信息 | 44 ms |
| PNG 改名 .jpg | 按内容识别成功（640×480） | 2 ms |
| PNG 改名 .mp4 | 扩展名过滤：false + “仅支持图片格式…” | 0 ms |
| 合法 SVG | Qt SVG 插件成功加载 | 0 ms |
| 单帧 GIF | `frameCount=1`、`isAnimated=false`、`animPlaying=false`；`setCurrentFrame(5)` 安全夹取为 0；静态 GIF 导出成功 | 81–140 ms |
| 3000×3000 头部正常但 IDAT 损坏的 PNG | 快速失败 + 错误信息（未分配大画布） | 123 ms |
| 失败后继续 `updatePreview`（亮度/旋转/圆角） | 安全 no-op，无崩溃 | — |

### 3.4 全参数叠加

- 源图 320×240（透明背景 + 不透明蓝块 + 半透明红块），同时开启：crop 10%、global 抠图（红色键色）+ Keep 笔刷、亮度/对比度/饱和度/色相、warm 滤镜、模糊/锐化/色调/暗角、40% 圆角、45° 旋转、水平翻转、JPG/PNG/GIF/ICO 参数。
- 预览耗时约 19 ms，峰值 RSS 约 110–112 MiB（基线 54 MiB）。
- PNG 120×120 可读、外接矩形四角 alpha=0；JPG 四角被填充为指定绿色（R>180 且 R<90 判据通过）；GIF 保留透明；ICO `{32,256}` 256 帧角 alpha=0。
- 极端叠加（负 crop + 720° 旋转 + blur 1000 + 圆角 1000 + 1×1 输出）成功，1×1 可读，无崩溃。

---

## 4. 覆盖盲区

- **NaN / ±Inf 数值参数**：未注入 `cropX=NaN`、`rotateDeg=Inf` 等，因为代码中多处 `static_cast<int>`/`qRound` 对 NaN/Inf 属未定义行为，测试进程内执行有崩溃风险；若要覆盖，应另开隔离子进程并用 `-ffast-math` 之外的构建。
- **真实解压炸弹**：仅测了 3000×3000 头部+损坏 IDAT；未构造“合法 IHDR 巨大 + 合法压缩流”的 PNG/WebP 炸弹（可能触发 GB 级分配）。12000×12000 有效图仅在带 RLIMIT 的子进程验证，且受 Qt 256 MiB 上限提前拦截。
- **帧数上限**：未构造 >240 帧 GIF/WebP（`loadImage` 内部上限 240）或超长动画内存测试。
- **Windows**：3 个 `isolated*` 用例依赖 bash + `ulimit`，Windows 上自动 QSKIP；Windows 的极端内存行为未验证。
- **写入磁盘/权限**：只测了 `/dev/full`（Linux）、超长文件名、空路径；未测只读目录、磁盘写满、配额。
- **ICO >256 语义**：`{512}` 静默回退默认尺寸属实现行为，未与产品预期对齐。
- **静态 GIF loop**：未作为缺陷上报（单帧 GIF 的 loop 无视觉意义），仅记录。
- **UI 可达性**：所有极端值通过 C++ API 注入；未用 GUI 自动化验证 QML 端输入校验（宽高 16384、ICO 16–256、gifLoop 输入框范围等只做了源码核对）。
- **并发**：未测多线程同时导出/加载同一 ImageService 实例。

---

## 5. 运行方式

```bash
cd /media/Coding/FFChan

# 构建
tools/test/build_tests.sh --target tst_image_extreme

# 通过 CTest 运行（自动设置 offscreen / fixtures）
tools/test/run_test.sh 'tst_image_extreme'

# 直接运行：全部用例
QT_QPA_PLATFORM=offscreen \
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
./build-tests/tests/tst_image_extreme -v1

# 单独复现两个失败用例
QT_QPA_PLATFORM=offscreen \
./build-tests/tests/tst_image_extreme pngCompressionParameterHasEffect isolatedHugeSource

# 查看内存隔离场景的原始子进程输出
QT_QPA_PLATFORM=offscreen \
./build-tests/tests/tst_image_extreme isolatedMegaSizeExport isolatedUIMaxExport isolatedHugeSource -v1
```

本环境基线（连续两次一致）：

```
tst_image_extreme: 42 passed, 2 failed, 1 skipped, 0 blacklisted   (~16–26 s，受机器负载影响)
```

> 说明：`childScenario` 在常规进程内固定 QSKIP；两个失败用例分别是 F-EXT-02（`pngCompressionParameterHasEffect`）与 F-EXT-01（`isolatedHugeSource`）。
