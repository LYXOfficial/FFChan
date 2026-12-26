# Qt 6 / QML 已知坑点

> **职责**：汇总跨页面的 QML / Qt 6 通用坑（语法、动画、布局、tooltip、下拉框、打包与硬件加速交互），新增页面 / 控件时对照使用。
> **什么时候读**：写新页面或新控件、改动画 / 布局 / tooltip、遇到「预览正常但交互诡异」时。
> **代码入口**：`qml/components/`、`qml/pages/`、`shaders/`、`packaging/`；坑点对应的具体文件见 §2。
> **权威说明**：用户可见行为见 [MANUAL.md](../../MANUAL.md)；本文只写实现陷阱。

## 1. 它在整体里的位置

这些坑不归属某个页面，而是 Qt 6 / QML 的运行时行为与 FFChan 既有组件约定的交叉点。它们通常表现为「看起来能跑，但滚轮 / 动画 / 悬浮提示 / 打包后行为不对」，而且很容易在重构时被重新引入。

最小判断流程：

1. 新控件先问：是不是用了原生 `ScrollView` / `Flickable` / `ToolTip` / `Popup`？
2. 是否在动画里同时改了 `anchors` 与 `transform`，或同时声明式绑定又跑动画？
3. 打包后异常，先看 AppImage 是否把宿主库打进去了。

## 2. 代码地图

| 坑点 | 关键文件 |
|---|---|
| 切页动画 | `qml/components/AnimatedTabContainer.qml` |
| 滚动 / 滚轮 | `qml/pages/documents/DocTextPreview.qml` |
| 队列高频刷新 | `src/core/TaskQueueManager.cpp`、`qml/components/queue/QueueTaskRow.qml` |
| 倍速卡布局 | `qml/pages/convert/ConvertSpeedCard.qml` |
| 参数 tooltip | `qml/components/HelpTip.qml`、`HelpToolTip.qml` |
| 「不推荐」原因 | `qml/components/UncommonReason.js` |
| 下拉框边界 | `qml/components/AppComboBox.qml` |
| hover 高亮颜色动画 | `qml/components/AppComboBox.qml`、`qml/components/SubMenuComboBox.qml` |
| MP4 faststart | `qml/pages/convert/ConvertFaststartRow.qml`、`src/services/ffmpeg/FfmpegMuxArgs.cpp` |
| AppImage 硬编 | `packaging/linux/build-appimage.sh` |
| 图片元数据 | `src/services/image/ImageExport.cpp`、`ImageExportPlan.cpp` |
| Qt 6.8 拖放 URL 与 Windows 临时文件 | `src/core/Sysfetch.cpp`、`src/services/image/ImageExportInternal.h` |

## 3. 关键设计（坑点详解）

### 3.1 QML 语法

不要在对象绑定块后紧跟分号再写属性：

```qml
// 错：直接语法错误
validator: IntValidator { bottom: 0; top: 100 }; onTextEdited: ...

// 对：去掉分号
validator: IntValidator { bottom: 0; top: 100 }
onTextEdited: ...
```

### 3.2 Fluent 切页动画（`AnimatedTabContainer.qml`）

- 不要对 `anchors.fill: parent` 的元素直接做 `y` 属性动画；应使用 `transform: Translate { y: ... }`。
- 不要同时声明式绑定 `opacity: active ? 1 : 0` 并用 `enterAnim` 驱动透明度；会导致切换前闪 1 帧。

### 3.3 长页滚动

- 页面 / 弹窗主体直接用原生 `ScrollView`，**不要再包一层自定义 `WheelHandler`**。
- Qt 的 `WheelHandler` 默认 `blocking: true`，会先把事件标记为已接受再发 `onWheel`，触控板 / 像素级滚轮会被吞掉。
- 若在 `onWheel` 里直接改 `contentY`，又会绕过 `Flickable` 原生的 300 ms 缓动，表现成「瞬间跳一大段、没有动画」。
- 滚轮速度交给系统 / Qt 原生，不要在 QML 里包自定义 `WheelHandler` 重写滚动。
- 桌面端在 `src/main.cpp` 中通过 `QT_QUICK_FLICKABLE_WHEEL_DECELERATION=7500`（较默认 15000 px/s² 更顺滑但不过滑）与 `QApplication::setWheelScrollLines(4)` 微调原生离散滚轮的步进与阻尼（高精度 `pixelDelta` 触控板仍保持 100% 原生）；并在 `src/app/Loader.cpp` 安装只读不拦截的 `FlickableWheelTuner` 事件过滤器，将 `QQuickFlickable` 的 `pixelAligned` 置为 `true`、并将 `maximumFlickVelocity` 下限抬到 `4000`（消除默认 2500 px/s 封顶导致的连续滚轮卡顿感，同时避免过快失控）。
- 同类坑：`DocTextPreview` 的只读文本 `ListView` 曾用 `interactive: false` + 自定义 `WheelHandler` 兜底滚轮：
  - 每格 `flick(0, ±1200)` 约跳 13 行，约为原生每格 3 行的 4 倍；
  - 公式里的残留速度在反向滚动时还会叠加。
  - 现已改为 `interactive: true` 走原生滚轮。
