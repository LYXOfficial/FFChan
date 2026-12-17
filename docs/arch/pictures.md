# 图片工坊（pictures + image）

> **职责**：图片的预览、编辑（裁剪与旋转 / 抠图 / 滤镜 / 调色）、批量处理、格式转换与导出，含动图与超大图两条特殊管线。
> **什么时候读**：改图片编辑参数、预览、导出、大图「仅转换」模式、裁剪框旋转或抠图交互时。
> **代码入口**：页面状态与选项拼装在 `qml/pages/PicturesPage.qml`，标签页在 `qml/pages/pictures/`，处理与导出实现在 `src/services/image/`；门面 `src/services/ImageService.cpp` 只做转发。
> **权威说明**：用户行为见 [MANUAL.md](../../MANUAL.md)。

## 1. 它在整体里的位置

- 调用方：`qml/MainWindow.qml` 的图片标签页；拖入路由 `qml/components/MainWindowDropRouter.qml`（图片优先于代码/文档/媒体）。
- 输入：本地图片路径（单张，或批量列表）。输出：目标格式文件，统一经任务队列落盘。
- 相邻模块：普通图的处理在进程内用 `QImage` 完成，导出经 `TaskQueueManager` 的工作线程写盘（见 [queue.md](queue.md)）；超大图导出转交 FFmpeg 子进程；编码能力依赖 FFmpeg（见 [media.md](media.md)）。

普通图数据流（进程内）：

1. `loadInputFile()` → `QImageReader` 解码整图（含 GIF/WebP 全部帧）。
2. `buildOptions()` 把页面状态拼成一个 `QVariantMap`。
3. `ImageService::updatePreview()` → `processImage()` 逐项处理 → QML 预览刷新。
4. 导出 → `enqueueImageTask()` → 队列线程用 Qt 图像写入器保存。

超大图数据流（>144 MP，只转换）：解码时只保留 ≤640 px 预览，UI 只允许改格式/尺寸/整图 90° 旋转与翻转；导出走 `largeExportArguments()` + `enqueueImageFfmpegTask()`，由 FFmpeg 子进程重读原文件。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 页面状态、选项拼装、预览调度 | `qml/pages/PicturesPage.qml`、`qml/pages/pictures/PicturesOptions.js` |
| 标签页顺序与禁用逻辑 | `qml/pages/pictures/PicturesInspector.qml` |
| 解码与动图帧 | `src/services/image/ImageDecode.cpp` |
| 处理流水线（裁剪/旋转/滤镜/调色） | `src/services/image/ImagePipeline.cpp`、`ImageTransform.cpp`、`ImageAdjustments.cpp` |
| EXIF 读取、编辑与无损写回 | `src/services/image/ImageExif.cpp`、`ImageExif.h`、`qml/pages/pictures/PicturesTabExif.qml` |
| 抠图与笔刷 | `src/services/image/ImageMatting.cpp`、`ImageMattingBrush.cpp` |
| 大图判定与预算 | `src/services/image/ImageInternal.cpp`（`maxEditablePixels()` / `maxSourcePixels()`） |
| 普通导出与格式写入 | `src/services/image/ImageExport.cpp`、`ImageResize.cpp`、`ImageIco.cpp`、`ImageHeic.cpp` |
| 大图 FFmpeg 参数 | `src/services/image/ImageExportPlan.cpp`（`largeExportArguments()`） |
| 导出/预览命令文本 | `qml/pages/pictures/PicturesOptions.js`、`ImageExportPlan.cpp` |

## 3. 关键设计

### 3.1 动图与各格式细分参数

- 多帧读取靠 `QImageReader`：GIF / WebP 动图可逐帧预览（逐帧滑块），导出可切换「动态多帧 / 静态单帧」。
- 帧有内存预算（`animFrameBudgetBytes()`，`FFCHAN_ANIM_FRAME_BUDGET_MB` 是测试钩子）；超预算时截断帧并以 `framesTruncated` 告知 UI，不会把整个动图无限装进内存。
- 每种格式的编码参数都暴露到 QML，`buildOptions()` 只负责搬运：
  - GIF：调色板策略、最大颜色数、抖动算法、Bayer 强度、透明保留、循环次数。
  - PNG：位深与压缩级别。WebP：无损开关与编码力度。JPG：色度抽样与渐进式。
  - AVIF：速度与色深。HEIC：编码预设与色深（`libx265` 编码 + 内置 ISO BMFF 静图封装，单边 > 2048 px 自动分块为 `grid` 瓦片以兼容 Apple 10-bit 解码，支持 Alpha / `clap` 奇像素裁剪 / EXIF·ICC·XMP，无 `libx265` 时回退 `heif-enc` / Qt 写入器）。TIFF / TGA / JP2 / EXR / ICO 各有对应编码项。
