# ImageService / DocumentService 测试报告（task-2）

- 任务：为 `src/services/ImageService.{h,cpp}` 与 `src/services/DocumentService.{h,cpp}` 编写 Qt Test，并记录发现的问题。
- 测试文件：
  - `tests/unit/tst_image_service.cpp`（69 通过 / 3 失败 / 0 跳过）
  - `tests/unit/tst_document_service.cpp`（30 通过 / 6 失败 / 1 跳过）
- 失败用例 9 个，归并为 **5 个缺陷**：P2 × 3、P3 × 2；**无 P0 / P1**。
- 两个测试连续运行两次，通过/失败集合完全一致，可重复。
- 本报告只记录问题，**未修改任何 `src/`、`qml/`、`CMakeLists.txt`、`Makefile`、`.vscode/` 文件**。

---

## 1. 概述 / 环境

| 项目 | 值 |
| --- | --- |
| 仓库 | `/media/Coding/FFChan`（Qt6 / C++23） |
| Qt | 6.12.1（x86_64, shared, release build by GCC 16.2.1） |
| Qt 模块 | Quick / QuickControls2 / Widgets / Multimedia / **Qt6::Pdf 可用**（`FFCHAN_HAS_QT_PDF=1`） |
| FFmpeg | n9.1，位于 `/usr/bin/ffmpeg`；libaom-av1 / libwebp / libwebp_anim / gif / mjpeg / jpeg2000 / tiff / targa / qoi / exr / hdr 编码器齐全 |
| 图像插件 | Qt 自带 png/jpg/gif/bmp/ico/ppm/webp/tiff/tga 等；KDE 插件额外提供 avif/exr/hdr/jp2/qoi 等读取 |
| 外部文档引擎 | `pandoc = /usr/bin/pandoc`；**无 LibreOffice**（`hasLibreOffice() == false`） |
| PDF 渲染 | `hasPdfRender() == true`（Qt6::Pdf 原生渲染） |
| 平台 | `QT_QPA_PLATFORM=offscreen`（ctest 已设置；手动运行需自行设置） |
| fixtures | `build-tests/test-fixtures`（`sample_image*.png/jpg/webp`、`sample_anim.gif/webp`、`sample.md/html/csv/txt` 等） |
| 构建方式 | `tools/test/build_tests.sh` → `build-tests/`，Debug + ccache + Ninja |
| 运行方式 | `tools/test/run_test.sh 'tst_(image|document)_service'` |

> 说明：Pandoc 存在，但 `convertDocument()` 始终先走原生路径；本报告中的原生转换用例均验证了引擎字段仍为 `Native`，因此 Pandoc 不会掩盖原生路径问题。

### 测试文件覆盖范围

- `tst_image_service`：多格式加载（png/jpg/webp/半透明 png/1920 大图）、GIF/WebP 动图多帧与播放状态、裁剪/旋转/翻转/缩放算法、亮度/对比度/饱和度/色相、7 种滤镜、模糊/锐化/色调/暗角、圆角、区域框与笔刷抠图（含原 alpha 回归）、取色边界、`ImagePreviewProvider`、png/jpg/webp/avif/gif/bmp/tiff/tga/ppm/jp2/qoi/exr/hdr/ico 导出、GIF 调色板/抖动参数、ICO 多尺寸与默认尺寸、动图 GIF/WebP 导出、指定帧静态导出、导出失败路径与含空格/中文路径。
- `tst_document_service`：引擎探测、格式列表、`compatibleTargets` 矩阵与不变量、`isImageTarget`、`suggestOutputPath`、`readTextPreview`、md/html/txt/csv/json/yaml 原生互转、CSV 引号/换行、ZipMini 生成的 docx、xlsx 往返、PDF 生成→逐页导图/长图/文本抽取/HTML/docx、失败路径。

---

## 2. 失败用例表

复现命令统一先构建（一次即可）：

```bash
cd /media/Coding/FFChan
tools/test/build_tests.sh --target tst_image_service tst_document_service
```