- `Flickable` 的原生滚轮处理只在 `interactive: true` 时生效；`interactive: false` 想滚轮就必须自己重写，不要走这条路。

### 3.4 任务队列防抽搐（`TaskQueueManager`）

高频进度与日志更新必须发轻量的 `runningProgressChanged()` / `logRevisionChanged()`；避免频繁发 `tasksChanged()` 导致 QML `Repeater` 重建委托。

### 3.5 倍速卡布局稳定性（`ConvertSpeedCard.qml`）

- `Flow` 里的预设按钮必须设 `boldWhenActive: false`：`PillButton` 的 active 态默认会加粗，文字变宽会让 `Flow` 重新折行，拖动滑块经过某个预设（尤其 1.0×）时整卡高度抖动。
- 「同步视频倍速」按钮要「始终占位 + `opacity` 淡入淡出」，不能用 `visible` 条件显隐，否则音频行行高会跳。
- 手动验证：拖动倍速滑块经过 1.0×，确认卡片高度不抖。

### 3.6 右上角悬浮队列按钮避让

右侧参数栏顶部（`PicturesPage`、`CodeShotPage`、`DocumentsPage`、`TextCodecPage`、`HomePage` 及 `ConvertPage` 顶栏）需保留顶部 / 右侧安全边距，防止选项卡与悬浮「队列」按钮重叠。

### 3.7 参数说明 tooltip

- 普通用户不理解的参数（码率 / CRF / 预设 / 像素格式 / 线程 / HLS / 调色 / 压缩等）在 label 旁放 `HelpTip { text: i18n.tr("...help.*") }`。
- 链路：`qml/components/HelpTip.qml` → `HelpToolTip.qml`（主题化圆角卡片，问号图标 + 悬浮说明），文案必须用大白话。`HelpTip` 同时支持桌面悬浮（350 ms 延迟）与触摸屏点击（`TapHandler` `margin: 8` 扩到 32×32 热区、0 ms 立即弹出、点击外部自动关闭，且通过 `open()`/`close()` 驱动避免 `Popup.close()` 破坏声明式 `visible` 绑定）。
- 所有 ToolTip 统一用 `HelpToolTip`，不要直接裸 `ToolTip`。
- `ConvertPage` / `PicturesPage` / `CodeShotPage` / `DocumentsPage` / `TextCodecPage` / `SettingsPage` 均已覆盖主要参数；新增参数时同步补 `*.help.*` 键。

### 3.7.1 触摸屏文本编辑区点击聚焦

- `Flickable { TextArea.flickable: TextArea }`（如 `TextCodecInputPanel`）在文本为空或只有几行时，`TextArea` 自身高度仅有一两行，点下方大片空白区域不会命中编辑器；同时 `Flickable.interactive` 常开会吞掉带轻微抖动的触摸点击。
- 做法：内容未超出视口时关闭 `interactive`（`contentHeight > height || contentWidth > width`），并在外层 `Flickable` / `ScrollView` 上挂 `TapHandler`，点击空白区聚焦并把光标移到末尾、触摸设备额外调用 `Qt.inputMethod.show()` 唤起虚拟键盘，且不影响鼠标双击选词和长文本滚动。

### 3.8 「不推荐」原因

- 编码器 / 容器的 `uncommon` 徽标必须带悬浮原因：`qml/components/UncommonReason.js` 的 `codecReason` / `containerReason` → `uncommon.*`。
- 后端对「技术合法但与当前容器少见搭配」的编码器（MP4 的 MPEG-1/2、MJPEG、Opus/MP3/FLAC/PCM 等）在 option 里带 `uncommonReason: "container"`。
- 工具提示用 `uncommon.containerMismatch`（「该编码通常不搭配当前容器使用」），不要笼统说「非主流编码」。

### 3.9 MP4 网页快启（faststart）

开关位于视频编码器设置区（仅 MP4 容器显示），旁边问号 tooltip 解释 `-movflags +faststart`（moov 前置、边下边播、不影响画质）。

### 3.10 下拉框边界

`AppComboBox` 的 `Popup` 右对齐字段并夹在窗口宽度内，空间不足时自动向上展开，避免在右侧窄栏里溢出屏幕。

### 3.11 AppImage 与硬件加速

- AppImage 不能打包 `libva.so.2` / `libva-drm.so.2` / `libva-x11.so.2`——libva 需要按宿主路径加载 GPU 驱动。
- 打包后 VA-API 初始化会报 `unknown libva error`，向导就会显示「未检测到可用硬件编码器」。
- `build-appimage.sh` 通过 `LINUXDEPLOY_EXCLUDED_LIBRARIES` 排除并在 `prune_appdir` 兜底清理，使用宿主 libva + 驱动。

### 3.12 hover 高亮不要淡出到 `transparent`

- `"transparent"` 在 QML 里是 `#00000000`（黑 + 0 透明度）。`Behavior on color { ColorAnimation {} }` 会对 r/g/b/a 逐通道插值，于是**淡出 / 淡入的中间帧颜色会往黑里走**；鼠标快速扫过一串行时，身后会拖出一串发黑的残影，看起来像「黑了一下」。
- 正确写法是把同一个颜色改成 0 透明度，让动画只动 alpha（`AppComboBox` 早就是这么写的）：

