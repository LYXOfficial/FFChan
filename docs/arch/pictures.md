# 图片工坊（pictures + image）

范围：`qml/pages/pictures/`、`src/services/image/`。

## 图片工坊


- 通过 `QImageReader` 支持 GIF / WebP 多帧动图预览、逐帧滑块、动态多帧 / 静态单帧导出切换，以及各格式细分编码参数（GIF 调色板策略、最大颜色数、抖动算法、Bayer 强度、透明保留、循环次数；PNG 位深与压缩；WebP 无损与编码力度；JPG 色度抽样与渐进式；AVIF 速度与色深；TIFF/TGA/JP2/EXR/ICO）。
- **超大图仅转换模式（>144 MP）**：`ImageService::largeSource` 为 true 时只保留 ≤640 px 预览（`decodeLargePreview()`：QImageReader 缩放解码，失败回退 FFmpeg），绝不把全分辨率位图留在进程里；QML 禁用裁剪/旋转/抠图/滤镜/调色四个标签页，`buildOptions()` 同时清零全部编辑参数，仅保留格式与输出尺寸。导出走 `TaskQueueManager::enqueueImageFfmpegTask()`（真实 FFmpeg 子进程，支持进度/暂停/取消与同目录临时文件原子替换），`ImageService::largeExportArguments()` 生成参数；缩放默认 `lanczos`，并按 UI 选择的算法映射到 swscale flags。绝对上限 400 MP（`FFCHAN_MAX_SOURCE_PIXELS` 可覆盖），可编辑上限 144 MP（`FFCHAN_MAX_EDITABLE_PIXELS` 供测试覆盖）。ICO 无 FFmpeg muxer，用 ≤640 预览经 `writeIcoFile()` 编码。
- 抠图「标记保留」必须恢复原像素透明度 `origAlpha[idx]`（绝不能把原本透明的区域涂黑）；动图自动禁用抠图；「标记保留 / 标记删除」画笔按钮只在区域抠图选项卡下显示。
- **裁剪与旋转合并为一个标签页**（`pictures.tab.cropAndRotate` = 「裁剪与旋转」，内部仍用 `inspectorTab === 1`）：上半部分是裁剪（启用裁剪、比例、调整裁剪框/查看结果切换、裁剪框角度、结果尺寸），下半部分是整图旋转/翻转 + 圆角。**裁剪框旋转**（`cropAngle`）的实现是「画面在固定裁剪框下旋转、导出时按该角度裁正」（Lightroom 拉直模式）：预览在调整裁剪框时把预览图绕裁剪框中心旋转 `-cropAngle`（QML `Rotation`），导出在 `applyCrop()` 里按同角度旋转后裁切；两者必须保持一致。调整裁剪框时预览显示旋转/裁剪之前的原图（保证选框与画面坐标对齐），切到「查看结果」或离开该标签页显示最终结果。缩略图里标签页顺序变为：格式与缩放 / 裁剪与旋转 / 区域抠图 / 滤镜 / 色彩（其余标签页索引相应前移 1，写新代码时不要再用旧的 3/4/5 索引）。
- **「关闭」= 完全不抠图**：`mattingMode === "none"` 时后端 `applyMatting()` 直接返回原图（区域框与笔刷都不参与），区域框覆盖层不显示；选项卡里除模式选择行以外的整组控件（区域框/紫红遮罩/画笔/大小/灵敏度/键色/色差/羽化）整体降透明并禁用，`AppSwitch` 的禁用态用灰色轨道 + 降透明，不能用强调色伪装成可用。切到「关闭」时还必须立刻收起画笔/吸管（`canvasTool = "none"`、清空 `strokeDrawing`/`activeStrokePoints`），不能等切标签页才消失。