之后单测可用（ctest 会自动带 offscreen/fixtures 环境；直接跑二进制时按下面显式设置）：

```bash
QT_QPA_PLATFORM=offscreen \
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
./build-tests/tests/tst_image_service <用例名>

QT_QPA_PLATFORM=offscreen \
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
./build-tests/tests/tst_document_service <用例名>
```

### 缺陷 F-01（P3）：`ImageService::loadImage()` 输入路径不存在时返回 false，但 `lastSuccess` 仍为 true、`lastMessage` 为空

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `tst_image_service: loadImage_missingFile_failsWithStatus` |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_service loadImage_missingFile_failsWithStatus` |
| 期望 | 与其它失败路径一致：`lastSuccess == false` 且 `lastMessage` 说明原因（QML 错误横幅据此显示） |
| 实际 | `loadImage()` 返回 false，但 `lastSuccess` 仍为 true、`lastMessage` 保持空字符串；也未发射 `statusChanged` |
| 证据 | 断言输出：`'!svc.lastSuccess()' returned FALSE. (loadImage(不存在的路径) 返回 false 但 lastSuccess 仍为 true)` |
| 源码位置 | `src/services/ImageService.cpp:77-79`（`filePath.isEmpty() || !QFileInfo::exists()` 直接 `return false`，未走 137-142 的错误状态设置分支） |
| 影响 | `qml/pages/PicturesPage.qml:489` 的错误横幅仅在 `!lastSuccess && lastMessage.length > 0` 时显示；该失败被静默吞掉 |

### 缺陷 F-02（P2）：动图加载失败后 `animPlaying` 保持 true，动画状态自相矛盾

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `tst_image_service: loadImage_failedReloadResetsAnimationState` |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_service loadImage_failedReloadResetsAnimationState` |
| 步骤 | 先加载 `sample_anim.gif`（`animPlaying == true`），再加载一个损坏的 png |
| 期望 | 解码失败后不存在可播放帧，`animPlaying` 应为 false（或完全回滚到上一张图的完整状态） |
| 实际 | `lastSuccess == false`、`lastMessage` 有值，但 `animPlaying` 仍为 true；与此同时 `m_animPreviewFrames` 已被清空、定时器已停止 |
| 证据 | 断言输出：`'!svc.animPlaying()' returned FALSE. (加载失败后 animPlaying 仍为 true（旧动图帧已被清空，状态自相矛盾）)` |
| 源码位置 | `src/services/ImageService.cpp:89-94`（加载前清空帧/停表）→ `src/services/ImageService.cpp:137-142`（失败直接 return，未复位 `m_animPlaying`）；`m_animPlaying` 只在成功分支 `src/services/ImageService.cpp:160` 赋值；`src/services/ImageService.h:46` 暴露该属性 |
| 影响 | QML 动画控制按钮读取 `imageService.animPlaying`（`qml/pages/PicturesPage.qml:1139-1140`），此时显示“暂停”图标；而 `setAnimPlaying()` 在 `m_animPreviewFrames.size() <= 1` 时直接返回（`src/services/ImageService.cpp:219`），按钮点击无效，状态会一直卡在 true，且 `currentFrame` 可能大于新的 `frameCount()-1`，帧滑块数值越界 |

