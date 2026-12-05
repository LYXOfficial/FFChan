# Qt 6 / QML 已知坑点

跨页面的通用坑（语法、动画、布局、tooltip、Popup、打包与硬件加速交互）。新增页面/控件时对照本文。

## Qt 6 / QML 已知坑点

- **QML 语法**：不要在对象绑定块后紧跟分号再写属性（如 `validator: IntValidator { ... }; onTextEdited: ...` 会直接报语法错误，应去掉 `;`）。
- **Fluent 切页动画（`AnimatedTabContainer.qml`）**：不要对 `anchors.fill: parent` 的元素直接做 `y` 属性动画（应使用 `transform: Translate { y: ... }`）；不要同时声明式绑定 `opacity: active ? 1 : 0` 并用 `enterAnim` 驱动透明度（会导致切换前闪 1 帧）。
- **长页滚动**：页面/弹窗主体直接用原生 `ScrollView`，**不要再包一层自定义 `WheelHandler`**。Qt 的 `WheelHandler` 默认 `blocking: true`，会先把事件标记为已接受再发 `onWheel`，触控板/像素级滚轮会被吞掉；若在 `onWheel` 里直接改 `contentY`，又会绕过 Flickable 原生的 300ms 缓动，表现成「瞬间跳一大段、没有动画」。滚轮速度交给系统/Qt 原生；确实要调，先改系统滚轮行数，别在 QML 里重写滚动。同类坑：`DocTextPreview` 的只读文本 ListView 曾用 `interactive: false` + 自定义 `WheelHandler` 兜底滚轮（每格 `flick(0, ±1200)` 约跳 13 行，约为原生每格 3 行的 4 倍；公式里的残留速度在反向滚动时还会叠加），现已改为 `interactive: true` 走原生滚轮。Flickable 的原生滚轮处理只在 `interactive: true` 时生效；`interactive: false` 想滚轮就必须自己重写，不要走这条路。
- **任务队列防抽搐（`TaskQueueManager`）**：高频进度与日志更新必须发轻量的 `runningProgressChanged()` / `logRevisionChanged()`，避免频繁发 `tasksChanged()` 导致 QML `Repeater` 重建委托。
- **倍速卡布局稳定性（`qml/pages/convert/ConvertSpeedCard.qml`）**：`Flow` 里的预设按钮必须设 `boldWhenActive: false`——`PillButton` 的 active 态默认会加粗，文字变宽会让 Flow 重新折行，拖动滑块经过某个预设（尤其 1.0×）时整卡高度抖动；「同步视频倍速」按钮要「始终占位 + `opacity` 淡入淡出」，不能用 `visible` 条件显隐，否则音频行行高会跳。手动：拖动倍速滑块经过 1.0×，确认卡片高度不抖。
- **右上角悬浮队列按钮避让**：右侧参数栏顶部（`PicturesPage`、`CodeShotPage`、`DocumentsPage`、`HomePage` 及 `ConvertPage` 顶栏）需保留顶部/右侧安全边距，防止选项卡与悬浮「队列」按钮重叠。
- **参数说明 tooltip**：普通用户不理解的参数（码率/CRF/预设/像素格式/线程/HLS/调色/压缩等）在 label 旁放 `HelpTip { text: i18n.tr("...help.*") }`（`qml/components/HelpTip.qml` → `HelpToolTip.qml` 主题化圆角卡片，问号图标 + 悬浮说明，文案必须用大白话）。所有 ToolTip 统一用 `HelpToolTip`，不要直接裸 `ToolTip`。`ConvertPage`/`PicturesPage`/`CodeShotPage`/`DocumentsPage`/`SettingsPage` 均已覆盖主要参数；新增参数时同步补 `*.help.*` 键。
- **「不推荐」原因**：编码器/容器的 `uncommon` 徽标必须带悬浮原因（`qml/components/UncommonReason.js` 的 `codecReason/containerReason` → `uncommon.*`）。后端对「技术合法但与当前容器少见搭配」的编码器（MP4 的 MPEG-1/2、MJPEG、Opus/MP3/FLAC/PCM 等）在 option 里带 `uncommonReason: "container"`，工具提示用 `uncommon.containerMismatch`（「该编码通常不搭配当前容器使用」），不要笼统说「非主流编码」。
- **MP4 网页快启（faststart）**：开关位于视频编码器设置区（仅 MP4 容器显示），旁边问号 tooltip 解释 `-movflags +faststart`（moov 前置、边下边播、不影响画质）。
- **下拉框边界**：`AppComboBox` 的 Popup 右对齐字段并夹在窗口宽度内，空间不足时自动向上展开，避免在右侧窄栏里溢出屏幕。
- **AppImage 与硬件加速**：AppImage 不能打包 `libva.so.2` / `libva-drm.so.2` / `libva-x11.so.2`——libva 需要按宿主路径加载 GPU 驱动，打包后 VA-API 初始化会报 `unknown libva error`，向导就会显示“未检测到可用硬件编码器”。`build-appimage.sh` 通过 `LINUXDEPLOY_EXCLUDED_LIBRARIES` 排除并在 `prune_appdir` 兜底清理，使用宿主 libva + 驱动。
- **图片清除元数据**：图片导出提供「清除元数据」开关（默认关，用户要保留原始 EXIF 等元数据），经 `stripMetadata` 传入 ImageService；打开后 FFmpeg 编码加 `-map_metadata -1`，jpegtran 用 `-copy none`。