```qml
color: row.hovered
       ? theme.surfaceHoverColor
       : Qt.rgba(theme.surfaceHoverColor.r, theme.surfaceHoverColor.g,
                 theme.surfaceHoverColor.b, 0)
```

- 适用范围：所有带 `Behavior on color` / `ColorAnimation` 的悬浮高亮（列表行、菜单项、按钮底色）。**只有 `opacity` 动画可以直接用 `transparent` 语义**，颜色插值不行。
- 新写控件时先 grep 一遍 `"transparent"`，别再踩。

### 3.13 图片清除元数据

- 在 EXIF 标签页点「清空全部」时，`PicturesOptions.js` 将 `exifMode` 设为 `"clear"` 并同步把 `stripMetadata` 置为 `true` 传入 `ImageService`。
- 打开后 FFmpeg 编码加 `-map_metadata -1`，jpegtran 用 `-copy none`，且不回写 EXIF。

### 3.14 Qt 6.8 拖放 URL 嵌套 `QVariant` 与 Windows `QTemporaryFile` 句柄

- **拖放 `DropArea.urls`（Qt 6.8）**：QML 把 `QList<QUrl>` JS Sequence 传给 C++ `QVariantList` 时，每个元素可能被多包一层 `metaType == QMetaType::QVariant`，直接调用 `canConvert<QUrl>()` / `canConvert<QString>()` 会返回 `false`。所有 `DropArea` 统一走 `Sysfetch::localPathsFromUrls()`，先解包嵌套 `QVariant` 再取路径。
- **Windows `QTemporaryFile` 重命名**：`QTemporaryFile::close()` 在 Windows 上不会关闭底层 OS 文件句柄（且不含 `FILE_SHARE_DELETE`），对象存活期间调用 `QFile::rename()` 会触发 `ERROR_SHARING_VIOLATION`。需要原子重命名发布的文件必须先 `setAutoRemove(false); close();` 并在**析构 `QTemporaryFile` 后**再写入/重命名（图片导出统一用 `TempOutputFile`）。

## 4. 硬性规则（违反会坏）

- **动画不要混用 `anchors` 与直接改 `y`**：`anchors.fill` 的元素没有可动画的 `y` 基线，改 `y` 会被布局覆盖；用 `transform: Translate`。
- **不要同时声明式绑定 `opacity` 和跑透明度动画**：两个真源竞争，切换前会闪 1 帧。
- **不要给原生 `ScrollView` 再包 `WheelHandler`**：`blocking: true` 会吞掉触控板事件，`contentY` 直改会绕过缓动。
- **不要用 `visible` 做行内显隐动画**：会改变布局行高；用「始终占位 + `opacity`」。
- **不要用 `tasksChanged()` 驱赶高频进度**：`Repeater` 会重建委托，行闪烁、滚动位置丢失。
- **`Flow` 里的 `PillButton` 不要开 active 加粗**：文字变宽会重新折行，卡高抖动。
- **颜色动画不要淡出到 `"transparent"`**：它是 `#00000000`，中间帧会发黑；改用同色 0 透明度（见 §3.12）。
- **不要裸用 `ToolTip`**：主题、延迟、圆角都不统一；统一走 `HelpToolTip`。
- **「不推荐」必须带具体原因**：只说「非主流」用户无法判断该不该选。
- **AppImage 不要打包 libva**：VA-API 会直接初始化失败，且症状只在打包后出现。

## 5. 常见改动怎么做

1. **加新页面**：先按 §3.6 留顶部 / 右侧安全边距 → 滚动用原生 `ScrollView` → 参数加 `HelpTip` + `*.help.*` 键 → 跑冒烟。
2. **加新动画**：位移用 `transform`，透明度只留一个真源（要么声明式绑定，要么动画）。
3. **加新预设按钮**：在 `Flow` 里一律 `boldWhenActive: false`；行内出现 / 消失用占位 + `opacity`。
4. **加新编码器 / 容器**：同步 `UncommonReason.js` 的分类与 `uncommon.*` 文案，避免徽标没有原因。
5. **改打包**：确认 `LINUXDEPLOY_EXCLUDED_LIBRARIES` 与 `prune_appdir` 仍然排除 libva，再在 AppImage 里试一次 VA-API。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟（隔离环境）：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"`，期望 `EXIT=124`。
- 滚动：触控板 / 像素级滚轮滚长文档，确认不是一格跳 13 行，也没有「瞬间跳一段」。
- 倍速：拖动倍速滑块经过 1.0×，确认卡片高度不抖、音频行不跳。
- tooltip：悬浮参数问号与 `uncommon` 徽标，确认文案是原因而不是「非主流」。
- 下拉框：在右侧窄栏打开 `AppComboBox`，确认不溢出屏幕、空间不足时向上展开。
- AppImage：在 AMD / Intel 机器上用打包产物试 VA-API，确认向导能识别硬编。