### 缺陷 F-03（P3）：`jpgProgressive=true` 与 `jpgSubsampling=444/422` 同时使用时，渐进式参数被静默忽略

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `tst_image_service: export_jpg_progressiveWith444_keepsProgressive` |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_service export_jpg_progressiveWith444_keepsProgressive` |
| 期望 | 导出文件为渐进式 JPEG（SOF2 / `0xC2`），且保持 4:4:4 采样 |
| 实际 | 文件为基线 JPEG（SOF0 / `0xC0`）；4:4:4 采样仍正确（各分量 sampling 相同）。即 `jpgProgressive` 只在 `jpgSubsampling == "420"` 时生效，其余组合走 FFmpeg 路径且未追加任何 progressive 参数 |
| 证据 | 断言输出：`progressive=true + jpgSubsampling=444 时输出不是渐进式 JPEG（SOF 标记 0xc0）`；用 90 质量、4:4:4 导出的 JPEG 用自写 SOF 解析器验证 marker=0xC0 |
| 源码位置 | `src/services/ImageService.cpp:1199-1216`；关键条件 `src/services/ImageService.cpp:1202`（`if (progressive && sub == "420")`），1202-1211 只在 4:2:0 时使用 `QImageWriter::setProgressiveScanWrite`；4:4:4 / 4:2:2 落到 1212-1216 的 FFmpeg 分支，未传 `-flags +ilme+ildct`/progressive 相关参数 |
| 影响 | UI 中“4:4:4 + 渐进式”组合导出结果实际为 baseline，参数与结果不一致（不影响可读性，故 P3） |

### 缺陷 F-04（P2）：`DocumentService::compatibleTargets()` 漏列 5 个已有原生实现的转换目标，UI 无法选择

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `compatibleTargets_advertisesNativeTargets` 的 5 个数据行（xlsx->md、xlsx->txt、xlsx->yaml、csv->docx、pdf->md） |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_document_service compatibleTargets_advertisesNativeTargets`（或加数据标签，如 `compatibleTargets_advertisesNativeTargets:xlsx->md`） |
| 期望 | `tryNativeConvert()` 能完成的转换对，必须出现在 `compatibleTargets()` 返回列表中（该列表直接填充 DocumentsPage 的目标格式下拉框） |
| 实际 | 5 个原生可用的转换目标被遗漏：`.xlsx -> .md`、`.xlsx -> .txt`、`.xlsx -> .yaml`、`.csv -> .docx`、`.pdf -> .md` |
| 证据 | 5 条断言失败，例如 `'targets.contains(targetExt)' returned FALSE. (.xlsx -> .md 有原生实现，但 compatibleTargets() 未列出 md)`；对照：`tst_document_service` 的 `native_csv`/`native_xlsxRoundTrip`/`pdf_pipeline` 已实际验证这些转换可成功（引擎 `Native`） |
| 源码位置 | 目标矩阵：`src/services/DocumentService.cpp:607-609`（xlsx 列表缺 md/txt/yaml）、`src/services/DocumentService.cpp:613-615`（csv 列表缺 docx）、`src/services/DocumentService.cpp:623-625`（pdf 列表缺 md）。原生实现：`src/services/DocumentService.cpp:763-802`（csv 分支，766 行含 docx；773 行 md；782-799 行 yaml）、`src/services/DocumentService.cpp:910-941`（xlsx 分支，914 行 txt/tsv、915 行 md、923-938 行 yaml/json）、`src/services/DocumentService.cpp:943-958`（pdf 分支，945 行含 md） |
| 影响 | `qml/pages/DocumentsPage.qml:41` 用 `compatibleTargets(path)` 生成目标格式列表，用户选择 xlsx/csv/pdf 输入时看不到上述已有能力；`convertDocument()` 手动传入这些输出扩展名其实可以成功 |

### 缺陷 F-05（P2）：多页 PDF 的文本抽取被拆成“逐字符一行”，`pdf -> txt/md/docx/html` 输出不可读