- 新增格式参数要同时改三处：QML 控件 → `PicturesOptions.js` 的 `buildOptions()` → 对应写入器（普通导出）或 `largeExportArguments()`（大图）。只改 QML 会出现「界面能点但导出不生效」。

### 3.2 超大图「仅转换」模式（>144 MP）

- 阈值：可编辑上限 144 MP，绝对上限 400 MP。`maxSourcePixels()` / `maxEditablePixels()` 读 `FFCHAN_MAX_SOURCE_PIXELS` / `FFCHAN_MAX_EDITABLE_PIXELS` 环境变量覆盖，专供测试用小图覆盖两条分支。
- 超过绝对上限：加载直接失败并给出「超过 N 万像素」提示，不做任何解码。
- 超过可编辑上限：`ImageService::largeSource = true`，`decodeLargePreview()` 只解 ≤640 px 预览（`QImageReader` 缩放解码，失败回退 FFmpeg）；**全分辨率位图绝不在本进程里落地**。
- UI 上禁用裁剪/旋转、抠图、滤镜、调色四个标签页，并强制回到第 0 个标签页；`buildOptions()` 同时清空这些编辑参数（裁剪、抠图与笔刷、圆角、滤镜、色彩、动图导出）。
- 大图仍允许：格式、输出尺寸、整图 ±90°/180° 旋转与水平/垂直翻转（格式卡片里的快捷按钮）。这些操作 FFmpeg 能直接处理，所以预览层只对 ≤640 px 预览做同样的四分之一转/翻转。
- 导出：`TaskQueueManager::enqueueImageFfmpegTask()` 起真实 FFmpeg 子进程，支持进度/暂停/取消，并写同目录临时文件后原子替换；参数由 `ImageService::largeExportArguments()` 生成。
- 缩放默认 `lanczos`，UI 选择的算法映射到 swscale flags；算法名与 FFmpeg 参数的映射改一处就要同时验证预览命令文本与实际导出。
- ICO 没有 FFmpeg muxer：同样用 ≤640 px 预览经 `writeIcoFile()` 编码，不要指望走 FFmpeg 分支。HEIC 同样没有 FFmpeg muxer：`largeExportArguments()` 返回空，由 `exportLargeHeicImage()` 调 FFmpeg `libx265` 编码临时 MP4 后再封装为 `.heic`。

### 3.3 裁剪与旋转合并为一个标签页

- 标签页 key 是 `pictures.tab.cropAndRotate`（「裁剪与旋转」），内部仍用 `inspectorTab === 1`。
- 上半部分是裁剪：启用裁剪、比例、调整裁剪框/查看结果切换、裁剪框角度、结果尺寸；下半部分是整图旋转/翻转 + 圆角。
- 裁剪框旋转（`cropAngle`）是「画面在固定裁剪框下旋转、导出时按该角度裁正」的 Lightroom 拉直模式：
  - 预览把裁剪框绕自身中心旋转 `+cropAngle`（QML `Rotation`，见 `PicturesCropOverlay.qml`），等价于画面反向旋转。
  - 导出在 `applyCrop()` 里把画面绕裁剪框中心旋转 `-cropAngle` 后裁正。
  - 两者角度必须同源同符号，否则预览框里看到的和导出的不是同一块区域。
- 调整裁剪框时预览显示旋转/裁剪之前的原图（`showCropFrame` / `cropFrameEditing`），这样选框坐标与画面坐标对齐；切到「查看结果」或离开该标签页才显示最终结果。
- 标签页缩略条顺序固定为：格式与缩放 / 裁剪与旋转 / 区域抠图 / 滤镜 / 色彩 / EXIF。新代码不要再用旧的 3/4/5 索引，其余标签页索引已整体前移 1（EXIF 在索引 5；当输入与输出格式均不支持 EXIF 时自动置灰并回退到第 0 页）。