| 项目 | 内容 |
| --- | --- |
| 失败用例 | `tst_document_service: pdf_textExtractionKeepsWordsTogether` |
| 复现命令 | `QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_document_service pdf_textExtractionKeepsWordsTogether` |
| 步骤 | 用 120 行文本经 `convertDocument(txt, pdf)` 生成 3 页 PDF，再 `convertDocument(pdf, txt)` |
| 期望 | 每页文本应保留词/行结构，输出可读（如 `Line 0 FFChan extraction probe text`） |
| 实际 | 3 页中第 1、2 页每个字符后都有换行：输出 7313 字符/3547 行，其中 3541 行只含单个字符；样例开头 `L\ni\nn\ne\n0\nF\nF\nC\nh\na\nn...`（最后一页反而正常，问题集中在多页 PDF 的前几页） |
| 证据 | 断言输出：`pdf -> txt 提取结果被拆成逐字符行：3547 行中有 3541 行只含单个字符...`；独立探针确认 `QPdfDocument::getAllText(0/1)` 对多页 PDF 逐字符换行，而单页 PDF 与系统自带多页 PDF 抽取正常（`pdftotext` 也可正常抽取） |
| 源码位置 | `src/services/DocumentService.cpp:944-958`（在 Qt6::Pdf 分支把 `pdf.getAllText(i).text()` 原样拼接写入，未做行合并/清洗）；PDF 生成端 `src/services/DocumentService.cpp:194-201` / `renderTextDocToPdf` 使用 `QTextDocument::print(QPdfWriter)` |
| 影响 | 同一缺陷污染 `pdf -> txt/md/docx/html` 四条原生转换路径（测试中这四条路径均以“去除换行后仍包含原文”方式确认内容存在，说明是换行拆分而非丢失；PDF 文本仅在第 1、2 页被拆行）。对用户而言，FFChan 生成的 PDF 再转回文本时内容不可读 |

### 失败用例与缺陷映射

| 用例 ID | 测试用例 | 缺陷 | 级别 |
| --- | --- | --- | --- |
| F-01 | `loadImage_missingFile_failsWithStatus` | 状态未上报 | P3 |
| F-02 | `loadImage_failedReloadResetsAnimationState` | 动图状态未复位 | P2 |
| F-03 | `export_jpg_progressiveWith444_keepsProgressive` | progressive 参数被忽略 | P3 |
| F-04a | `compatibleTargets_advertisesNativeTargets:xlsx->md` | 目标矩阵漏项 | P2 |
| F-04b | `compatibleTargets_advertisesNativeTargets:xlsx->txt` | 目标矩阵漏项 | P2 |
| F-04c | `compatibleTargets_advertisesNativeTargets:xlsx->yaml` | 目标矩阵漏项 | P2 |
| F-04d | `compatibleTargets_advertisesNativeTargets:csv->docx` | 目标矩阵漏项 | P2 |
| F-04e | `compatibleTargets_advertisesNativeTargets:pdf->md` | 目标矩阵漏项 | P2 |
| F-05 | `pdf_textExtractionKeepsWordsTogether` | PDF 文本抽取拆行 | P2 |

> 本次未发现 P0（崩溃/数据丢失）或 P1。重点回归项均通过：抠图保留原图 alpha（透明区域不被涂黑/不透明）、动图多帧、ICO 多尺寸、GIF 参数生效、导出失败时 `lastSuccess=false` 且不崩溃、DocumentService 原生转换输出非空且可被对应读取器验证。

---

## 3. 重点回归结论（通过项）

- **抠图 alpha**：全透明背景 + 不透明/半透明前景图，`global` 键色抠图后原透明像素 alpha 恒为 0；`Keep` 笔刷恢复的是 `origAlpha`（半透明前景恢复为 128 而非 255，RGB 保持蓝色）；透明区域上画 Keep 笔刷不会变得不透明；导出 PNG 后 alpha 仍正确（`matting_keepsTransparentPixelsTransparent` / `matting_keepStrokeRestoresOriginalAlpha` / `matting_keepStrokeNeverTouchesTransparentPixels` / `matting_exportKeepsAlpha` 全部通过）。
- **动图多帧**：GIF 10 帧、WebP 10 帧；播放索引推进、暂停、`setCurrentFrame` 越界夹取、指定帧静态导出均通过（`export_selectedFrameStatic` 像素级比对）。
- **ICO 多尺寸**：`{16,32,48,64,128,256}` 写出 6 个 PNG 负载帧，头字段/偏移/尺寸正确；256 以 0 存储；默认尺寸 6 个；非法尺寸 `{8,512,16,16}` 过滤为 1 个；导出后能被 `loadImage()` 重新读取。
- **GIF 参数**：`gifMaxColors`、`gifDither` 不同取值产生不同像素输出；动图 `-loop 2` 在 Netscape 扩展中确为 2。
- **导出失败路径**：未加载、空输出路径、输出路径是目录、父目录不存在、未知格式 `.xyz`、不可写扩展 `.heic` 均返回 false、`lastSuccess=false`、`lastMessage` 非空且无崩溃；含空格/中文路径可正常导出。
- **DocumentService 原生转换**：md/html/txt/csv/json/yaml 之间互转输出非空，并分别用 `<h1>/<table>`、`QJsonDocument`、`%PDF`、`PK\\x03\\x04`、反向转换等方式二次验证；CSV 引号内逗号/换行可正确往返；ZipMini 生成的最小 docx 可被原生解析；xlsx→csv/json/md/html/xlsx 往返内容一致；PDF→PNG 长图尺寸与逐页尺寸精确匹配（含 `_p01` 分页命名）。

---

## 4. 覆盖盲区

### ImageService

- **HEIC/HEIF 写入**：环境有 HEIF 读取插件但 FFmpeg 无 HEIF 编码器，仅覆盖“不支持时失败且不崩溃”，未验证成功路径。
- **AVIF 10-bit**：只测了 8-bit；`avifBitDepth=10` 未覆盖。
- **抠图算法**：覆盖了 `global`、区域框、Keep/Remove 笔刷与智能扩散；未单独验证 `flood` / `ppt` 的边界颜色采样（`autoBorderColor`）与 `showPptOverlay` 品红预览着色。
- **EXR/HDR/JP2 像素正确性**：只验证文件非空、QImageReader 可读、尺寸正确；未做位深/色彩空间/无损性比对。
- **GIF 帧延时与播放时序**：只验证帧索引推进与暂停后不再变化，未验证每帧 `nextImageDelay` 与实际定时器间隔的毫秒级一致性。
- **JPEG quality→qscale 映射**：只验证高质量文件大于低质量文件，未验证具体映射值。
- **PNG compression 效果**：只验证可读，未比较不同压缩级别的文件大小。
- **TGA RLE**：Qt 自带 TGA 插件不支持 RLE 压缩的 TGA，无法用 `QImageReader` 验证默认 RLE 输出；改用 ffprobe 验证文件有效，并验证 `loadImage()` 可通过 FFmpeg 回退重新导入。若希望 Qt 可直接读取，需在导出默认值/插件层面处理（本次只记录，不修）。
- **超大图/内存边界**：只测 1920×1080；未测 8K/超大动图/帧数上限 240。
- **多线程/并发导出**：未覆盖。

### DocumentService

- **LibreOffice 路径**：环境未安装 LibreOffice，`tryLibreOfficeConvert()` 的所有回退分支未执行；`.doc/.ppt/.xls` 二进制格式无 fixtures，未测。
- **Pandoc-only 转换**：Pandoc 存在但原生路径优先，`md→odt/epub/rst/tex/org/adoc` 等仅由 Pandoc/LibreOffice 支持的转换未做端到端验证。
- **xlsx sharedStrings**：本项目的 xlsx 写入器使用 inlineStr，`extractXlsxToRows()` 的 `sharedStrings.xml` 分支未被覆盖（需要外部生成带共享字符串表的 xlsx fixture）。
- **复杂 OOXML/ODF**：未覆盖带表格、样式、图片、多 sheet、pptx/odp/odt 的解析。
- **PDF 边界**：未覆盖加密/损坏 PDF、PDF 内嵌图片、多页 PDF 逐页导出 JPG/WebP 的命名与数量、`stitchLongImage=false` 时单页 PDF 的命名约定。
- **`hasPdfRender() == false`**：本环境 Qt6::Pdf 可用，对应测试 `pdf_renderUnavailable` 自动 QSKIP；未在只有 pdftoppm 或两者都缺失的环境验证。
- **超长/二进制文本预览**：`readTextPreview()` 只测了 md/csv 与截断；RTF/XML/HTML 编码（GBK/BOM）未测。
- **引擎变更信号**：只验证相同结果不重复发射；未模拟安装/移除引擎后的 `enginesChanged`。