### 3.4 抠图：关闭就是完全不抠

- `mattingMode === "none"` 时后端 `applyMatting()` 直接返回原图，区域框与笔刷都不参与；区域框覆盖层不显示。
- 选项卡里除模式选择行以外的整组控件（区域框 / 紫红遮罩 / 画笔 / 大小 / 灵敏度 / 键色 / 色差 / 羽化）整体降透明并禁用；`AppSwitch` 的禁用态用灰色轨道 + 降透明，不能用强调色伪装成可用。
- 切到「关闭」时必须立刻收起画笔/吸管（`canvasTool = "none"`，清空 `strokeDrawing` / `activeStrokePoints`），不能等切标签页才消失——否则 WYSIWYG 笔刷圈会继续停在画布上接收点击。

## 4. 硬性规则（违反会坏）

- **抠图「标记保留」必须恢复原像素透明度 `origAlpha[idx]`**：原本透明的区域绝不能被涂黑。违反症状：透明 PNG 抠图后边缘出现黑边/黑块，导出图看起来像换了背景。
- **动图自动禁用抠图**：逐帧抠图的成本与结果都不可控。违反症状：打开 GIF 后抠图面板仍可点，导出帧数与透明结果错乱。
- **「标记保留 / 标记删除」画笔按钮只在区域抠图选项卡下显示**：其他模式没有区域框，笔刷没有作用对象。
- **超大图任何路径都不得把全分辨率位图留在进程里**：进程内位图会直接吃掉数 GB 内存。违反症状：打开大图后内存飙升、界面卡死，甚至被 OOM 杀掉。
- **预览与导出必须共用同一套几何与参数**：`cropAngle` 符号、缩放算法、输出尺寸三者在两边各算一次就会漂移。违反症状：预览框选的是 A，导出出来是偏一点的 B。
- **标签页索引用常量语义（`inspectorTab === 1` 等）而不是写死的旧序号**：合并裁剪与旋转后所有索引前移 1。违反症状：点「滤镜」打开的是「色彩」，或大图模式下点不动任何标签。
- **切换「关闭」必须在同一个事件里清掉画笔状态**：只改 `mattingMode` 不收起工具，画布上的笔刷圈会继续吃掉下一笔点击。

## 5. 常见改动怎么做

1. 加一个格式编码参数，按「QML 控件 → `PicturesOptions.js` 的 `buildOptions()` → 写入器」三处改：
   - `PicturesFormatDetailCards.qml` 加控件并接入页面属性。
   - `buildOptions()` 透传新键；普通导出在 `ImageExport.cpp` 使用，大图导出在 `ImageExportPlan.cpp` 使用。
   - 补 `translations/{en,zh_CN}.json` 两份文案。
2. 调标签页：`PicturesInspector.qml` 的 model 加/删一项，然后改所有 `inspectorTab === N` 的文件（`PicturesTab*.qml`）与默认值，最后确认大图模式的「强制回第 0 页」逻辑仍然成立。
3. 改大图阈值：只动 `ImageInternal.cpp` 的 `kMaxEditablePixels` / `kMaxSourcePixels`，不要改调用方；测试用环境变量覆盖，不要为测试改常量。
4. 加一种导出格式：确认 Qt 写入器支持的走普通管线；只有 FFmpeg 支持的进 `largeExportArguments()`；ICO 这种无 muxer 的单独写编码器。

## 6. 验证

```bash
cmake --build build -j4
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"   # 期望 124
```

手工路径（没有自动化用例）：

1. **动图**：打开 GIF 与 WebP 动图，拖帧滑块，分别导出「动态多帧」和「静态单帧」。
2. **大图模式**：用 `FFCHAN_MAX_EDITABLE_PIXELS=1000` 启动，打开一张普通图，确认只剩格式页、编辑参数被清零、导出走 FFmpeg 任务并能暂停/取消。
3. **裁剪角度**：把 `cropAngle` 拉到 15° 左右，对比「调整裁剪框」与「查看结果」两个视图，再导出一张确认裁切区域一致。
4. **抠图**：拿带透明区域的 PNG 用「标记保留」画过透明区，导出后检查透明处仍是透明而不是黑色。
5. **关闭抠图**：在抠图页选中画笔后切到「关闭」，确认笔刷圈立刻消失且画布不再响应笔刷点击。