---

## 5. 运行方式

```bash
cd /media/Coding/FFChan

# 1) 构建（带跨进程锁，可与其他 agent 串行复用 ccache）
tools/test/build_tests.sh --target tst_image_service tst_document_service

# 2) 通过 CTest 运行两个测试（自动设置 offscreen、fixtures、ffmpeg 环境）
tools/test/run_test.sh 'tst_(image|document)_service'

# 3) 直接运行单个二进制（需要显式设置环境）
QT_QPA_PLATFORM=offscreen \
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
./build-tests/tests/tst_image_service -v1

QT_QPA_PLATFORM=offscreen \
FFCHAN_TEST_FIXTURES=$PWD/build-tests/test-fixtures \
./build-tests/tests/tst_document_service -v1

# 4) 只跑本报告中的失败用例
QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_service \
  loadImage_missingFile_failsWithStatus \
  loadImage_failedReloadResetsAnimationState \
  export_jpg_progressiveWith444_keepsProgressive

QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_document_service \
  compatibleTargets_advertisesNativeTargets \
  pdf_textExtractionKeepsWordsTogether
```

预期结果（本环境基线，稳定可复现）：

```
tst_image_service:    69 passed, 3 failed, 0 skipped   (~7.3 s)
tst_document_service: 30 passed, 6 failed, 1 skipped   (~0.6 s)
```


---

## 6. 追加：task-6 极端参数 / 损坏输入（2026-12-02 快照）

task-6 新增 `tests/unit/tst_image_extreme.cpp`，报告见 **`.agents/findings-image-extreme.md`**。摘要：

- 新增失败 2 个：
  - **P2**：`pngCompression` 滑块完全无效，所有 PNG 均按无压缩写出（640×480 实测 1,231,349 B，QML 默认 comp6 与 comp0/comp9 完全一致；Qt 探针 `setQuality(1)` 仅 32 KB）。源码：`src/services/ImageService.cpp:1140-1152`（1146 行 `setCompression` 对 PNG 无效并压制了 1147 行 `setQuality`）。
  - **P3（长尾）**：有效 `12000×12000` PNG 被 Qt 默认 `QImageReader::allocationLimit()=256 MiB` 拒绝，报“无法解码该图片文件”（实际为尺寸/内存超限），且 FFmpeg 回退白跑约 4.5 s。
- 复现：`QT_QPA_PLATFORM=offscreen ./build-tests/tests/tst_image_extreme pngCompressionParameterHasEffect isolatedHugeSource`
- 源码：PNG 压缩 `src/services/ImageService.cpp:1140-1152`；大图加载 `src/services/ImageService.cpp:96-120`、`122-135`、`137-142`。
- 极端导出、损坏输入、全参数叠加均通过：crop 负数/越界、1×1 与 100000×1 尺寸、45°/360°/−90° 旋转、100% 圆角、blur/filters 1000、ICO 16/256/512/重复/空、GIF colors/loop/delay 0/0xFFFF、JPG/WebP/PNG quality 0/100、AVIF speed 0/10、空/截断/伪扩展名/SVG/单帧 GIF、抠图+裁剪+旋转+滤镜+格式参数叠加。
- 内存风险已量化：16384×16384（UI 允许上限）导出成功但输出约 1.00 GiB、峰值 RSS≈1.05 GiB、耗时约 4.6 s；100000×100000 导出在 3 GiB RLIMIT 下优雅失败、无崩溃；12000×12000 有效 PNG 加载失败（上述 P3）。
- 快照：`ImageService.cpp` md5 `771a99f3a73483427996b19760d81c0f`，HEAD `b22795a`；工作树有用户并发编辑，本任务未修改 `src/`、`qml/`，未回滚任何用户改动。
- 基线：`tst_image_extreme` 42 passed / 2 failed / 1 skipped（skip 为隔离子进程专用槽 `childScenario`；两个失败为上述 P2/P3）。
