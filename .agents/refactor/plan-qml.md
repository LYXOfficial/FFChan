# FFChan QML 页面「界面与行为完全不变」拆分方案

> 范围：`qml/pages/{ConvertPage,PicturesPage,DocumentsPage,CodeShotPage,SettingsPage}.qml`、
> `qml/MainWindow.qml`、`qml/Wizard.qml`、
> `qml/components/{LinuxFFmpegWizardDialog,DocEngineWizardDialog,FFmpegDownloadDialog,QueueFlyout}.qml`。
> 约束：**只读**（不改源码、不构建、不跑测试），本文件是唯一产出。
> 行号全部基于当前工作树实测（`wc -l` + 逐块缩进/括号配对扫描 + `grep -n` 交叉校验）。
> 目标：拆分后每个 `.qml` ≤ 400 行；不足 400 行的组件不动。

---

## 0. 结论先行

1. **总量**：11 个文件共 18 851 行；其中 5 个页面占 14 512 行（77%）。
   单个根对象（`ConvertPage.qml` 6814）里同时塞了「状态属性 + 2400 行函数 + 3500 行布局」，
   必须按 **属性层 / 逻辑层 / 呈现层** 三层拆，否则任何只拆布局的方案都会剩下 3000+ 行的脚本块。
2. **测试契约是硬边界**：`tests/gui/tst_qml_smoke.cpp`、`tests/gui/tst_codeshot_ui.cpp` 通过
   `findChild(objectName)`、根对象 `property`/`Q_INVOKABLE`、以及 `metaObject()->className()` 片段
   （`ConvertPage`/`PicturesPage`/`CodeShotPage`/`DocumentsPage`/`SettingsPage`/`QueueFlyout`）驱动 UI。
   根对象的属性/函数/**类名**必须原样保留（§2）。
3. **`page` 的 id 在组件里不可见**，但 `settings`/`theme`/`i18n`/`sysfetch`/`ffmpeg`/`imageService`/
   `codeShot`/`docService`/`taskQueue`/`linuxFFmpegSetup`/`appVersion` 是 **context property，在所有 QML 文件里都可见**（§3.3）。
   因此拆分只有两种合法做法：**(a) 窄接口**（显式 `required property` + `signal`），
   **(b) 显式 `property var page` 门面**（把 page 作为属性传进去，**不是** `parent.parent` 越界）。
4. **每页的耦合度差别极大**，拆分难度排序：
   `ConvertPage`（**49** 个 UI 控件 id 被页面逻辑直接读写）≫ `PicturesPage`（4 个）>
   `CodeShotPage`（9 个）> `SettingsPage`（3 个）> `DocumentsPage`（0 个）。
   `SettingsPage` 的 10 个 Card 中有 7 个**只依赖 context property**，可以零 API 直接搬；`DocumentsPage` 同样干净。
5. **`ConvertPage` 必须动逻辑层**：即使把 3199-6812（3614 行）全部拆走，页面仍剩 ~3200 行（属性 57-543 共 487 行 + 函数 640-2995 共 ~2356 行）。
   方案是把函数簇搬进 4 个 `.js`（`i18n.tr` 一律留在 `.qml`，见 §3.6），根对象保留同名
   **一行转发函数**；属性层用 `property alias` 指向 `ConvertState*.qml`（`QtObject`）。
   这一步风险最高，放在最后一阶段并且**单独可回滚**（§15.7、§16）。
6. **不做的事**：不改任何 `visible`/`opacity` 的绑定层级、不改 `AnimatedTabContainer` 的 6 个 `active:` 绑定、
   不删 `Behavior on opacity` 的 150ms 过渡、不合并/重排任何 `Layout.*` 附加属性、
   不动 `cropFrameBox.rotation` 这类被测试精确断言的绑定。

### 目标规模总览（预计行数为「原块行数 + 5~8% 包装」估算）

| 文件（现状） | 行数 | 拆出文件数 | 拆后本文件 | 拆后最大子文件 |
|---|---:|---:|---:|---:|
| `qml/pages/ConvertPage.qml` | 6814 | 27 | ~340 | ~360 (`ConvertSubtitleStyleEditor.qml`) |
| `qml/pages/PicturesPage.qml` | 3224 | 22 | ~350 | ~285 (`PicturesFormatDetailCards.qml`) |
| `qml/pages/DocumentsPage.qml` | 1703 | 11 | ~300 | ~250 (`DocSheetPreview.qml`) |
| `qml/pages/CodeShotPage.qml` | 1573 | 9 | ~230 | ~280 (`CodeShotEditorOptions.qml`) |
| `qml/pages/SettingsPage.qml` | 1198 | 9 | ~270 | ~210 (`SettingsNamingCards.qml`) |
| `qml/MainWindow.qml` | 694 | 3 | ~360 | ~215 (`SidebarRail.qml`) |
| `qml/Wizard.qml` | 735 | 7 | ~310 | ~170 (`WizardFfmpegStep.qml`) |
| `qml/components/LinuxFFmpegWizardDialog.qml` | 907 | 3 | ~130 | ~260 (`LinuxFfmpegStepInstall.qml`) |
| `qml/components/DocEngineWizardDialog.qml` | 775 | 2 | ~215 | ~320 (`DocEngineNativeCards.qml`) |
| `qml/components/FFmpegDownloadDialog.qml` | 653 | 2 | ~285 | ~160 (`FFmpegSourceLists.qml`) |
| `qml/components/QueueFlyout.qml` | 575 | 1 | ~235 | ~335 (`QueueTaskRow.qml`) |

---

## 1. 方法与证据

- 结构扫描：按缩进（4/8/…）找「顶层子对象」起点，再用同缩进 `}` 配对求终点；
  对 `id:` 做两轮正则（独立 `id:` 行 + `id: x;` 单行内联），得到 id 总数：
  **117（Convert）/ 28（Pictures）/ 18（Docs）/ 32（CodeShot）/ 23（Settings）**。
- 跨块引用：对每个 id 统计「定义块之外」的引用行，得到跨块耦合表（§4.1、§4.2 的「外部 id」列）。
- 成员引用：对每个候选块用 `\b<pageId>\.(\w+)` 抽取 page 成员，得到每块的对外 API（§5 各表）。
- 测试契约：对两个测试文件抽取 `QStringLiteral("...")`、`findChild`、`setProperty`、`readProperty`、
  `invokeQmlFunction`、`QMetaObject::invokeMethod`、`qrc:/qml/...` 全部出现点（§2）。

---

## 2. 测试契约（硬约束，必须逐条保住）

### 2.1 顶层 URL / 根对象

| 测试位置 | URL / 查找方式 | 必须保持不变 |
|---|---|---|
| `tst_qml_smoke.cpp:487` | `qrc:/qml/MainWindow.qml` | 根必须是 `QQuickWindow` 子类（`ApplicationWindow`）；`width=1180`、`height=730`（`mainWindow_loadsWithoutQmlErrors` 断言）；属性 `currentTab:int`；可调用 `routeDroppedFile(QVariant)`（`:1738/1748/1759/1769`） |
| `tst_qml_smoke.cpp:2989` | `qrc:/qml/Wizard.qml` | 只要能 `rootObjects()` 非空即可，但 `wizard_fiveStepFlow` 会点 6 步并 `Qt.createComponent("qrc:/qml/MainWindow.qml")`（`Wizard.qml:126`） |
| `tst_codeshot_ui.cpp:166` | `qrc:/qml/pages/CodeShotPage.qml` | 单独以一个 QML 文件被 `QQuickView` 加载 → **CodeShotPage 的 import 必须自洽**（`../components`），且不能依赖 MainWindow 提供的属性 |
| `tst_qml_smoke.cpp:496-502` | `findPage("<ClassName>", "<prop>")` | 类名片段即**文件名**：`ConvertPage`/`PicturesPage`/`CodeShotPage`/`DocumentsPage`/`SettingsPage`/`QueueFlyout`，故文件名不可改，且根对象必须仍导出下列「探测属性」：`mediaInfo`(Convert)、`formatModel`(Pictures)、`currentThemeId`(CodeShot)、`previewText`(Docs)、`expandedLogIds`(QueueFlyout)、`currentFFmpegPath`(Settings) |
| `tst_qml_smoke.cpp:1456-1700` | `collectVisualItems(rootItem)` | 6 个页面根必须是 `QQuickItem` 子类（现为 `ColumnLayout`/`RowLayout`/`ScrollView`），**不能改成 `QtObject`** |

### 2.2 `objectName`（字符串必须逐字保留，且必须仍挂在同一个语义对象上）

| objectName | 定义处 | 测试用法 |
|---|---|---|
| `hwDecodeCard` | `ConvertPage.qml:4318` | `:933` 取 `visible`，断言 audio-only 时隐藏 |
| `targetSizeEstimator` | `ConvertPage.qml:5356` | `:934` 取 `visible`，断言合成视频时隐藏 |
| `videoBitrateField` | `ConvertPage.qml:5342` | `:1076/2258` 取/设 `text` |
| `subtitleModeBox` | `ConvertPage.qml:4552` | `:1801/2535/2769` 取/设 `currentIndex`（软/烧/关三态） |
| `subtitleAddFileButton` | `ConvertPage.qml:4563` | `:2437` 点按钮 |
| `subtitleTrackRepeater` | `ConvertPage.qml:4652` | `:2561/2662` `itemAt(0)` 取 delegate |
| `subtitleTrackRow` | `ConvertPage.qml:4656` | delegate 根（`itemAt` 的返回值） |
| `subtitleStyleEditor` | `ConvertPage.qml:4863` | `:2568/2669` 在 delegate 内 `findChild`，断言 `height>100`、不横向溢出、在 `inspectorScroll` 可视区内 |
| `inspectorScroll` | `ConvertPage.qml:3972` | `:2676` 取 `QQuickItem`，做 `mapToItem` 几何断言 |
| `subtitlePreviewOverlay` / `subtitlePreviewSubOverlay` | `ConvertPage.qml:3659/3671` | `:2723/2724` 存在性 + 双语几何（`scaleFactor`/`verticalMargin`/`cueHeightPx`） |
| `threadLimitSpin` | `ConvertPage.qml:5622` | `:2539` 取 `to`、`setValue(9999)` 断言钳制 |
| `subtitleTrackModel` | `ConvertPage.qml:3071` | 未被测试直接取，但保持 |
| `mattingRegionOverlay` | `PicturesPage.qml:1359` | `:1564` 取 `visible`（关=不可见） |
| `mattingControls` | `PicturesPage.qml:2810` | `:1569` 取 `enabled`（关=false，开=true） |
| `cropFrameBox` | `PicturesPage.qml:1226` | `:1627` 取 `rotation`，断言 `=== cropAngle(15.0)` |
| `codeEditor` | `CodeShotPage.qml:544` | `tst_codeshot_ui:191/206/225/251/290` 设 `text` |
| `pageModeBox`/`pageHeightSpin`/`pageLinesSpin`/`wrapSwitch`/`maxLineWidthSpin` | `CodeShotPage.qml:952/976/1004/1031/1058` | `:188-198` 存在性 |
| `pageBadge` | `CodeShotPage.qml:655` | `:214/219` 断言 `visible` 随分页切换 |
| `codeFontPicker`/`codeFallbackFontPicker`/`fallbackFontSwitch` | `CodeShotPage.qml:1497/1506/1128` | `:196-199` 存在性 |

### 2.3 根对象属性（测试 `readProperty`/`setProperty` 逐字列出）

**ConvertPage.qml**（全部必须留在根上，或至少可通过根 `metaObject()` 读写）：
`mediaInfo, inputPath, outputPath, validationError, videoCodecOptions, audioCodecOptions, pixFmtOptions,
videoContainers, audioContainers, videoCap, audioCap, audioBitrateOptions, audioOnlyOutput, allowVideoFx,
syntheticVideoActive, inspectorTab, studioMode, containerPickerVisible, masterVolumeMuted, masterVolumeDb,
batchEntries, batchMode, selectedContainer, hasUnsavedChanges, bitrateUserEdited, vBrightness, vFilterPreset,
startSec, endSec, subtitleTrackCount, subtitlePanelMode, subtitleBurnMode, subtitleMainTrackIndex,
subtitleSubTrackIndex, subtitlePreviewStyle, subtitlePreviewSubStyle, subtitlePreviewText, subtitleCues,
subtitleSubCues, subtitleCueCache, embeddedSubtitleStreams, codecConstraints, codecConstraintHint,
codecResolutionLocked, codecFpsLocked, combinationError`。

**PicturesPage.qml**：`formatModel, inputPath, outputPath, largeImageMode, inspectorTab, cropEnabled, cropX,
cropY, cropW, cropH, cropAngle, showCropFrame, cropFrameEditing, rotateDeg, flipH, rotateScale,
rotateCropOverflow, rotateAlgo, userEditedExportSize, userScaleX, userScaleY, stageImgW, stageImgH, zoomScale,
mattingMode, useRegionBox, canvasTool, strokeDrawing, activeStrokePoints, hasUnsavedChanges, filterPreset,
brightness`。

**CodeShotPage.qml**：`pageMode, wrapMode, maxLineWidth, pageHeight, pageLines, fallbackFontFamily,
resolvedFallbackFont, highlightedHtml, widthText, heightText, lightboxOpen, openedFileName, currentThemeId`。

**DocumentsPage.qml**：`inputPath, outputPath, previewText, targetFormats, targetIndex`。
**SettingsPage.qml**：`currentFFmpegPath`。**QueueFlyout.qml**：`expandedLogIds, opened`。
**MainWindow.qml**：`currentTab`。

### 2.4 根对象可调用成员（`invokeQmlFunction` / `QMetaObject::invokeMethod`）

| 页面 | 函数（签名必须保持一致，含默认参数） |
|---|---|
| ConvertPage | `requestLoadInputFile(path)`、`clearLoadedFile()`、`updateOutputSuggestion()`、`currentArgs()`（返回 `QVariantList`）、`enqueueCurrentTask()`、`applyTrimStart(v)`、`applyTrimEnd(v)`、`addSubtitleTrack(map)`、`removeSubtitleTrack(i)`、`resetSubtitleTracks()`、`setSubtitlePanelMode(i)`、`refreshSubtitlePreviewState()`、`subtitleTracksPayload(externalOnly)`、`subtitleCueAtIn(cues, ms)`、`setSubtitleStyleEditorExpanded(i,b)`、`setSubtitleTrackMode(i,mode)`、`selectVideoCodecById(id)`、`selectContainer(id, bool)`、`resolvedTargetSize()`、`resolvedFps()` |
| PicturesPage | `requestLoadInputFile(path)`、`loadInputFile(path)`、`buildOptions()`（返回 `QVariant`） |
| CodeShotPage | `renderPreviewNow()`、`refreshHighlight()`、`setCanvasWidth(v)`、`resetCanvasSize()`、`openPreviewLightbox()`、`closePreviewLightbox()`、`buildOptions()`（`Q_RETURN_ARG(QVariant)`）、`openCodePath(path)` |
| DocumentsPage | `loadInputFile(path)`、`updateOutputSuggestion()` |
| QueueFlyout | `open()`、`close()` |
| MainWindow | `routeDroppedFile(path)`（测试同时验证 `currentTab` 变为 3/4） |

### 2.5 结构/几何断言（最容易被「顺手重构」破坏）

1. `cropFrameBox.rotation === cropAngle` 精确相等（`tst_qml_smoke.cpp:1628`）→ 该 Rectangle 的
   `rotation: picturesPage.cropAngle` 绑定不能改成 `Rotation` transform，也不能把 `cropAngle` 折算成弧度。
2. `mattingControls.enabled` 必须是**控件组根**的 `enabled`（`:1569`），不能只给单个子控件设 `enabled`。
3. `subtitleStyleEditor` 必须在 `subtitleTrackRow` delegate **内部**，且展开后
   `mapToItem(inspectorScroll, …)` 落在可视区内（`:2669-2682`）→ 轨道 delegate 必须是
   `Repeater`（`itemAt`）的 delegate，`styleEditor` 必须是它的后代；`inspectorScroll` 的 id 目标不能换成外层 ScrollView。
4. master volume 必须是 `AppSlider` 且 `from=-60,to=20`，并且是 ConvertPage 的**可视后代**（`:942-955`）。
5. `subtitlePreviewStyle`/`subtitlePreviewSubStyle` 的 `fontSize/marginV/alignment/color/outlineWidth/
   backColor/bold` 必须继续驱动 overlay 渲染（`:2648-2790`）。
6. `stageImgW/H` 必须随 `rotateScale`/`rotateCropOverflow`/`cropW/cropH` 变化（`:1647-1666`）。
7. `MainWindow` 初始 `1180×730`；`Wizard` 结束必须 `Qt.createComponent(...).createObject(null)` 且
   把窗口存进 `mainWin`（`Wizard.qml:124-137`）。

---

## 3. 拆分通用规则（所有文件适用）

### 3.1 组件边界与布局

- **组件根类型必须与被替换块相同**（`ColumnLayout`→`ColumnLayout`、`Rectangle`→`Rectangle`、
  `Card`→`Card`、`Item`→`Item`），否则父级 `Layout` 的排布语义会变（`Item` 不参与 `Layout.fillWidth` 时表现不同）。
- `Layout.fillWidth/fillHeight/preferredWidth/leftMargin…` 与 `visible/opacity/Behavior on opacity`
  **留在使用点**（组件实例上写 `Layout.*` 与 `Behavior on opacity` 完全合法），
  这样 `inspectorTab`/`studioMode` 的 150ms 交叉淡入完全不变。
- 被替换块的**内部 `anchors`/`z`/`radius`/`clip`** 原样搬入组件；组件实例上只加 `Layout.*`。
- 禁止把 `anchors.fill: parent` 的块塞进一个额外包一层 `Item` 的组件里——包一层就多一个坐标系，
  `mapToItem` 类几何断言（§2.5-3）会漂。

### 3.2 `id` 与跨块引用

- 组件内**不能**引用页面的 `id`；被页面逻辑读写的控件通过下面两种方式之一暴露：
  - 组件内保留同名 `id`，并加 `readonly property alias <name>: <innerId>`（**alias 属性名不要与 id 同名**，
    否则解析歧义）；页面侧改成 `section.<alias>`。
  - 或者把「当前值 + 变更信号」抽成显式属性（例如 `currentIndex` + `signal activated(int)`）。
- 现有代码里的 `parent.encodingVideo`（ConvertPage 内 30+ 处）、`parent.parent.isBatchDir`
  （`ConvertPage.qml:6693`）、`parent.isBatchDir`（`:6659`）这类**相对父级访问**在组件化后必然失效，
  必须在原块内改成**块内局部 property**（见 §4.1 的 `encodingVideo` 说明）。
- `Repeater` delegate 的 `index`/`modelData`/具名 role 是 delegate 上下文，组件化后仍在 delegate 作用域内；
  但 delegate 内部对页面函数的调用必须改成 `page.xxx`（通过 §3.3 的门面）。

### 3.3 context property 与 page 门面

- 全应用可见（`src/app/Loader.cpp` + 测试 `registerContextProperties`）：`appVersion, i18n, sysfetch,
  settings, theme, ffmpeg, imageService, codeShot, docService, linuxFFmpegSetup, taskQueue, globalConfirm`（仅 MainWindow 定义的是 **id**）。
- `globalConfirm` 不是 context property：它是 `MainWindow.qml:635` 的 `ConfirmDialog { id: globalConfirm }`，
  通过 `confirmDialog: globalConfirm` 传给 `ConvertPage`/`PicturesPage`/`DocumentsPage`/`QueueFlyout`
  （`MainWindow.qml:482/492/512/626`）。**拆分后必须继续由页面把 `confirmDialog` 透传给子组件**，
  组件里写 `page.confirmDialog.open(...)`。
- 深耦合面板统一用显式门面：
  ```qml
  // 使用点
  ConvertSubtitleSection { id: subtitleSection; page: convertPage; Layout.fillWidth: true }
  ```
  ```qml
  // 组件内
  property var page: null          // 只允许访问 §5 表格列出的成员
  ```
  这满足「组件不能直接访问 page 的 id」——page 是**显式绑定的属性**，且 QML 会正常追踪 `page.xxx` 的依赖。
- 纯展示块（信息条、状态药丸、导出页脚…）一律用 `required property` + `signal`，不留 `page`。

### 3.4 `qml.qrc` 与 lint

- lint 的 `qrc` 检查（`tools/lint/run_lint.py:298-327`）要求 `qml/**/*.qml` **全部**登记进 `src/qml.qrc`；
  漏登记会直接失败。
- `.js` 不在 qrc 强制检查范围，但**运行时必须能加载**：新增 `.js` 必须手动加进 `src/qml.qrc`
  （现有先例：`UncommonReason.js`、`HwAccelLabels.js`、`ScaleAlgoLabels.js`）。
- `qmllint`/`qmlformat`（`run_lint.py:108-207`）只扫 `qml/**/*.qml`：`.js` 不受语法检查，
  所以 `.js` 里只放**纯函数**，不要放依赖 QML 作用域的东西。
- 新文件放在 `qml/pages/<page>/` 下时，import 路径是 `"../components"` → `"../../components"`，
  且 `qml.qrc` 的 `alias` 要写成 `qml/pages/<page>/X.qml`（与现有 `qml/pages/...` 一致）。

### 3.5 i18n

- 文案键**不得改动**：`i18n.tr("...")` 的字面量一个字符都不能变；`HelpTip { text: i18n.tr("...") }`
  的 key 也不能变（lint `i18n` 段会比对 `en.json`/`zh_CN.json`/`i18n.tr()` 使用集）。
- 语言热切换依赖「显式读 `i18n.locale`」的写法 `(i18n.locale, i18n.tr("key"))`。
  **搬块时必须原样复制这个写法**，不能简化成 `i18n.tr("key")`（会丢 `locale` 依赖，切语言不刷新——
  `AGENTS.md`「语言切换」条目已把它列为回归点）。
- `i18n.locale` 依赖还出现在 `visible:`/`text:` 的 JS 块里（如 `convertPage.qml:3322-3367`），搬动时整段带过去。

### 3.6 逻辑外移（仅 ConvertPage/PicturesPage 需要）

- `.js` 文件里**禁止出现 `i18n.tr`**：lint 只扫 `.qml`，把 key 搬进 `.js` 会让「未使用键」检测失效，
  也让后续翻译补漏找不到。需要本地化字符串的函数**留在 `.qml`**（或改成把已翻译文本作为参数传入）。
- `.js` 函数统一签名 `function foo(page, ...)`，页面侧保留同名薄转发：
  ```qml
  function addSubtitleTrack(track) { return SubtitleApi.addSubtitleTrack(convertPage, track) }
  ```
  转发函数只有 1~2 行，`metaObject()` 上的签名与现在**完全一致**（测试按名字+参数个数反射调用）。
- `.js` 里不能写 `onXxxChanged:` 之类的声明式处理器；信号处理器留在 `.qml`。
- `.js` 里不能引用 `parent`/`index`/`modelData`/`id`；只能通过 `page` 参数。

### 3.7 别名（`property alias`）确认事项

- `property alias` 只能指向**同文件内**的 `id.属性`（含 `id.subId.prop` 链），不能指向外部文件的对象。
- 别名会**同步转发变更信号**，因此 `readProperty`/`setProperty` 与 `onXxxChanged` 都照常工作。
- 别名属性名与 `id` 同名时解析有歧义风险 → 统一用「语义名」（`codecBox`、`volumeSlider`、`modeIndex`）。
- 只读源属性要写 `readonly property alias`，否则 qmllint 会报「不能写只读属性」。

---

## 4. `qml/pages/ConvertPage.qml`（6814 行）

### 4.1 顶部声明与逻辑块

| 行号 | 内容 | 说明 |
|---|---|---|
| 1-8 | `import`（QtQuick / Controls / Layouts / Multimodal / QtQml.Models / `../components` / `ScaleAlgoLabels.js` / `UncommonReason.js`） | 拆出页内子目录后需 `../../components` |
| 14-55 | 内联组件 `SubtitleColorField`（`Rectangle`，`property string value` + `signal clicked()`） | 仅被字幕样式编辑器用；随 `ConvertSubtitleStyleEditor.qml` 走 |
| 57-83 | 基础状态：`isActivePage, confirmDialog, studioMode, inspectorTab, inputPath, outputPath, userEditedOutputStem, bitrateUserEdited, batchOutputDir, batchEntries, batchActiveIndex, batchMediaOutputDir, batchResFitNoUpscale, batchFpsCapOnly, batchMode, batchHasVideo, validationError` | `studioMode`(0/1/2)=转码/抽帧/GIF；`inspectorTab`(0..4)=视频/音频/混音/画面特效/裁剪 |
| 85-99 | 运行态：`liveMixError, lastExportedPath, hasUnsavedChanges, loadingFile, commandCopied, mediaInfo, videoAutoFit, videoZoom, videoPanX/Y, pendingFirstFrame` | `mediaInfo` 是测试探测属性 |
| 101-116 | 画面特效：`vRotateDeg, vFlipH, vFlipV, reverseVideo, reverseAudio, vBrightness, vContrast, vSaturation, vFilterPreset, vBlurRadius, vBlurAlgo, vSharpen, aspectMode, padColor` | 全部直接喂 `video_fx.frag` uniform |
| 118-138 | 混音：`eqBands[5], reverbPreset/Wet/DelayMs/Decay, comp*, limiter*, loudnorm*` | `onXxxChanged` 触发 `scheduleMixUpdate()` |
| 140-158 | 预览/裁剪：`startSec, endSec, mixPreviewEnabled, showOriginalVideo, compatProxyPath, posterImagePath, compatFallbackTried, videoFrameReady, showingReversePreview, reversePreviewPath, savedPosBeforeReverse, pendingSeekMs, pendingResumeMs, useHwDecode, gifLoopCount, targetSizeMbText` | |
| 160-200 | 派生（只读）：`isGifInput, bypassVisualFx, activePlaybackPath, sourceDispW/H, previewSizeInfo, audioMixActive, vFilterModeInt` | `sourceDispW/H`、`previewSizeInfo` 依赖 `videoSurface.sourceRect`（跨块！见 §4.4） |
| 201-236 | 批量/容器：`batchFrameMode, frameTimestampSec, previewMuted, containerList, selectedContainer, videoContainers, audioContainers, videoCodecOptions, audioCodecOptions, scaleAlgoOptions, syncingCodecs, allowVideoTools, audioOnlyOutput, allowVideoFx, batchMeta, containerPickerVisible, syntheticVideoActive` | `audioOnlyOutput`/`allowVideoFx`/`containerPickerVisible`/`syntheticVideoActive` 被测试读写 |
| 238-306 | 音量与响度派生：`masterVolumeMuted, masterVolumeDb`（读 `volumeSlider.value`）、`resPresets, fpsOptions`、`presetOptions, pixFmtOptions, videoCap, audioCap, threadLimitVal…`、`audioRateModeIdx…aacProfile`、`threadLimitOptions, cpuPriorityOptions, audioBitrateOptions, sampleRateOptions, channelOptions, frameFormats, eqLabels, eqPresets, reverbPresets, vFilterList` | **`volumeSlider` 是混音页 id（:6069）**，见 §4.4 |
| 446-478 | 字幕状态：`subtitleRevision, embeddedSubtitleStreams, subtitleCueCache, subtitleCues, subtitleCueKey, subtitleSubCues, subtitleSubCueKey, subtitlePreviewText, subtitlePreviewSubText, subtitleMainTrackIndex, subtitleSubTrackIndex, subtitlePreviewStyle, subtitlePreviewSubStyle, subtitlePlanReasonTokens, subtitleColorTarget` + 4 个只读派生 `subtitleApiReady, subtitleBurnMode, subtitleSoftMode, subtitlePanelActive, subtitlePanelMode, subtitleTrackCount, subtitleLanguageCodes` | 后 6 个全部读 `subtitleModeBox.currentIndex` / `subtitleTrackModel.count`（跨块） |
| 479-543 | 编码器约束：`codecConstraints, codecConstraintHint, codecResolutionLocked, codecFpsLocked, codecAudioLocked, combinationError` | `combinationError` 内调用 `convertPage.combinationValidationOpts()` 与 `ffmpeg.validateCombinationItems()` |
| 545-638 | 6 个 `Connections`：`i18n.onLocaleChanged`、`mediaPlayer` 位置、`taskQueue` 完成、`ffmpeg.previewReady/compatProxyPoster/liveMixError/compatProxyReady` + 8 个 `onXxxChanged` 薄处理器（`onSourceDispWChanged` 等） | 依赖 `videoViewport.width`、`mediaPlayer` |
| 640-1490 | **字幕函数簇**（`defaultSubtitleStyle` … `openSubtitleFont`，共 ~34 个函数） | 全部只碰 page 成员 + `subtitleTrackModel` + `ffmpeg.subtitleCues` |
| 1489-1780 | 编码器/容器 UX：`refreshLocalizedOptions, setEqBand, markParamsDirty, parseTimeInput, trimTotalSec, trimValidationError, applyTrimStart, applyTrimEnd, requestClearLoadedFile, hasActiveMixingFx, currentMixOpts, effectiveMixOutVolume, syncLiveMixAudio, seekToMs, loadPlaybackSource, renderReversePreview, exitReversePreview, computeVideoFitScale, resetVideoView, setVideoZoom, isAspectMismatch, togglePlayback, currentContainer, selectContainer` | 读写 `videoViewport`、`previewVolSlider`、`mediaPlayer` |
| 1780-2170 | 编码器同步：`selectedVideoCodecId, retroSpecHint, selectedAudioCodecId, selectedScaleAlgoId, resolvedFps, presetIndexForSize, fpsIndexForValue, applySyntheticVideoDefaults, defaultVideoBitrateForInfo, effectiveBatchVideoBitrate, resolvedAudioBitrate, resolvedSampleRate, findCodecIndex, defaultVideoCodecIndex, selectVideoCodecById, selectAudioCodecById, applyCodecConstraints, syncPresetsForCodec, localizedPresetLabel, syncAudioCodecCapabilities, localizedCodecLabel, syncCodecsForContainer` | 读 `videoCodecBox, audioCodecBox, resPresetBox, customWidthField, customHeightField, customFpsField, speedPresetBox, pixFmtBox, crfSlider, scaleAlgoBox, fpsBox, hlsTimeField, hlsListSizeField, hlsSegmentTypeBox, rateModeBox, vBitrateField, threadLimitSpin, aBitrateBox, sampleRateBox, channelsBox, customSampleRateField, customABitrateField, faststartSwitch, stripMetaSwitch, extraArgsField, volumeSlider, vCropX/Y/W/H` |
| 2170-2470 | 载入/清空/批量：`requestLoadInputFile, loadInputFile, clearLoadedFile, resolveBatchItemSize, resolveBatchItemFps, previewBatchItem, loadInputFiles, removeBatchItem, computeBatchOutputPath, pickFallbackCodec` | 还会重置上面那批控件（`:2224-2259` 是「一次清空 30+ 控件」的巨型赋值块） |
| 2471-2995 | 参数/估算/入队：`buildBatchArgsForEntry, reserveUniqueOutputPath, enqueueBatchTasks, applyPreset, currentOutputExt, stripPathExt, applyOutputStem, updateOutputSuggestion, resolvedTargetSize, currentArgs, effectiveDuration, formatFileSize, formatBitrate, isExplicitHwCodec, effectiveVideoCodecName, estimateAudioBitrateKbps, estimateForTargetSize, enqueueCurrentTask, browseInput` | **逻辑核心**，`currentArgs()` 被测试反复调用 |
| 2996-3072 | 6 个 `Timer`（`commandCopyTimer, firstFrameTimer, seekDebounce, liveMixDebounce, liveMixErrorTimer, subtitlePreviewTimer`）+ `ListModel subtitleTrackModel` | |
| 3074-3098 | `scheduleMixUpdate()` + 18 个 `onXxxChanged: scheduleMixUpdate()` | |
| 3099-3101 | `readonly property double playerDurMs`（读 `mediaPlayer.duration`） | 被走带条/时间轴用 |
| 3103-3167 | `MediaPlayer mediaPlayer` + `AudioOutput` + `onPositionChanged/onMediaStatusChanged` | `videoOutput: videoSurface`（跨块）、`volume:` 读 `previewVolSlider.value` |
| 3169-3197 | `ColorPickerPopup padColorPicker`、`ColorPickerPopup subtitleColorPicker`、`FontPicker fontPicker` | 被字幕面板/画面特效调用（跨块） |

### 4.2 子区块（按布局结构 + 注释分隔）

| 行号 | 区块（根类型） | 职责 | 外部 id 依赖 |
|---|---|---|---|
| 3199-3224 | 顶部模式条 `Rectangle` | 标题 + 转码/抽帧/GIF 三按钮 + 批量加文件/清空/替换 | — |
| 3226 | 分隔线 | | |
| 3229-6727 | `RowLayout` 左右分栏 | | |
| 3234-3942 | 左栏 `Item` | 预览播放器 + 时间轴 | |
| 3240-3269 | `validationError` 横幅 `Rectangle` | 参数错误提示（可关闭） | — |
| 3271-3303 | 实时混音错误 toast `Rectangle` | `liveMixError` 琥珀色提示 | — |
| 3305-3370 | 媒体信息条 `Rectangle`（`Flow`） | 容器/大小/时长/码率 + 视频/音频摘要 | — |
| 3372-3797 | `videoViewport` `Rectangle` | 预览视口（圆角/裁剪/暗底） | — |
| 3372-3396 | 空态提示 `ColumnLayout` | 拖放图标 + 提示 + 浏览按钮 | — |
| 3399-3417 | 平移/滚轮缩放 `MouseArea`（`z:1`） | 拖动平移、滚轮 1.15×、单击播放/暂停 | — |
| 3420-3687 | `videoStage` `Item`（`z:2`） | **有界 FBO 视频舞台**：外层缩放/翻转、内层旋转+FX+裁剪遮罩 | `vCropX/Y/W/H`（:3519-3522、3542-3545） |
| 3446-3455 | `videoInner` 旋转层 | `Rotation` 走 `vRotateDeg` | |
| 3459-3515 | `VideoOutput videoSurface` + `layer.enabled` + 两个 `ShaderEffect` | `qrc:/shaders/video_fx.frag.qsb` | |
| 3493-3515 | 兼容代理首帧海报 `Image` | `posterImagePath` | |
| 3518-3652 | 交互裁剪框 `Item videoCropOverlay` | 暗色遮罩 + 九宫格 + 4 角把手（Ctrl/Shift/Alt 锁比例） | |
| 3657-3686 | 2× `SubtitleCueOverlay`（`subtitlePreviewOverlay`/`…SubOverlay`） | 字幕烧录近似预览（主/副双语） | |
| 3689-3707 | 纯音频占位 `ColumnLayout` | 音符图标 + 文件名 + 音频摘要 | |
| 3709-3748 | 预览状态药丸 `Rectangle`（`z:30`，左上） | 代理构建/预览渲染/反色预览/实时混音 | |
| 3750-3796 | 原片开关 + 缩放条 `Rectangle`（`z:30`，右上） | `showOriginalVideo`、1:1、缩放、Reset | |
| 3799-3910 | 走带条 `Card` | 播放/时间/进度 `seekSlider`/静音/音量 `previewVolSlider` + 单段裁剪时间轴 + 反色预览 + 抓帧 | `mediaPlayer` |
| 3912-3921 | 技术探针条 `RowLayout` | 文件名 / 分辨率·fps / V: / A: | — |
| 3923-3940 | `BatchFileStrip` | 批量文件条（已有组件） | — |
| 3944 | 竖分隔线 | | |
| 3947-6727 | 右栏 `Rectangle`（`Layout.preferredWidth: 364`） | 4 Tab 专业检视器 | |
| 3956-3966 | Tab 药丸 `Flow` | 视频/音频/混音/画面特效/裁剪（`inspectorTab` 0..4） | |
| 3970-6647 | `ScrollView inspectorScroll` | 检视器滚动容器 | |
| 3985-6504 | **MODE 0 转码** `ColumnLayout` | | |
| 3994-4307 | 输出容器双列选择器 `ColumnLayout`（`containerPopup`） | 视频/音频两列 `Flow` + 不推荐徽标 + `HelpToolTip` | 局部 `containerTrigger/containerPopup/videoContList/audioContList` |
| 4310-5803 | **子 Tab 0：视频编码** `ColumnLayout` | | |
| 4317-4381 | 硬解 `Card hwDecodeCard` | `useHwDecode` + 实际硬解器名 | |
| 4383-4415 | 合成视频提示 + 视频编码器 `videoCodecBox` + 约束提示 | | `videoCodecBox` |
| 4417-4420 | `readonly property bool encodingVideo` | **`parent.encodingVideo` 的源头**（30+ 子块引用） | |
| 4423-4515 | HLS 播放列表控件 | `hlsTimeField/hlsListSizeField/hlsSegmentTypeBox` | |
| 4518-5208 | 字幕轨道编辑器 `ColumnLayout subtitlePanel` | 模式选择 `subtitleModeBox` + 添加文件/内嵌轨 + 计划原因 + `Repeater subtitleTrackRepeater` | `subtitleModeBox`、`subtitleTrackModel` |
| 4654-5207 | 轨道卡片 delegate `Rectangle subtitleTrackRow` | 语言/标题/模式/样式摘要 + 内联样式编辑器 | 通过 `convertPage.*` 调用 ~30 个函数 |
| 4862-5207 | 内联样式编辑器 `ColumnLayout styleEditorBox`（`objectName: subtitleStyleEditor`） | 字体/字号/颜色/描边/阴影/背景框/边距/对齐 | `subtitleColorPicker`、`fontPicker` |
| 5210-5294 | 内嵌字幕轨 `Popup embeddedSubtitlePopup` | 列出 `embeddedSubtitleStreams` | |
| 5296-5351 | 码率控制 `rateModeBox` + CRF `crfSlider` + 码率 `vBitrateField` | | 三者都被逻辑读写 |
| 5354-5458 | 目标体积估算 `Card targetSizeEstimator` | `est` 绑定依赖 ~20 个控件/属性 | `crfSlider/vCropW/vCropH/aBitrateBox/sampleRateBox/channelsBox/fpsBox/customWidthField/customHeightField/customFpsField/resPresetBox/videoCodecBox/audioCodecBox` |
| 5460-5533 | 分辨率 `resPresetBox` + 自定义宽高 + 批量不放大 + 画面适配 | | `resPresetBox/customWidthField/customHeightField` |
| 5535-5591 | 帧率 `fpsBox/customFpsField` + 缩放算法 `scaleAlgoBox` + 编码速度 `speedPresetBox` + 像素格式 `pixFmtBox` | | 四者都被逻辑读写 |
| 5593-5745 | 并行/CPU 资源 `Card` | 线程数 `threadLimitSpin`、CPU 优先级、Row-MT、Tile、rav1e、FFV1 slices | `threadLimitSpin` |
| 5747-5802 | MP4 faststart `RowLayout` | `faststartSwitch` + 问号说明 | `faststartSwitch` |
| 5806-6000 | **子 Tab 1：音频** `ColumnLayout` | 编码器 `audioCodecBox`、码率 `aBitrateBox/customABitrateField`、采样率 `sampleRateBox/customSampleRateField`、声道 `channelsBox`、CBR/VBR、FLAC 压缩、Opus、AAC Profile | 6 个控件被逻辑读写 |
| 6003-6286 | **子 Tab 2：混音** `ColumnLayout mixTabCol` | 主音量 `volumeSlider` + 5 段 EQ + 混响 + 压缩/限制/响度 | `volumeSlider` |
| 6289-6441 | **子 Tab 3：画面特效** `ColumnLayout` | 旋转/翻转/裁剪 `vCropX/Y/W/H`/色彩/滤镜/模糊/锐化 | `vCropX/Y/W/H` |
| 6444-6503 | **子 Tab 4：裁剪与高级** `ColumnLayout` | 起止时间、视频/音频反色、`stripMetaSwitch`、`extraArgsField` | 三者被逻辑读写 |
| 6507-6584 | **MODE 1 抽帧** `ColumnLayout` | 时间戳、批量帧、前缀、格式 `frameFmtBox`、质量、宽高、缩放算法 | `batchFpsField/framePrefixField/frameFmtBox/frameQualitySlider/frameWField/frameHField/frameScaleBox` |
| 6587-6643 | **MODE 2 GIF** `ColumnLayout` | FPS `gifFpsSlider`、宽度 `gifWidthField`、循环、缩放算法 `gifScaleBox` | 三者被逻辑读写 |
| 6649-6726 | 右栏底部「输出路径」`ColumnLayout` | 输出名 `AppTextField` + 扩展名徽标 `mediaExtBadge` + 选目录 | — |
| 6729 | 分隔线 | | |
| 6731-6812 | 底部任务坞 `Rectangle`（`dockCol`） | 进度条 + 组合错误 + `ffmpeg.formatCommand(currentArgs())` + 复制命令 + 打开/定位 + 入队按钮 | — |

### 4.3 目标组件划分（新目录 `qml/pages/convert/`）

| 新文件 | 来源行号 | 行数 | 职责 | 根类型 | 对外 API |
|---|---|---:|---|---|---|
| `ConvertModeBar.qml` | 3199-3224 | ~32 | 顶部模式条 | `Rectangle` | `required property var page`（用 `studioMode/allowVideoTools/batchMode/inputPath/updateOutputSuggestion()/browseInput()/requestClearLoadedFile()`） |
| `ConvertInfoStrip.qml` | 3305-3370 | ~72 | 媒体信息条 | `Rectangle` | `required property var mediaInfo`、`required property string inputPath`、`required property var page`（`formatFileSize/formatBitrate`） |
| `ConvertVideoStage.qml` | 3420-3687 | ~285 | GPU 视频舞台 + 裁剪框 + 字幕近似层 | `Item` | `required property var page`；**另导出** `readonly property alias surface: videoSurface`、`readonly property alias stageWidth/stageHeight`（给 `sourceDispW/H`/`previewSizeInfo`/`MediaPlayer.videoOutput` 用） |
| `ConvertPreviewOverlays.qml` | 3709-3796 | ~96 | 状态药丸 + 原片/缩放条 | `Item`（子项用原有 anchors） | `required property var page` |
| `ConvertTransportBar.qml` | 3799-3910 | ~120 | 走带 + 裁剪时间轴 + 反相预览 + 抓帧 | `Card` | `required property var page`；导出 `readonly property alias seekSlider`、`readonly property alias volumeSlider: previewVolSlider` |
| `ConvertContainerPicker.qml` | 3994-4307 | ~330 | 双列容器选择器 | `ColumnLayout` | `required property var page`（`videoContainers/audioContainers/currentContainer()/selectContainer()/selectedContainer/containerPickerVisible`） |
| `ConvertVideoSourceSection.qml` | 4317-4420 | ~112 | 硬解卡 + 合成提示 + 视频编码器 + 约束提示 + `encodingVideo` | `ColumnLayout` | `required property var page`；`readonly property alias encodingVideo`、`readonly property alias codecBox: videoCodecBox` |
| `ConvertHlsSection.qml` | 4423-4515 | ~100 | HLS 三参数 | `ColumnLayout` | `required property var page`；导出 `readonly property alias hlsTimeField/hlsListSizeField/hlsSegmentTypeBox` |
| `ConvertSubtitleSection.qml` | 4518-4653 + 5208 | ~150 | 字幕面板壳（标题/模式/按钮/状态/Repeater） | `ColumnLayout` | `required property var page`；导出 `readonly property alias modeBox: subtitleModeBox`、`readonly property alias repeater: subtitleTrackRepeater`、`property var trackModel`（外部传入 `page.subtitleTrackModel`） |
| `ConvertSubtitleTrackCard.qml` | 4654-4861 | ~215 | 单条字幕轨卡片（语言/标题/模式/摘要 + 展开按钮） | `Rectangle`（`objectName: "subtitleTrackRow"`） | `required property var page`、`required property int trackIndex`、`required property bool styleExpanded`、`required property var model role` 走 delegate 上下文；子组件放 `ConvertSubtitleStyleEditor` |
| `ConvertSubtitleStyleEditor.qml` | 4862-5207 | ~350 | 内联 ASS 样式编辑器（字体/字号/描边/阴影/背景框/边距/9 宫格对齐） | `ColumnLayout`（`objectName: "subtitleStyleEditor"`） | `required property var page`、`required property int trackIndex`、`required property var style`、`signal styleEdited(string key, var value)` |
| `ConvertEmbeddedSubtitlePopup.qml` | 5210-5294 | ~90 | 内嵌字幕轨选择弹窗 | `Popup` | `required property var page`、`required property var streams`、`signal trackChosen(var stream)` |
| `ConvertRateControlSection.qml` | 5296-5351 | ~60 | 速率控制 + CRF + 目标码率 | `ColumnLayout` | `required property var page`；导出 `readonly property alias rateModeBox`、`readonly property alias crfSlider`、`readonly property alias bitrateField: vBitrateField` |
| `ConvertTargetSizeCard.qml` | 5354-5458 | ~112 | 目标体积 → 建议码率 | `Card`（`objectName: "targetSizeEstimator"`） | `required property var estimate`（页面算好传入）、`required property string sizeText`、`signal sizeEdited(string)` |
| `ConvertResolutionSection.qml` | 5460-5533 | ~80 | 分辨率预设 + 自定义宽高 + 适配策略 | `ColumnLayout` | `required property var page`；导出 `readonly property alias presetBox: resPresetBox`、`readonly property alias widthField: customWidthField`、`readonly property alias heightField: customHeightField` |
| `ConvertFpsSection.qml` | 5535-5591 | ~62 | 帧率 + 缩放算法 + 编码速度 + 像素格式 | `ColumnLayout` | `required property var page`；导出 `readonly property alias fpsBox`、`readonly property alias customFpsField`、`readonly property alias scaleAlgoBox`、`readonly property alias speedPresetBox`、`readonly property alias pixFmtBox` |
| `ConvertParallelismCard.qml` | 5593-5745 | ~160 | 线程/CPU 优先级/Tile/rav1e/FFV1 | `Card` | `required property var page`；导出 `readonly property alias threadSpin: threadLimitSpin` |
| `ConvertFaststartRow.qml` | 5747-5802 | ~60 | MP4 faststart 开关 | `RowLayout` | `required property var page`；导出 `readonly property alias toggle: faststartSwitch` |
| `ConvertAudioSection.qml` | 5806-6000 | ~205 | 音频编码完整面板 | `ColumnLayout` | `required property var page`；导出 `audioCodecBox/aBitrateBox/customABitrateField/sampleRateBox/customSampleRateField/channelsBox` 六个 alias |
| `ConvertMixSection.qml` | 6003-6286 | ~295 | 音量 + EQ + 混响 + 动态 | `ColumnLayout` | `required property var page`；导出 `readonly property alias volumeSlider`、`readonly property alias encodingAudio` |
| `ConvertVideoFxSection.qml` | 6289-6441 | ~160 | 旋转/翻转/裁剪/色彩/滤镜 | `ColumnLayout` | `required property var page`；导出 `readonly property alias cropX/cropY/cropW/cropH` |
| `ConvertTrimSection.qml` | 6444-6503 | ~65 | 起止时间 + 反色 + 高级参数 | `ColumnLayout` | `required property var page`；导出 `readonly property alias stripMetaSwitch`、`readonly property alias extraArgsField` |
| `ConvertFramesMode.qml` | 6507-6584 | ~84 | 抽帧模式面板 | `ColumnLayout` | `required property var page`；导出 7 个控件 alias |
| `ConvertGifMode.qml` | 6587-6643 | ~62 | GIF 模式面板 | `ColumnLayout` | `required property var page`；导出 `gifFpsSlider/gifWidthField/gifScaleBox` |
| `ConvertInspectorTabs.qml` | 3956-3966 | ~28 | 5 个 Tab 药丸 | `Flow` | `required property int currentTab`、`required property bool allowVideoFx`、`signal tabActivated(int)` |
| `ConvertOutputPathFooter.qml` | 6649-6726 | ~84 | 输出路径/扩展名/选目录 | `ColumnLayout` | `required property var page` |
| `ConvertExportDock.qml` | 6731-6812 | ~90 | 进度 + 命令行 + 复制 + 入队 | `Rectangle` | `required property var page` |
| `ConvertPlayback.qml` | 2996-3167（Timers + `MediaPlayer` + `AudioOutput`） | ~190 | 播放管线与 6 个定时器 | `Item`（`visible:false`，只为承载非可视子对象） | `required property var page`、`property Item videoOutputItem`、导出 `readonly property alias player: mediaPlayer` |
| `ConvertStylePickers.qml` | 3169-3197 | ~35 | 调色板 + 字幕调色 + 字体选择器 | `Item` | `required property var page`；导出 `readonly property alias colorPicker/subtitleColorPicker/fontPicker` |
| `ConvertStateParams.qml` | 57-158、201-236、308-445（无 id 依赖的部分） | ~300 | 参数状态（`QtObject`） | `QtObject` | 只有属性；页面用 `property alias` 逐个转发 |
| `ConvertStateDerived.qml` | 160-200、238-306、446-543（依赖控件 id 的部分） | ~180 | 派生只读状态（`QtObject`） | `QtObject` | `property var page` + 组件引用（`codecBox`…），页面 alias 转发 |
| `ConvertSubtitleLogic.js` | 640-1490 | ~860 | 字幕 helper 纯函数 | `.js` | `function f(page, …)`（**无 `i18n.tr`**） |
| `ConvertCodecLogic.js` | 1489-2170 | ~690 | 编码器/容器/预设同步 | `.js` | 同上 |
| `ConvertFileLogic.js` | 2170-2470 | ~300 | 载入/清空/批量 | `.js` | 同上 |
| `ConvertArgsLogic.js` | 2471-2995 | ~530 | 参数拼接/估算/入队/浏览 | `.js` | 同上 |
| `ConvertPage.qml`（收缩后） | — | ~340 | imports + 属性 alias/函数转发 + 三层组装 | `ColumnLayout` | 保持 §2.3/§2.4 全部符号 |

### 4.4 ConvertPage 的 49 个「逻辑 ↔ 控件」强耦合点（拆分必读）

页面逻辑区（行号 < 3100）直接读写下列 UI 控件 id，**这就是必须用 `property alias` 暴露的原因**：

实测 **49 个**（27 个单行内联 `id: x;` + 22 个独立 `id:` 行），下表按组件归并：

| 控件 id（定义行） | 逻辑区引用行 | 归属新组件 |
|---|---|---|
| `subtitleTrackModel`(3071) | 473,676,678,726,727,736,737,744,745,819,820,892… (59 处) | 留在页面（`ListModel` 是页面数据） |
| `mediaPlayer`(3104) | 551,569,574,576,577,613,614,1477,1480,1626,1627,1640… (60 处) | `ConvertPlayback.qml`（alias `player`） |
| `videoSurface`(3459) | 165,166,168,169 | `ConvertVideoStage.qml`（alias `surface`） |
| `videoViewport`(3373) | 621,627,631,632,1748 | 留在页面（左栏局部 id） |
| `previewVolSlider`(3830) | 1622（`effectiveMixOutVolume`） | `ConvertTransportBar.qml`（alias `volumeSlider`） |
| `inspectorScroll`(3971) | 858,860（`scrollSubtitleTrackIntoView`） | **必须留在页面**（几何断言 §2.5-3） |
| `videoCodecBox`(4395) | 485,1793,1919,1922,2149 | `ConvertVideoSourceSection` |
| `hlsTimeField/ListSizeField/SegmentTypeBox`(4450/4474/4498) | 1250-1252,2248-2250,2592-2594,2802-2804 | `ConvertHlsSection` |
| `subtitleModeBox`(4551) | 469-472,929,930,1066,1069,1102,1124,1125,1150… (15 处) | `ConvertSubtitleSection`（alias `modeBox`） |
| `subtitleTrackRepeater`(4651) | 878,880 | 同上（alias `repeater`） |
| `rateModeBox`(5306) | 1239,1991,2237,2515,2728 | `ConvertRateControlSection` |
| `vBitrateField`(5341) | 1241,1871,2240,2381,2517,2730 | 同上（alias `bitrateField`） |
| `crfSlider`(5328) | 1240,1997-2000,2238,2516,2645… (11 处) | 同上 |
| `resPresetBox`(5469) | 174,177,1845,1847,1952,1954,2234,2706 | `ConvertResolutionSection` |
| `customWidthField`(5485) | 179,1955,2267,2270,2709 | 同上 |
| `customHeightField`(5491) | 180,1956,2268,2271,2709 | 同上 |
| `fpsBox`(5545) | 1817,1849,1851,1959,2235 | `ConvertFpsSection` |
| `customFpsField`(5565) | 1819,2236 | 同上 |
| `scaleAlgoBox`(5532) | 1814 | 同上 |
| `speedPresetBox`(5556) | 2006,2007,2015,2027,2519,2520,2731,2732 | 同上 |
| `pixFmtBox`(5590) | 1244,1245,1974,1975,1987,2241,2546,2547 | 同上 |
| `threadLimitSpin`(5621) | 2261 | `ConvertParallelismCard` |
| `faststartSwitch`(5776) | 2257,2582,2794 | `ConvertFaststartRow` |
| `audioCodecBox`(5816) | 1813,1931,1934,2160,2663 | `ConvertAudioSection` |
| `aBitrateBox`(5873) | 1877,2242 | 同上 |
| `customABitrateField`(5883) | 1879,2245 | 同上 |
| `sampleRateBox`(5979) | 1884,1961,2243 | 同上 |
| `channelsBox`(5989) | 1243,1963,2244,2562,2774,2867,2868 | 同上 |
| `customSampleRateField`(5997) | 1886,2246 | 同上 |
| `volumeSlider`(6069) | 305,306,2224 | `ConvertMixSection` |
| `vCropX/Y/W/H`(6348-6351) | 1683-1686,2229,2739-2742,2901-2902 | `ConvertVideoFxSection` |
| `stripMetaSwitch`(6491) | 2258,2583,2795 | `ConvertTrimSection` |
| `extraArgsField`(6501) | 2259,2595,2805 | 同上 |
| `batchFpsField/framePrefixField/frameFmtBox/frameQualitySlider/frameWField/frameHField/frameScaleBox`(6542-6582) | 2814,2808-2811,2817 | `ConvertFramesMode` |
| `gifFpsSlider/gifWidthField/gifScaleBox`(6627-6641) | 2485,2486,2821,2822 | `ConvertGifMode` |
| `subtitleColorPicker`(3176)/`fontPicker`(3191) | 1498/1505 | `ConvertStylePickers` |

**结论**：这 49 个 alias 必须在页面内一次性建立（一个「控件注册表」块，约 55 行），
之后页面逻辑里的 `xxx.yyy` 统一改成 `<section>.alias.yyy`。改法机械但量大，
建议**只改被脚本引用的那 35 处**，其余块内引用保持不动。

### 4.5 `parent.encodingVideo` 的处理

`4317-5802` 区间有 30+ 处 `parent.encodingVideo`（例：`:5316/5332/5360/5461/5482/5498/5508/5526/5595`）。
拆成组件后 `parent` 变成组件内部的直接父级，语义必变。统一做法：
在**每个**新组件根上重新声明
```qml
readonly property bool encodingVideo: page.selectedVideoCodecId() !== "none"
                                      && page.selectedVideoCodecId() !== "copy"
                                      && !ffmpeg.isAudioOnlyContainer(page.currentContainer())
```
并把块内 `parent.encodingVideo` 改成 `encodingVideo`（同一表达式，行为等价）。
`ConvertVideoSourceSection` 里那份（4417-4420）保持原名，供内部 3 个子块用。

---

## 5. `qml/pages/PicturesPage.qml`（3224 行）

### 5.1 顶部声明

| 行号 | 内容 |
|---|---|
| 1-6 | `import`（`../components`、`ScaleAlgoLabels.js`） |
| 7-9 | 根 `RowLayout { id: picturesPage; spacing: 0 }` |
| 11-12 | `property var confirmDialog`、`signal convertToVideo(string path)`（MainWindow 接 `openInConvert(path,"gif_to_video")`） |
| 15-30 | 输出/批量：`inspectorTab, inputPath, outputPath, userEditedOutputStem, lastExportedPath, batchFiles, batchActiveIndex, batchOutputDir, batchMode, batchScaleMode, batchScalePercent, batchMaxLongEdge, imageMeta, largeImageMode` |
| 31-42 | 格式/对照/视图：`formatIndex, compareSideBySide, hasUnsavedChanges, commandCopied, autoFit, zoomScale, panX, panY` |
| 43-52 | 交互工具：`canvasTool, brushSizePx, brushSmartMode, brushSensitivity, userPickedKeyColorInPpt, activeStrokePoints, activeStrokeKeep, strokeDrawing, hoverSampleColor` |
| 54-66 | 裁剪：`cropEnabled, cropX, cropY, cropW, cropH, cropAngle, showCropFrame, cropFrameEditing`（`cropFrameEditing = cropEnabled && !batchMode && inspectorTab===1 && showCropFrame`） |
| 68-73 | 抠图区域框：`useRegionBox, regionX, regionY, regionW, regionH, showPptOverlay` |
| 76-89 | 旋转/圆角：`rotateDeg, flipH, flipV, cornerRadius, rotateScale, rotateCropOverflow, rotateAlgo, cornerFollowRotation` |
| 91-99 | 抠图：`mattingMode, keyColor, mattingTolerance, mattingFeather, alphaFillMode, alphaFillColor` |
| 101-107 | 滤镜：`filterPreset, blurRadius, blurAlgo, sharpen, tintColor, tintStrength, vignette` |
| 110-121 | 色彩/尺寸：`brightness, contrast, saturation, hueShift, keepAspect, userEditedExportSize, userScaleX, userScaleY, exportAnimated, formatModel` |
| 122-158 | 选项表：`scaleAlgoOptions, icoSizesList, gifStatsMode, gifMaxColors, gifDither, gifBayerScale, gifReserveTransparent, gifLoop, pngCompression, pngColorMode, webpLossless, webpMethod, jpgSubsampling, jpgProgressive, stripMetadata, avifSpeed, avifBitDepth, tiffCompression, tgaRle, jp2Lossless, exrCompression` |
| 160-207 | 只读选项模型：`gifStatsOptions, gifDitherOptions, pngColorOptions, jpgSubOptions, tiffCompOptions, exrCompOptions, colorPickerTarget, presetFilterList` |
| 209-235 | `currentFormat/supportsAnimatedFormat/isNonAlphaFormat/outputMayHaveTransparency` |
| 236-311 | 视图数学：`stageImgW/H, computeFitScale, currentBrushRadiusNorm, currentBrushDisplayDiameter, mapToSourceNorm, handleCanvasWheel` |
| 312-485 | 缩放/裁剪/旋转数学：`resetViewToFit, setZoom, refreshPreviewImmediate, schedulePreview, selectedScaleAlgoId, addIcoSize, removeIcoSize, applyCropRatio, effectivePostCropWidth/Height, effectiveWholeRotateDeg, stepQuarterRotation, rotatedSizeFor, effectiveBaseWidth/Height, syncExportSizeToCrop, batchDisplayItems` |
| 502-657 | 导出：`buildOptions`（110 行，逐格式编码参数）、`exportCommand, buildBatchOptions, enqueueImageExport, requestLoadInputFile` |
| 658-919 | 文件与命名：`formatFileSize, previewBatchItem, loadInputFile, loadInputFiles, removeBatchItem, reserveUniqueOutputPath, computeBatchOutputPath, requestClearLoadedFile, clearLoadedFile, selectFormat, stripPathExt, applyOutputStem, updateOutputSuggestion, resetEdits, browseInput` |
| 922-938 | `ColorPickerPopup imgColorPicker`（`tint`/`keyColor`/`alphaFill` 三目标） |
| 336-351 | `Timer commandCopyTimer`、`Timer previewDebounce`（页面逻辑引用） |
| 279-310 | 5 个 `Shortcut`（撤销/重做等，均引用 `picturesPage`） |
| 326-334 | `Connections`（`onMattingModeChanged` 等：关掉抠图立即收起画笔） |

### 5.2 子区块

| 行号 | 区块（根类型） | 职责 | 外部 id（跨块） |
|---|---|---|---|
| 941-1790 | 左栏 `Item` | 交互画布 | `imgColorPicker`(922) |
| 945-1789 | 视口容器 `Rectangle` | | |
| 956-978 | 空态提示 `ColumnLayout` | 图标 + 提示 + 浏览 | — |
| 980-1529 | `singleViewport` `Item` | 单图视口（1:1 缩放/平移） | 页面逻辑引用 `singleViewport`(243,244,255,260,316,317) |
| 998-1048 | 棋盘格 `Canvas` | 透明底（锚定视口原点，缩放/平移不抖） | — |
| 1051-1087 | `MouseArea panZoomMouseArea` | 滚轮缩放 + 左/右/中键拖动 | — |
| 1090-1432 | `imgStage` `Item` | 图像容器（居中 + pan + 真 1:1） | — |
| 1097-1106 | `Image previewImg` | 预览位图（`image://imgpreview`） | 页面逻辑引用 `previewFrame`(316,317) |
| 1109-1193 | `MouseArea toolMouseArea` | 画笔/吸管坐标 → `page.mapToSourceNorm` | — |
| 1196-1353 | 裁剪浮层 `Item cropOverlay` | 旋转裁剪框 `cropFrameBox` + 暗幕 + 三分线 + 4 角把手 | `cropFrameBox`(1226) |
| 1358-1431 | 抠图区域框 `Rectangle mattingRegionOverlay` | 紫红遮罩 + 8 把手 | — |
| 1435-1472 | 笔画轨迹 `Canvas liveStrokeCanvas` | 实时笔迹（限视口大小） | — |
| 1475-1513 | 画笔光标环 `Item brushCursorOverlay` | WYSIWYG 尺寸/颜色指示 | — |
| 1516-1528 | 吸管取样色块 `Rectangle` | `hoverSampleColor` | — |
| 1532-1580 | 并排对照 `RowLayout` | 原图 / 处理后 | — |
| 1583-1640 | 顶部浮动条 `RowLayout` | 对照/画笔/缩放/重置 | — |
| 1643-1675 | 右下缩放工具条 `Rectangle` | `-` / 百分比 / `+` / reset | — |
| 1678-1739 | 底部信息条 `Rectangle` | 文件名/尺寸/大小 + 添加/清空/替换 | — |
| 1742-1768 | 载入告警 `Rectangle` | `imageService.loadWarning` | — |
| 1771-1788 | `BatchFileStrip` | 批量条 | — |
| 1792 | 竖分隔线 | | |
| 1795-3223 | 右栏 `Rectangle` | 6 Tab 检视器 | |
| 1805-1830 | Tab 药丸 `Flow`+`Repeater` | 6 个标签（索引 0..5） | — |
| 1833-1855 | 超大图转换模式提示 `Rectangle` | `largeImageMode` | — |
| 1857-3090 | `ScrollView` | 检视器滚动 | — |
| 1869-2511 | **TAB0 格式/缩放/ICO** `ColumnLayout` | 643 行，最大单块 | — |
| 1879-1894 | 格式下拉 | `formatModel/formatIndex` | — |
| 1897-1921 | 超大图快捷旋转卡 `Card` | ±90°/180° + H/V | — |
| 1924-1997 | 动图模式卡 `Card` | 静态/动图 + 帧滑块 | — |
| 2002-2081 | GIF 参数卡 `Card` | 调色板/颜色数/抖动/Bayer/透明/循环 | — |
| 2084-2113 | PNG 卡 | 位深/压缩 | — |
| 2116-2149 | WebP 卡 | 无损/力度/质量 | — |
| 2152-2177 | 共享导出卡 | `stripMetadata` | — |
| 2180-2205 | JPG 卡 | 色度抽样/渐进 | — |
| 2208-2231 | AVIF 卡 | 速度/位深 | — |
| 2234-2278 | TIFF/TGA/JP2/EXR 卡 | 压缩/RLE/无损 | — |
| 2281-2321 | Alpha 替换卡 | 纯色/棋盘 + 取色 | — |
| 2324-2354 | ICO 尺寸 chips | `icoSizesList` + 自定义输入 `customIcoField` | — |
| 2356-2367 | 质量滑条 | `qualitySlider` | — |
| 2369-2445 | 导出尺寸 `ColumnLayout` | 保持比例 + `widthField`(2400)/`heightField`(2423) | 页面逻辑引用 `widthField/heightField`(463,464,468,469,512,513) |
| 2448-2500 | 批量缩放策略 | 原尺寸/百分比/长边 | — |
| 2502-2510 | 缩放算法 | `scaleAlgoBox` | — |
| 2514-2640 | **TAB1 裁剪与旋转** `ColumnLayout` | 启用裁剪/比例/裁剪框角度/结果尺寸 | — |
| 2643-2789 | **TAB1 续：旋转/翻转/圆角** | 90° 步进、翻转、圆角、`rotateScale/rotateCropOverflow/rotateAlgo` | — |
| 2792-2931 | **TAB2 抠图** `ColumnLayout` | 模式三选一 + `mattingControls`（区域框/遮罩/画笔/大小/灵敏度/键色/色差/羽化） | — |
| 2934-3036 | **TAB3 滤镜** | 预设网格/模糊/锐化/着色/暗角 | — |
| 3039-3086 | **TAB4 色彩** | 亮度/对比度/饱和度/色相 | — |
| 3092-3221 | 底部导出页脚 `Rectangle` | 输出路径/扩展名 `picExtBadge`/打开/定位/命令行/导出按钮 | `commandCopyTimer`(337) |

### 5.3 目标组件划分（新目录 `qml/pages/pictures/`）

| 新文件 | 来源行号 | 行数 | 职责 | 根类型 | 对外 API |
|---|---|---:|---|---|---|
| `PicturesCheckerboard.qml` | 998-1048 | ~55 | 透明棋盘 | `Canvas` | `required property var page`（读 `settings` 棋盘色） |
| `PicturesPanZoomArea.qml` | 1051-1087 | ~40 | 滚轮缩放/拖动 | `MouseArea` | `required property var page` |
| `PicturesCropOverlay.qml` | 1196-1353 | ~165 | 旋转裁剪框 + 把手 | `Item` | `required property var page`、`readonly property alias frameBox: cropFrameBox`（`objectName` 仍是 `cropFrameBox`） |
| `PicturesMattingRegionOverlay.qml` | 1358-1431 | ~80 | 抠图区域框 | `Rectangle`（`objectName: "mattingRegionOverlay"`） | `required property var page` |
| `PicturesImageStage.qml` | 1090-1193 + 1432 | ~115 | 图像 + 工具 MouseArea（内嵌裁剪/抠图浮层实例） | `Item` | `required property var page`、`readonly property alias image: previewImg` |
| `PicturesStrokeLayer.qml` | 1435-1472 | ~42 | 笔迹层 | `Canvas` | `required property var page` |
| `PicturesBrushCursor.qml` | 1475-1528 | ~58 | 画笔光标环 + 吸管取样块 | `Item` | `required property var page` |
| `PicturesCompareSplit.qml` | 1532-1580 | ~52 | 并排原图/结果 | `RowLayout` | `required property var page` |
| `PicturesCanvasBar.qml` | 1583-1640 | ~62 | 顶部浮动工具条 | `RowLayout` | `required property var page` |
| `PicturesZoomToolbar.qml` | 1643-1675 | ~36 | 右下缩放条 | `Rectangle` | `required property var page` |
| `PicturesMetadataBar.qml` | 1678-1739 | ~66 | 底部文件信息 + 添加/清空/替换 | `Rectangle` | `required property var page` |
| `PicturesLoadWarning.qml` | 1742-1768 | ~30 | 载入告警 | `Rectangle` | `required property string text`、`signal dismissed()` |
| `PicturesFormatCard.qml` | 1879-1997 | ~125 | 格式下拉 + 快捷旋转 + 动图帧挑选 | `ColumnLayout` | `required property var page` |
| `PicturesFormatDetailCards.qml` | 2002-2278 | ~285 | GIF/PNG/WebP/共享/JPG/AVIF/TIFF-TGA-JP2-EXR 七张卡 | `ColumnLayout` | `required property var page` |
| `PicturesAlphaFillCard.qml` | 2281-2321 | ~45 | Alpha 替换 | `ColumnLayout` | `required property var page` |
| `PicturesIcoBuilder.qml` | 2324-2445 | ~130 | ICO 尺寸 + 自定义尺寸 + 质量 + 导出尺寸 | `ColumnLayout` | `required property var page`；`readonly property alias widthField/heightField` |
| `PicturesBatchResize.qml` | 2448-2500 | ~58 | 批量缩放策略 | `ColumnLayout` | `required property var page` |
| `PicturesTabCrop.qml` | 2514-2640 | ~132 | 裁剪与旋转（上半） | `ColumnLayout` | `required property var page` |
| `PicturesTabRotate.qml` | 2643-2789 | ~152 | 旋转/翻转/圆角（下半） | `ColumnLayout` | `required property var page` |
| `PicturesTabMatting.qml` | 2792-2931 | ~145 | 抠图（含 `objectName: "mattingControls"` 的子块） | `ColumnLayout` | `required property var page` |
| `PicturesTabFilters.qml` | 2934-3036 | ~108 | 滤镜 | `ColumnLayout` | `required property var page` |
| `PicturesTabColor.qml` | 3039-3086 | ~52 | 色彩 | `ColumnLayout` | `required property var page` |
| `PicturesExportFooter.qml` | 3095-3221 | ~132 | 输出/命令行/导出 | `Rectangle` | `required property var page` |
| `PicturesViewMath.js` | 236-311、312-485 的纯数学部分 | ~200 | 缩放/裁剪/旋转几何 | `.js` | `function f(page, …)` |
| `PicturesOptions.js` | 502-657 | ~160 | `buildOptions`/`buildBatchOptions` | `.js` | 同上（内部无 `i18n.tr`） |
| `PicturesFiles.js` | 658-919 | ~260 | 载入/批量/命名/输出建议 | `.js` | 同上 |
| `PicturesPage.qml`（收缩后） | — | ~350 | 属性 + 转发 + 组装 | `RowLayout` | 保持 §2.3/§2.4 |

**注意**：`singleViewport` 与 `previewFrame` 被页面逻辑（`stageImgW/H`、`computeFitScale`、`mapToSourceNorm`、
`handleCanvasWheel`）读取 → 这两个 id 所属的 `PicturesImageStage`/视口壳需要导出
`readonly property alias viewportItem: singleViewport` 与 `readonly property alias previewItem: previewFrame`，
页面逻辑改成 `canvas.viewportItem.width` 等（共 6 处）。
`widthField/heightField`（2400/2423）被 `syncExportSizeToCrop`/`buildOptions` 读写（6 处）→ 从
`PicturesIcoBuilder` 导出同名 alias，页面写 `icoBuilder.widthField.text`。

---

## 6. `qml/pages/DocumentsPage.qml`（1703 行）

### 6.1 顶部声明

| 行号 | 内容 |
|---|---|
| 1-5 | `import`（`../components`） |
| 7-8 | 根 `RowLayout { id: docsPage }` |
| 10-12 | `signal openSettings()`、`property var confirmDialog` |
| 13-43 | 文件与预览：`inputPath, outputPath, userEditedOutputStem, lastExportedPath, batchFiles, batchActiveIndex, batchOutputDir, batchMode, previewText, previewPlainText, previewPageText, previewTableRows, previewTableCols, sheetSelRow, sheetSelCol, activeSelectedText, previewCopied, previewMode, previewImageUrl, previewPageCount, previewPageIndex, pdfZoom, pdfPanX, pdfPanY, pdfTextOverlay, richPreviewActive` |
| 41-63 | 防抖：`previewPending, previewPendingPage, lastPreviewKey, lastPreviewData, previewChunks` |
| 65-108 | 目标格式：`targetFormats, targetIndex, showAllFormats, primaryFormatSet, formatPartitions, missingEngineHint` |
| 109-121 | 导图参数：`renderDpi, stitchLongImage, stitchCols, stitchRows, dpiPresets, gridPresets` |
| 123-127 | `currentTargetExt()` |
| 128-190 | `batchMeta`（只读） |
| 191-489 | 函数：`resetPdfView, colLetters, selectedCellText, applyPreviewResult, refreshPreview, refreshPreviewNow, rebuildBatchTargets, previewBatchItem, loadInputFile, loadInputFiles, removeBatchItem, reserveUniqueOutputPath, computeBatchOutputPath, stripPathExt, applyOutputStem, updateOutputSuggestion, requestClearLoadedFile, clearLoadedFile, browseInput` |
| 151-189 | 2 个 `Connections`（`docService` 引擎可用性、语言） |
| 197-209 | 2 个 `Timer`（`previewCopyTimer`、`previewTimer`） |

### 6.2 子区块

| 行号 | 区块 | 职责 |
|---|---|---|
| 491-1265 | 左栏 `Item`（775 行） | 文档拖放 + 四种预览 |
| 495-521 | 空态 + `DropArea docDropArea` | 拖入文件 |
| 523-557 | 空态提示 `ColumnLayout` | 图标/文案/浏览 |
| 560-784 | PDF 页预览 `Item` | 缩放/平移/翻页 + 文本层 |
| 566-637 | 页面图像 `Item`（`pdfImg`） | `previewImageUrl` |
| 640-689 | 可选文本 `Flickable`（`pdfPageTextEdit`） | `previewPageText` |
| 691-782 | 翻页/缩放工具条 `RowLayout` | 页码、缩放、复制 |
| 787-1031 | 原生表格预览 `Rectangle` | Excel 风格网格 |
| 803-884 | 公式栏 `Rectangle`（`formulaEdit`） | 选中单元格内容 |
| 887-1029 | 二维网格 `Flickable`（`sheetHeaderRow`/`sheetVList`/`sheetRowItem`） | 虚拟化行 + 列头 |
| 1034-1129 | 纯文本/Markdown 预览 `Rectangle`（`docTextList`） | `previewChunks` 列表 + 复制按钮 |
| 1132-1153 | 高保真渲染提示 `Rectangle` | `renderHintLbl` |
| 1156-1197 | 二进制回退卡 `ColumnLayout` | 无原生预览时的提示 |
| 1200-1242 | 底部信息条 `Rectangle` | 文件名/大小 + 打开/定位/清空 |
| 1245-1263 | `BatchFileStrip` | 批量条 |
| 1267 | 竖分隔线 | |
| 1270-1702 | 右栏 `Rectangle`（433 行） | 转换检视器 |
| 1301-1395 | 目标格式卡 `ColumnLayout` | 主格式网格 + 折叠子格式 |
| 1364-1395 | 缺失引擎提示 | `missingEngineHint` + 「去设置」 |
| 1398-1561 | 图片导出选项 `ColumnLayout` | DPI/长图拼接/网格/输出扩展名 |
| 1567-1700 | 底部页脚 `Rectangle` | 输出路径/页码命名/开始按钮 |

### 6.3 目标组件划分（新目录 `qml/pages/documents/`）

| 新文件 | 来源行号 | 行数 | 职责 | 根类型 | 对外 API |
|---|---|---:|---|---|---|
| `DocPdfPreview.qml` | 560-784 | ~235 | PDF/Office 页图 + 文本层 + 翻页缩放 | `Item` | `required property var page` |
| `DocSheetPreview.qml` | 787-1031 | ~250 | Excel 风格网格 + 公式栏 | `Rectangle` | `required property var page` |
| `DocTextPreview.qml` | 1034-1129 | ~100 | 文本/Markdown 分块预览 + 复制 | `Rectangle` | `required property var page` |
| `DocRenderHint.qml` | 1132-1153 | ~26 | 高保真渲染提示 | `Rectangle` | `required property var page` |
| `DocBinaryCard.qml` | 1156-1197 | ~46 | 二进制回退卡 | `ColumnLayout` | `required property var page` |
| `DocMetadataBar.qml` | 1200-1242 | ~47 | 底部信息 + 操作 | `Rectangle` | `required property var page` |
| `DocEmptyState.qml` | 495-557 | ~66 | `DropArea` + 空态（DropArea 必须在左栏根上，见风险 §8-6） | `Item` | `required property var page` |
| `DocTargetFormatCard.qml` | 1301-1395 | ~100 | 目标格式选择 + 缺失引擎提示 | `ColumnLayout` | `required property var page` |
| `DocImageExportCard.qml` | 1398-1561 | ~170 | DPI/长图/网格 | `ColumnLayout` | `required property var page` |
| `DocExportFooter.qml` | 1570-1700 | ~136 | 输出路径 + 页码命名 + 开始 | `Rectangle` | `required property var page` |
| `DocPreviewApi.js` | 191-324 | ~150 | `resetPdfView/colLetters/selectedCellText/applyPreviewResult/refreshPreview*` | `.js` | `function f(page, …)` |
| `DocFiles.js` | 325-489 | ~180 | 载入/批量/命名/输出建议 | `.js` | 同上 |
| `DocumentsPage.qml`（收缩后） | — | ~300 | | `RowLayout` | 保持 §2.3/§2.4 |

**优势**：DocumentsPage 的所有子块**没有任何跨块 id 引用**（实测只有 `docsPage` 自身、`previewCopyTimer`、
`previewTimer` 三处跨块），所以这是 5 个页面里**最安全、最适合当第一个样板**的一个。

---

## 7. `qml/pages/CodeShotPage.qml`（1573 行）

### 7.1 顶部声明

| 行号 | 内容 |
|---|---|
| 1-5 | `import`（`../components`） |
| 7-8 | 根 `RowLayout { id: codeShotPage }` |
| 10-14 | `currentLanguageId, currentThemeId, currentFrameId, fontFamily` |
| 15-16 | `fallbackFontFamily`、`readonly property string resolvedFallbackFont`（`codeShot.resolvedFallbackFont(...)`） |
| 17-36 | `fontSize, padding, lineNumbers, highlight, pageMode, pageHeight, pageLines, wrapMode, maxLineWidth, highlightedHtml, widthText, heightText, aspectLocked, canvasDriver, windowTitle, openedFileName, statusText, statusOk, lastExportedPath` |
| 39-59 | `previewWarningText`（只读，含 `i18n.tr` 分段）+ `warningCopy(code)` |
| 61-99 | 模型：`languageModel, themeModel, frameModel, pageModeModel, activeTheme, sampleCode` |
| 101-363 | 函数：`indexOfId, idAt, intOrZero, buildOptions, currentTabSize, refreshHighlight, clampCanvasSide, setCanvasSize, setCanvasWidth, resetCanvasSize, syncCanvasFrom, refreshCanvasRatio, openCodePath, openCodeFile, openPreviewLightbox, closePreviewLightbox, requestPreview, renderPreviewNow, showStatus, exportPng, copyImage` |
| 364-390 | 3 个 `Timer`（`previewTimer, statusTimer, highlightTimer`）+ `Connections` |
| 392-395 | `FontMetrics editorMetrics`（被编辑器与页脚引用） |
| 1495-1511 | 2 个 `FontPicker`（`codeFontPicker`, `codeFallbackFontPicker`） |
| 1515-1571 | 灯箱 `Popup previewLightbox` |
| 1513 | `readonly property bool lightboxOpen: previewLightbox.opened` |

### 7.2 子区块

| 行号 | 区块 | 职责 |
|---|---|---|
| 398-611 | 左栏 `Item`（214 行） | 代码编辑器 |
| 402-454 | 头部 `ColumnLayout` | 打开文件/语言/主题/状态 |
| 456-609 | 编辑器卡 `Rectangle` | 行号槽 + 透明 `TextArea` + 富文本高亮层 |
| 469-524 | 标题行 `RowLayout`（`languageBox`/`tabSizeBox`） | 语言 + Tab 宽度 |
| 526-530 | 分隔线 | |
| 532-607 | `ScrollView editorScroll`（`editor` 543 / `highlightedCode` 572） | 输入 + 高亮 |
| 616-1491 | 右栏 `Rectangle`（876 行） | 预览 + 导出选项 |
| 626-745 | 预览头 `Item` | 标题 + `pageBadge` + 预览图 |
| 673-745 | 预览卡 `Rectangle`（`previewImage`） | `image://codeshot` + 点击开灯箱 |
| 748-781 | 状态/告警 `Label` | `statusText`、`previewWarningText` |
| 783-1430 | `ScrollView` → 选项 `ColumnLayout` | 10 个卡片 |
| 801-843 | 主题卡 | `themeBox` |
| 845-865 | 边框卡 | `frameBox` |
| 867-887 | 窗口标题 | `windowTitle` |
| 889-908 | 行号开关 | `lineNumbersSwitch` |
| 910-930 | 高亮开关 | `highlightSwitch` |
| 932-1016 | 分页卡 | `pageModeBox/pageHeightSpin/pageLinesSpin` |
| 1018-1038 | 软换行 | `wrapSwitch` |
| 1040-1070 | 最大行宽 | `maxLineWidthSpin` |
| 1072-1102 | 字体 | `fontSize`、`codeFontPicker` |
| 1105-1184 | CJK 回落字体 | `fallbackFontSwitch`、`codeFallbackFontPicker` |
| 1186-1220 | 字号 | `fontSizeSlider` |
| 1222-1256 | 内边距 | `paddingSlider` |
| 1258-1428 | 画布尺寸 | `aspectLockSwitch/widthField/heightField` + 快捷宽度 `Flow` |
| 1432-1489 | 底部导出页脚 `Rectangle` | 导出/复制/文件名 |
| 1495-1571 | FontPicker ×2 + 灯箱 | |

### 7.3 目标组件划分（新目录 `qml/pages/codeshot/`）

| 新文件 | 来源行号 | 行数 | 职责 | 根类型 | 对外 API |
|---|---|---:|---|---|---|
| `CodeShotEditorPane.qml` | 398-611 | ~220 | 头部 + 编辑器 + 高亮层 | `Item` | `required property var page`；`readonly property alias editor`、`readonly property alias languageBox`、`readonly property alias tabSizeBox`、`readonly property alias metrics: editorMetrics` |
| `CodeShotPreviewPane.qml` | 626-781 | ~160 | 预览头 + 预览卡 + 状态 | `Item` | `required property var page`；`readonly property alias image: previewImage` |
| `CodeShotEditorOptions.qml` | 801-1070 | ~280 | 主题/边框/标题/行号/高亮/分页/换行/行宽 | `ColumnLayout` | `required property var page`；导出 `themeBox/frameBox/pageModeBox/pageHeightSpin/pageLinesSpin/wrapSwitch/maxLineWidthSpin` |
| `CodeShotFontSection.qml` | 1072-1256 | ~190 | 字体 + CJK 回落 + 字号 + 内边距 | `ColumnLayout` | `required property var page`；导出 `fallbackFontSwitch` |
| `CodeShotCanvasSection.qml` | 1258-1428 | ~175 | 画布尺寸/锁定/快捷宽度 | `ColumnLayout` | `required property var page`；导出 `widthField/heightField/aspectLockSwitch` |
| `CodeShotExportFooter.qml` | 1432-1489 | ~62 | 导出/复制/文件名 | `Rectangle` | `required property var page` |
| `CodeShotLightbox.qml` | 1515-1571 | ~60 | 预览灯箱 | `Popup` | `required property var page`；`readonly property alias previewImage: …` |
| `CodeShotOptions.js` | 101-363 中纯计算部分（`indexOfId/idAt/intOrZero/buildOptions/clampCanvasSide/rotated…`） | ~180 | 选项拼装（**`buildOptions` 里没有 `i18n.tr`，可安全外移**） | `.js` | `function f(page, …)` |
| `CodeShotPage.qml`（收缩后） | — | ~230 | | `RowLayout` | 保持 §2.3/§2.4 |

**耦合提示**：`languageBox(481)/tabSizeBox(500)/editor(543)/themeBox(812)/frameBox(856)/pageModeBox(951)/
widthField(1324)/heightField(1360)/previewLightbox(1516)` 共 9 个 id 被页面逻辑引用
（`refreshHighlight`、`buildOptions`、`syncCanvasFrom`、`openPreviewLightbox`…），
全部用上面表格里的 alias 暴露；页面侧改 `editorPane.languageBox.currentIndex` 之类，共 ~20 处。
`tst_codeshot_ui.cpp` 直接 `findChild("codeEditor")`，alias 不影响 `findChild`（对象树没变）。

---

## 8. `qml/pages/SettingsPage.qml`（1198 行）

### 8.1 顶部声明

| 行号 | 内容 |
|---|---|
| 1-6 | `import`（`HwAccelLabels.js`、`../components`） |
| 7-9 | 根 `ScrollView { id: settingsPage; contentWidth: availableWidth; clip: true }` |
| 12-14 | `currentFFmpegPath`（测试探测属性）、`ffmpegValid`、`scannedPaths` |
| 16-23 | `accentColors` |
| 24-49 | `hwAccelOptions`（读 `ffmpeg.hwAccelModes()`，显式依赖 `i18n.locale`） |
| 50-56 | `resetCheckerColors()` |
| 57-118 | `applyFfmpegPath(path)`（会 `settings.set("ffmpeg/use-bundled","false")`） |
| 70-88 | `ColorPickerPopup themeColorPicker` / `checkerColorPicker` |
| 90-106 | `LinuxFFmpegWizardDialog linuxFFmpegWizard` |
| 108-117 | `FFmpegDownloadDialog ffmpegDownloadDialog` |
| 1195-1197 | `DocEngineWizardDialog docEngineWizard` |

### 8.2 子区块（10 张 Card，全部在 `ColumnLayout 119-1193` 内）

| 行号 | 区块 | 职责 | page 成员依赖 |
|---|---|---|---|
| 124-131 | 标题 `Label` | 「设置」 | — |
| 134-311 | 外观卡 `Card` | 主题模式 `Repeater`（浅/深/跟随）+ 强调色 `Repeater` + 语言 | `accentColors` |
| 314-413 | 棋盘色卡 `Card` | 亮/暗两对棋盘色 + 重置 | `resetCheckerColors()` |
| 416-570 | FFmpeg 引擎卡 `Card` | 路径 `ffmpegField` + 内置优先 + 下载/向导入口 + 扫描候选项 | `currentFFmpegPath/ffmpegValid/scannedPaths/applyFfmpegPath()` |
| 573-696 | 文档引擎卡 `Card` | LibreOffice/Pandoc/pywpsrpc 状态 + 重新检测 + 安装入口 | **无**（全靠 `docService`/`settings`） |
| 699-789 | 硬件加速卡 `Card` | 已探测硬编器 chips + 硬件 API `settingsHwBox` + VA-API 设备 `vaapiField` | `hwAccelOptions` |
| 792-869 | 任务历史卡 `Card` | 历史开关 + 覆盖命名 + 并行任务数 `concurrencyBox` | **无** |
| 872-939 | 拖放行为卡 `Card` | 替换/追加 + 清参数 + 确认 | **无** |
| 942-1040 | 序号命名卡 `Card` | `namePatternField/nameReplaceField` + 实时预览 | **无** |
| 1044-1139 | 多页序号卡 `Card` | `indexPatternField/indexReplaceField` + 预览 | **无** |
| 1142-1190 | 关于条 `Card` | 图标/版本/标语 | **无** |

### 8.3 目标组件划分（新目录 `qml/pages/settings/`）

| 新文件 | 来源行号 | 行数 | 职责 | 根类型 | 对外 API |
|---|---|---:|---|---|---|
| `SettingsAppearanceCard.qml` | 134-311 | ~185 | 主题模式 + 强调色 + 语言 | `Card` | `required property var accentColors`、`required property var themeColorPicker`、`signal colorPickRequested(color)` |
| `SettingsCheckerCard.qml` | 314-413 | ~105 | 棋盘色 | `Card` | `required property var picker`、`signal resetRequested()` |
| `SettingsFfmpegCard.qml` | 416-570 | ~160 | FFmpeg 路径 + 内置开关 + 下载/向导 | `Card` | `required property string currentPath`、`required property bool pathValid`、`required property var scannedPaths`、`signal pathChosen(string)`、`signal wizardRequested()`、`signal downloadRequested()` |
| `SettingsDocEngineCard.qml` | 573-696 | ~130 | 文档引擎状态 | `Card` | 无（`docService` context） |
| `SettingsHwAccelCard.qml` | 699-789 | ~95 | 硬编 + 硬件 API + VA-API | `Card` | `required property var hwAccelOptions` |
| `SettingsBehaviorCards.qml` | 792-939 | ~155 | 历史 + 并行 + 拖放行为 | `Card`×3 包在 `ColumnLayout` | 无 |
| `SettingsNamingCards.qml` | 942-1139 | ~205 | 两套命名规则 + 预览 | `ColumnLayout`（两张 `Card`） | 无 |
| `SettingsAboutCard.qml` | 1142-1190 | ~55 | 关于条 | `Card` | 无 |
| `SettingsPage.qml`（收缩后） | — | ~270 | | `ScrollView` | 保持 §2.3 |

**注意**：`ffmpegField(536)/settingsHwBox(756)/vaapiField(780)` 被页面函数 `applyFfmpegPath` 与
`LinuxFFmpegWizardDialog` 的 `onApplied` 处理器引用（共 6 处），
用 `ffmpegCard.pathField` 之类的 alias 暴露；`ColumnLayout` 的 `spacing: 12` 在使用点保持。

---

## 9. `qml/MainWindow.qml`（694 行）

### 9.1 结构

| 行号 | 内容 |
|---|---|
| 1-10 | `import`（`QtQuick.Controls`、`"pages"`、`components`…） |
| 11 | 根 `ApplicationWindow { id: mainWindow }`，`width: 1180; height: 730`（**测试断言**） |
| 11 | `property int currentTab: 0` |
| 13-19 | `selectTab(index)` |
| 20-23 | `dropBehavior() / dropClearParams() / dropConfirmClear()`（读 `settings`） |
| 24-76 | `routeDroppedFile(localPath)`（**扩展名路由：当前页优先 → 图片 > 代码 > 文档 > 媒体**） |
| 77-100 | `confirmThenLoad(kind, loadCallback)` |
| 101-179 | `routeDroppedFiles(paths)` |
| 180-204 | `openInConvert / openInPictures / openInDocuments / openInCodeShot` |
| 205-212 | `Connections`（`theme`/`i18n` 相关） |
| 237-526 | 主 `RowLayout` | 
| 242-451 | 侧边导航栏 `Rectangle`（210 行）：品牌头 255-300、导航 `Repeater` 303-376、主题快切 381-416、引擎状态页脚 419-449 |
| 453 | 竖分隔线 |
| 456-525 | 工作区 `Item`：6 个 `AnimatedTabContainer`（461-473/475-484/486-495/497-504/506-515/517-524），`active: mainWindow.currentTab === N` |
| 529-621 | 右上悬浮队列按钮 `Item queueTriggerBtn`（93 行）：阴影层 + 表面 + `queueBtnRow` + 鼠标/悬停处理 |
| 624-632 | `QueueFlyout queueFlyout`（`anchors` 由自身 Popup 定位） |
| 635-637 | `ConfirmDialog globalConfirm` |
| 640-654 | 全窗口 `DropArea globalDropArea` |
| 657-693 | 拖放提示遮罩 `Rectangle` |
| 230-235 | `palette.*` 主题映射（**不能动**，会影响所有子控件） |

### 9.2 目标拆分

| 新文件 | 来源行号 | 行数 | 职责 | 根类型 | 对外 API |
|---|---|---:|---|---|---|
| `qml/components/SidebarRail.qml` | 242-451 | ~215 | 品牌头 + 导航 + 主题快切 + 引擎状态 | `Rectangle` | `required property int currentTab`、`signal tabSelected(int)`、`required property string versionText`、`required property string engineStatusText`、`required property bool engineOk` |
| `qml/components/QueueTriggerButton.qml` | 529-621 | ~100 | 悬浮队列按钮（阴影 + 状态色 + 计数） | `Item` | `required property bool opened`、`required property bool running`、`required property real progress`、`signal activated()` |
| `qml/MainWindow.qml`（收缩后） | — | ~360 | | `ApplicationWindow` | 保持 `currentTab` / `routeDroppedFile` / 1180×730 |

**不能动**：`globalConfirm`、`globalDropArea`、`queueFlyout` 三个 id 仍必须定义在 `MainWindow.qml` 内
（`convertPage.confirmDialog: globalConfirm` 等 4 处绑定、`routeDroppedFiles` 的 DropArea 逻辑）。
`MainWindow` 里 `mainWindow` 的 6 个 `AnimatedTabContainer` 与 6 个页面实例保持原样（含页面 id）。

---

## 10. `qml/Wizard.qml`（735 行）

| 行号 | 内容 |
|---|---|
| 1-5 | `import`（`components/HwAccelLabels.js`、`components`） |
| 7-8 | 根 `ApplicationWindow { id: wizardWindow }` |
| 10-16 | `step, scannedPaths, selectedFFmpeg, ffmpegOk, mainWin, lastStep=5, stepCount, isWindows` |
| 18-48 | `accentColors` |
| 50-89 | `verifyCurrent / normalizeCandidatePath / isUsableCandidate / refreshCandidates / stepTitle` |
| 92-101 | `LinuxFFmpegWizardDialog linuxFFmpegWizard` |
| 103-111 | `FFmpegDownloadDialog ffmpegDownloadDialog` |
| 114-121 | `openDownloadDialog()` / `closeDownloadDialog()` |
| 122 | `readonly property alias downloadDialogVisible: ffmpegDownloadDialog.visible` |
| 124-137 | `finishWizard()`：`Qt.createComponent("qrc:/qml/MainWindow.qml")` + `createObject(null)` → **必须存进 `mainWin`** |
| 139-730 | `ColumnLayout`：头部 145-164、步骤指示器 168-240、内容 `Card` 243-671、页脚 674-729 |
| 250-276 | STEP0 欢迎与语言 |
| 279-340 | STEP1 主题（明暗 Tile + 主题色 Flow） |
| 343-504 | STEP2 FFmpeg 路径与扫描（含 `LinuxFFmpegWizardDialog` 打开入口、候选列表、双轨下载提示） |
| 507-574 | STEP3 文档转换引擎（`docService.detectEngines()`） |
| 577-656 | STEP4 硬件加速 |
| 659-670 | STEP5 完成 |
| 732-734 | `DocEngineWizardDialog wizardDocDialog` |

**目标拆分（新目录 `qml/wizard/`）**

| 新文件 | 来源行号 | 行数 | 根类型 | 对外 API |
|---|---|---:|---|---|
| `WizardStepIndicator.qml` | 168-240 | ~80 | `ColumnLayout` | `required property int step`、`required property int stepCount`、`required property var labels`（或直接 `required property var page`，本文件全文只读 `step/stepCount/stepTitle`） |
| `WizardWelcomeStep.qml` | 250-276 | ~32 | `ColumnLayout` | `required property var page` |
| `WizardThemeStep.qml` | 279-340 | ~68 | `ColumnLayout` | `required property var page`、`required property var accentColors` |
| `WizardFfmpegStep.qml` | 343-504 | ~170 | `ColumnLayout` | `required property var page`（`scannedPaths/selectedFFmpeg/ffmpegOk/refreshCandidates()/verifyCurrent()`） |
| `WizardDocsStep.qml` | 507-574 | ~75 | `ColumnLayout` | `required property var page` |
| `WizardHwStep.qml` | 577-656 | ~85 | `ColumnLayout` | `required property var page` |
| `WizardReadyStep.qml` | 659-670 | ~18 | `ColumnLayout` | 无 |
| `Wizard.qml`（收缩后） | — | ~310 | `ApplicationWindow` | 保持 `step/lastStep/stepCount/finishWizard()/mainWin` |

**注意**：每个 Step 的 `visible: wizardWindow.step === N` 与 `Layout.fillWidth/fillHeight` 留在组件实例上，
不搬进组件（保证 `Card` 的 `contentSpacing: 14` 与六个 Step 的互斥显示完全不变）。

---

## 11. `qml/components/LinuxFFmpegWizardDialog.qml`（907 行）

| 行号 | 内容 |
|---|---|
| 1-4 | `import`（`HwAccelLabels.js`） |
| 6-7 | 根 `Popup { id: wizardDialog }` |
| 9-16 | `step, lastStep=2, envInfo, selectedPath, selectedVaapiDevice, selectedHwApi, copiedTag, useChinaMirror` |
| 18 | `signal applied(string ffmpegPath)` |
| 30-79 | `openWizard(initialPath) / refreshEnv() / copyCommand(tag, cmd) / applyAndClose()` |
| 81-85 / 87-99 | `Timer`（`copiedTag` 复位）/ `Connections` |
| 122-906 | `ColumnLayout`：头部 127-167、`ScrollView` 170-858、页脚 861-905 |
| 181-352 | STEP0 环境诊断 `ColumnLayout` |
| 355-610 | STEP1 安装与路径设置 `ColumnLayout`（安装日志 `linuxInstallLogView` 511） |
| 613-856 | STEP2 Linux 硬件加速 `ColumnLayout` |

**目标拆分**

| 新文件 | 来源行号 | 行数 | 根类型 | 对外 API |
|---|---|---:|---|---|
| `qml/components/linuxffmpeg/LinuxFfmpegStepEnv.qml` | 181-352 | ~180 | `ColumnLayout` | `required property var page`（`envInfo` + `refreshEnv()`） |
| `qml/components/linuxffmpeg/LinuxFfmpegStepInstall.qml` | 355-610 | ~265 | `ColumnLayout` | `required property var page`（`selectedPath/copiedTag/useChinaMirror/copyCommand()/refreshEnv()`） |
| `qml/components/linuxffmpeg/LinuxFfmpegStepHw.qml` | 613-856 | ~250 | `ColumnLayout` | `required property var page`（`selectedHwApi/selectedVaapiDevice/selectedPath/copiedTag/copyCommand()/refreshEnv()`） |
| `LinuxFFmpegWizardDialog.qml`（收缩后） | — | ~130 | `Popup` | 保持 `step/applied` |

---

## 12. `qml/components/DocEngineWizardDialog.qml`（775 行）

| 行号 | 内容 |
|---|---|
| 5-6 | 根 `Popup { id: docWizard }` |
| 8-11 | `envInfo, copiedTag, useChinaMirror, mirrorApplicable` |
| 13-14 | `installStatusText, installStatusOk` |
| 26-40 | `openWizard() / copyCmd(tag, cmd)` |
| 41-63 | `Timer` + `Connections` |
| 86-774 | `ColumnLayout`：头部 91-149、`ScrollView` 151-681、日志 684-750、页脚 753-773 |
| 162-241 | Windows Office/WPS COM 卡 |
| 244-360 | Wine Office/WPS 卡（Linux） |
| 363-463 | Linux 原生 WPS 卡 |
| 466-571 | LibreOffice 卡 |
| 574-679 | Pandoc 卡 |
| 684-750 | 常驻安装日志（`Flickable`） |
| 753-773 | 页脚 |

**目标拆分**

| 新文件 | 来源行号 | 行数 | 根类型 | 对外 API |
|---|---|---:|---|---|
| `qml/components/docengine/DocEngineOfficeCards.qml` | 162-360 | ~205 | `ColumnLayout` | `required property var envInfo` |
| `qml/components/docengine/DocEngineNativeCards.qml` | 363-679 | ~320 | `ColumnLayout` | `required property var page`（`envInfo/copiedTag/useChinaMirror/copyCmd()`） |
| `DocEngineWizardDialog.qml`（收缩后） | — | ~215 | `Popup` | 保持 `installStatusText/installStatusOk/openWizard()` |

---

## 13. `qml/components/FFmpegDownloadDialog.qml`（653 行）

| 行号 | 内容 |
|---|---|
| 12-13 | 根 `Popup { id: dlg }` |
| 16-39 | `resultState, resultMessage, installedPath, displayLog, sourceId, busy, statusPercent, wingetProbed, wingetAvailableCache, wingetReady` |
| 24 | `signal installed(string path)` |
| 41-239 | `probeWinget / sourceLabel / sourceHint / backendBinarySources / binarySources / packageSources / platformSources / packageTrack / sourceEntry / isSourceSelectable / defaultSource / openDialog / startInstall / resolveInstalledPath` |
| 240-270 | `Connections` + `Timer`（日志节流） |
| 272-652 | `ColumnLayout`：标题 277-304、说明 306-337、包管理器轨道 340-418、二进制轨道 421-496、进度 499-522、结果横幅 525-567、日志 570-603、页脚 605-651 |

**目标拆分**

| 新文件 | 来源行号 | 行数 | 根类型 | 对外 API |
|---|---|---:|---|---|
| `qml/components/ffmpegdl/FFmpegSourceLists.qml` | 340-496 | ~165 | `ColumnLayout` | `required property var page`（`platformSources/sourceEntry()/isSourceSelectable()/openDialog()`）、`required property string sourceId` |
| `qml/components/ffmpegdl/FFmpegInstallProgress.qml` | 499-651 | ~160 | `ColumnLayout` | `required property var page`（`busy/statusPercent/resultState/resultMessage/displayLog/installedPath/startInstall()/close()`） |
| `FFmpegDownloadDialog.qml`（收缩后） | — | ~285 | `Popup` | 保持 `installed` 信号与 `resultState` |

---

## 14. `qml/components/QueueFlyout.qml`（575 行）

| 行号 | 内容 |
|---|---|
| 6-7 | 根 `Popup { id: flyout }` |
| 10-13 | `expandedLogIds`（测试探测属性）、`expandedErrorIds`、`confirmDialog` |
| 15-105 | `isLogExpanded / toggleLog / isErrorExpanded / toggleError / titleParts / …`（含 `rows` 派生模型） |
| 106-574 | `ColumnLayout`：头部 112-139、批量冲突条 141-205、空态 208-220、任务列表 `ScrollView` 223-573 |
| 235-571 | `Repeater` → 单任务行 delegate（~333 行）：标题/分类/进度/ETA/暂停/取消/重试/删除/日志/错误详情 |

**目标拆分**

| 新文件 | 来源行号 | 行数 | 根类型 | 对外 API |
|---|---|---:|---|---|
| `qml/components/queue/QueueTaskRow.qml` | 238-570 | ~340 | `ColumnLayout` | `required property var page`（`isLogExpanded()/toggleLog()/isErrorExpanded()/toggleError()/titleParts()/confirmDialog`）、`required property int taskId`、`required property var task`、`required property bool logExpanded`、`required property bool errorExpanded` |
| `QueueFlyout.qml`（收缩后） | — | ~235 | `Popup` | 保持 `expandedLogIds` / `open()` / `close()` |

**注意**：`tst_qml_smoke.cpp:1939-1946` 只调 `open()/close()` 并读 `opened`，
但 `queueFlyout_opens` 还会截图比对列表视觉，任务行 delegate 的 `AppProgressBar`/`PillButton` 层级不要改。

---

## 15. 拆分顺序（每步都能单独过 qmllint / 冒烟）

**总原则**

1. **一个 commit = 一个新文件 + `src/qml.qrc` 登记 + 使用点替换**：lint 的 `qrc` 检查是「全量 qml 必须登记」，
   先建文件后登记会让中间态必失败。
2. **先叶子后枝干**：先拆「没有任何子块依赖」的展示块，再拆「被别人引用」的容器块，最后动逻辑与状态。
3. **先 alias 后搬迁**：凡是逻辑区读写的控件，先在原块加 `readonly property alias` 并让逻辑改用它
   （此时行为完全等价、可单独验证），下一步再把整块搬走并改 alias 的所有者。这样任何一步出错都能定位。
4. **每步验证三件套**（实现阶段执行，本次不做）：
   ```bash
   python3 tools/lint/run_lint.py --qml --i18n --qrc --jobs 4
   QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"   # 期望 124
   tools/test/run_test.sh tst_qml_smoke && tools/test/run_test.sh tst_codeshot_ui
   ```
5. **严禁**同时跑编译 + ctest + 全量 lint（AGENTS.md 并发限制）。

### 15.1 页面顺序（按风险从低到高）

| 阶段 | 文件 | 理由 |
|---|---|---|
| P1 | `DocumentsPage.qml` | 零跨块 id，纯 `page` 门面；最适合当样板定规范 |
| P2 | `SettingsPage.qml` | 7/10 张卡零 API，全部 context property 驱动 |
| P3 | `CodeShotPage.qml` | 9 个 id 耦合，但每块都小、有专门测试 `tst_codeshot_ui` 兜底 |
| P4 | `LinuxFFmpegWizardDialog` / `DocEngineWizardDialog` / `FFmpegDownloadDialog` / `QueueFlyout` / `Wizard` / `MainWindow` | 互相独立，可并行；都有 `page` 门面兜底 |
| P5 | `PicturesPage.qml` | 4 个 id 耦合 + 大量几何断言（裁剪/画笔/抠图） |
| P6 | `ConvertPage.qml` | 49 个 id 耦合 + ~2360 行逻辑，必须最后做、分 8 步 |

### 15.2 P1 `DocumentsPage`（9 步）

| 步 | 动作 | 验收点 |
|---|---|---|
| 1 | 拆 `DocRenderHint`(1132-1153) + `DocBinaryCard`(1156-1197) + `DocMetadataBar`(1200-1242) | 三块零 page 依赖，实例化后 `visible`/边框/圆角与原块逐像素一致 |
| 2 | 拆 `DocTextPreview`(1034-1129) | `previewChunks/previewMode/previewText` 传入 |
| 3 | 拆 `DocPdfPreview`(560-784) | `pdfZoom/pdfPanX/pdfPanY/pdfPageIndex` 双向；翻页按钮仍能改 `previewPageIndex` |
| 4 | 拆 `DocSheetPreview`(787-1031) | `sheetSelRow/Col`、`formulaEdit` 可编辑性；虚拟化 ListView 行高不变 |
| 5 | 拆 `DocTargetFormatCard`(1301-1395) | 主格式/子格式折叠 + `openSettings()` 信号仍到 MainWindow |
| 6 | 拆 `DocImageExportCard`(1398-1561) | `renderDpi/stitchLongImage/stitchCols/stitchRows` |
| 7 | 拆 `DocExportFooter`(1570-1700) | `outputPath` 生成逻辑不变（`computeBatchOutputPath` 仍在页面） |
| 8 | 建 `DocPreviewApi.js` / `DocFiles.js`，页面留同名转发 | 转发签名与参数个数必须一致（测试按 arity 反射） |
| 9 | 页面收缩到 ~300 行 | `findPage("DocumentsPage","previewText")` 仍命中 |

### 15.3 P2 `SettingsPage`（7 步）

1. `SettingsAboutCard`(1142-1190) + `SettingsDocEngineCard`(573-696) + `SettingsBehaviorCards`(792-939)：零 API。
2. `SettingsNamingCards`(942-1139)：零 API，但注意 `namePatternField` 的「重置」逻辑写在卡内。
3. `SettingsCheckerCard`(314-413)：`resetCheckerColors()` 用信号回传。
4. `SettingsHwAccelCard`(699-789)：`hwAccelOptions` 传入；`settingsHwBox` alias 给 `LinuxFFmpegWizardDialog.onApplied`。
5. `SettingsAppearanceCard`(134-311)：`accentColors` 传入；主题/语言仍写 `settings.set(...)`。
6. `SettingsFfmpegCard`(416-570)：`ffmpegField` alias 给 `applyFfmpegPath()`。
7. 页面收缩；**检查第一个 `Flickable` 仍是设置页主滚动条**（测试 `settingsPage_showsQueueConcurrency` 取首个 Flickable）。

### 15.4 P3 `CodeShotPage`（8 步）

1. `CodeShotExportFooter`(1432-1489) + `CodeShotLightbox`(1515-1571)：先搬与逻辑无关的两块。
2. `CodeShotEditorOptions`(801-1070)：7 个控件 alias（主题/边框/分页/换行/行宽）。
3. `CodeShotFontSection`(1072-1256)：`fallbackFontSwitch` alias。
4. `CodeShotCanvasSection`(1258-1428)：`widthField/heightField/aspectLockSwitch` alias。
5. `CodeShotPreviewPane`(626-781)：`previewImage` alias。
6. `CodeShotEditorPane`(398-611)：`editor/languageBox/tabSizeBox/editorMetrics` alias。
7. `CodeShotOptions.js`（`buildOptions`/`clampCanvasSide`/`idAt` 等纯函数）+ 转发。
8. 页面收缩；跑 `tst_codeshot_ui` 全绿（它直接对 CodeShotPage 根做 12 项属性断言）。

### 15.5 P4 独立文件（可并行，每个 3~6 步）

- `LinuxFFmpegWizardDialog`：STEP0 → STEP1 → STEP2 → 收缩。
- `DocEngineWizardDialog`：Office 两卡 → Native 三卡 → 收缩。
- `FFmpegDownloadDialog`：进度/日志块 → 双轨列表块 → 收缩。
- `QueueFlyout`：任务行 delegate → 收缩（先只搬 delegate，`titleParts/toggleLog` 等函数留在 Popup 上，用 `page` 门面调）。
- `Wizard`：`WizardStepIndicator` → 6 个 Step → 收缩（**最后一步才碰 `finishWizard`**）。
- `MainWindow`：`SidebarRail` → `QueueTriggerButton` → 收缩（**`globalConfirm`/`globalDropArea`/页面实例不动**）。

### 15.6 P5 `PicturesPage`（9 步）

1. 叶子：`PicturesLoadWarning`(1742-1768)、`PicturesZoomToolbar`(1643-1675)、`PicturesCanvasBar`(1583-1640)、
   `PicturesMetadataBar`(1678-1739)、`PicturesCompareSplit`(1532-1580)。
2. `PicturesCheckerboard`(998-1048)、`PicturesPanZoomArea`(1051-1087)、`PicturesStrokeLayer`(1435-1472)、
   `PicturesBrushCursor`(1475-1528)。
3. `PicturesMattingRegionOverlay`(1358-1431)：**搬前先确认 `objectName` + `visible` 绑定整体搬入**。
4. `PicturesCropOverlay`(1196-1353)：**`cropFrameBox.rotation === cropAngle` 必须逐字保留**。
5. `PicturesImageStage`(1090-1193+1432)：导出 `viewportItem`/`previewItem`，页面 6 处逻辑改 `canvas.*`。
6. TAB0 五块（`PicturesFormatCard`/`PicturesFormatDetailCards`/`PicturesAlphaFillCard`/`PicturesIcoBuilder`/`PicturesBatchResize`）：
   `widthField/heightField` alias 放 `PicturesIcoBuilder`。
7. TAB1/TAB1b/TAB2/TAB3/TAB4 + `PicturesExportFooter`。
8. `PicturesViewMath.js` / `PicturesOptions.js` / `PicturesFiles.js` + 转发。
9. 页面收缩；跑 `tst_qml_smoke` 的 5 个 PicturesPage 用例（matting/crop/rotate/large/zoom）。

### 15.7 P6 `ConvertPage`（8 步，每步独立可回滚）

| 步 | 动作 | 关键别名/风险 |
|---|---|---|
| 1 | `ConvertStylePickers`(3169-3197)、`ConvertInfoStrip`(3305-3370)、`ConvertModeBar`(3199-3224)、`ConvertOutputPathFooter`(6649-6726)、`ConvertExportDock`(6731-6812) | 都只读 page 成员，无控件回写 |
| 2 | `ConvertVideoStage`(3420-3687) + `ConvertPreviewOverlays`(3709-3796) + `ConvertTransportBar`(3799-3910) + `ConvertPlayback`(3103-3167 & Timers) | 导出 `surface`/`seekSlider`/`volumeSlider`；`MediaPlayer.videoOutput` 改为 `playback.videoOutputItem` |
| 3 | `ConvertContainerPicker`(3994-4307) | 316 行，纯 page 成员 |
| 4 | 视频子 Tab 6 个 section（4317-4420 / 4423-4515 / 5296-5351 / 5354-5458 / 5460-5533 / 5535-5591）+ `ConvertParallelismCard`(5593-5745) + `ConvertFaststartRow`(5747-5802) | **本步同时建立 14 个 alias 的注册表**，页面逻辑改 `section.alias` |
| 5 | 字幕：`ConvertSubtitleSection` + `ConvertSubtitleTrackCard` + `ConvertSubtitleStyleEditor` + `ConvertEmbeddedSubtitlePopup` | `subtitleModeBox`/`subtitleTrackRepeater` alias；`inspectorScroll` 不动；`scrollSubtitleTrackIntoView` 仍以页面 `inspectorScroll` 为目标 |
| 6 | 其余子 Tab：Audio/Mix/Fx/Trim + Frames/Gif | 11 个控件 alias |
| 7 | 4 个 `.js` + 同名转发（~60 个函数） | 转发函数体 ≤2 行；**不许改签名/默认值** |
| 8 | 属性层 alias 化：`ConvertStateParams`(无 id 依赖) → `ConvertStateDerived`(依赖控件) → 页面 ≤400 | 最后一步；若不达标，先把 `ConvertStateParams` 再拆 2 个 `QtObject` |

---

## 16. 风险点清单

| # | 风险 | 触发场景 | 规避 |
|---|---|---|---|
| 1 | **组件命名撞 `findPage`** | `findPage` 用 `className().contains("ConvertPage")` + 探测属性。若新建 `ConvertPageState.qml` 并也带 `mediaInfo`，测试可能绑定到错误对象 | 子组件**一律不叫 `<页面名>*.qml`**（用 `ConvertModeBar` 这类前缀）；**不许在子组件上重复**`mediaInfo/formatModel/currentThemeId/previewText/expandedLogIds/currentFFmpegPath` 这些探测属性 |
| 2 | `Qt.createComponent("qrc:/qml/MainWindow.qml")` | `Wizard.finishWizard()`（`Wizard.qml:126-137`） | 路径/文件名/根类型不变；`mainWin` 属性保留（否则窗口被 GC） |
| 3 | `Loader` | 当前 **无**（`grep -rn "Loader"` 无命中） | 拆分过程不要引入 `Loader`/`createObject` 组装 UI（会改变对象创建时机与 `findChild` 顺序） |
| 4 | `Repeater` delegate 内嵌组件 | 字幕轨 `Repeater`(4650)、队列 `Repeater`(235)、容器 chips、ICO chips、导航 Repeater | delegate 搬到独立文件时，`required property var modelData` / `required property int index` 必须重新声明；`index`/`modelData` 是 delegate 上下文属性，组件内仍可用；`itemAt(0)` 仍返回该组件实例 |
| 5 | 跨组件 id 引用 | `parent.encodingVideo`（30+）、`parent.parent.isBatchDir`(`:6693`)、`parent.isBatchDir`(`:6659`)、`parent.animating` 类 | 组件化前先在原块内改成局部 property；**禁止** `parent.parent` 越界 |
| 6 | `DropArea` 覆盖整窗 | `MainWindow.globalDropArea`(640-654)、`docDropArea`(507)、图片页无 | DropArea 必须留在**窗口/页面根**层级；拆进子组件会改变 `anchors.fill` 目标，导致拖放失效 |
| 7 | context property 与 `globalConfirm` 混淆 | `globalConfirm` 是 MainWindow 的 **id**，不是 context property | 子组件里写 `page.confirmDialog`；不要试图直接引用 `globalConfirm` |
| 8 | `StackLayout`/索引绑定 | 当前**无** `StackLayout`/`TabBar`/`SwipeView`；用 `visible: inspectorTab===N` + `opacity` + `Behavior` | 保持「可见性在使用点」；`AnimatedTabContainer` 的 6 个 `active:` 与页面 `isActivePage` 不动 |
| 9 | `qml.qrc` 漏登记 | lint `qrc` 段（`run_lint.py:298-327`） | 新 `.qml` **和** 新 `.js` 都要登记；alias 路径为 `qml/pages/<page>/X.qml` |
| 10 | i18n 键/`i18n.locale` 依赖丢失 | 把 `(i18n.locale, i18n.tr("k"))` 简写成 `i18n.tr("k")`；动态键 `i18n.tr(modelData.titleKey)`、`i18n.tr("wizard.theme.mode."+theme.mode)`、`i18n.tr(batchMode ? "a" : "b")` 搬进 `.js` | 逐字复制；动态键留在 `.qml`；`.js` 内**零** `i18n.tr` |
| 11 | `property alias` 误用 | alias 与 id 同名 → 解析歧义；只读属性用非 `readonly` alias → qmllint 报错；alias 指向函数 | 语义化命名（`codecBox`/`modeIndex`/`volumeSlider`）；只读源用 `readonly property alias` |
| 12 | 布局层级变化 | 把 `Layout.fillWidth` 块包进 `Item`；把 `anchors.fill: parent` 块再包一层 | 组件根类型与被替换块相同；`Layout.*`/`Behavior` 留使用点 |
| 13 | 几何断言漂移 | `subtitleStyleEditor.mapToItem(inspectorScroll)`、`cropFrameBox.rotation`、`stageImgW/H`、`AppSlider(-60..20)` | 见 §2.5；每步跑 `tst_qml_smoke` |
| 14 | `ShaderEffect` 依赖 | `uTexelSize` 读 `videoStage.baseW/baseH`（`:3489/3512`） | 三个 readonly（`rawW/rawH/baseScale/baseW/baseH`）随舞台整体搬入 `ConvertVideoStage` |
| 15 | `MediaPlayer.videoOutput` 初始化 | `videoOutput: videoSurface` 跨组件后可能先为 null | 组件提供 `property Item videoOutputItem`，页面写 `videoOutput: playback.videoOutputItem`；`QML` 允许后置赋值，但首帧时序需冒烟（`:675` 首帧计时器） |
| 16 | 首帧/兼容代理时序 | `firstFrameTimer`/`compatFallbackTried`/`pendingFirstFrame` 分散在属性、`MediaPlayer` 与左栏 | 这些状态留在页面，只搬 `MediaPlayer`；`onMediaStatusChanged` 内对 `videoStage`/`videoViewport` 的引用改 alias |
| 17 | 测试「取第一个匹配」 | `settingsPage` 首个 `Flickable`、ConvertPage 首个 `-60..20` 的 `AppSlider`、首个 `class` 含 `AppComboBox` 且 model 长度 8 | 新组件不要引入同类控件在更早的树序；不要把 `volumeSlider` 复制一份 |
| 18 | 动态 `visible` 与 `opacity` 双驱动闪烁 | 新增组件时同时声明 `opacity: active?1:0` 与 `Behavior` | 复用现有「使用点绑定」模式 |
| 19 | 性能/实例数 | 每个页面已被 `AnimatedTabContainer` 常驻实例化，拆分不增加页面数；但 `.js` 调用多了参数传递 | 纯计算函数才外移；高频路径（`onPositionChanged` 每帧）不要跨 `.js` 多层转发 |
| 20 | `qmlformat` 解析失败 | 新文件语法错误只在 lint 时才暴露 | 每步先 `qmllint <file>` 单文件 |

---

## 17. 验收清单（拆分后逐项确认）

### 17.1 符号冻结（用 `grep` 对比，允许行号变化、不允许消失）

```bash
# 根对象属性/函数（把 §2.3/§2.4 的名单存成文件后逐项 grep）
grep -c 'objectName:' qml/pages/ConvertPage.qml qml/pages/PicturesPage.qml qml/pages/CodeShotPage.qml
# 现状基线：14 / 3 / 10（拆分后总数必须一致，位置可在子目录文件里）

grep -rn 'qrc:/qml/MainWindow.qml\|qrc:/qml/Wizard.qml' qml/            # 仍各 1 处
grep -rn 'createComponent' qml/                                          # 仍只有 Wizard.qml:126
grep -rn 'parent\.parent' qml/pages/ qml/components/                     # 目标：0 处新增越界
grep -rn 'i18n.tr' qml/**/*.js                                           # 目标：0 处
```

### 17.2 行为回归

- [ ] `tools/test/run_test.sh tst_qml_smoke` 全绿（35 个槽位：init/cleanup + 6 页导航 + ConvertPage 12 项 + PicturesPage 5 项 + DocumentsPage 4 项 + CodeShot 3 项 + 队列 + 向导）。
- [ ] `tools/test/run_test.sh tst_codeshot_ui` 全绿（12 项根属性 + `buildOptions` + 分页 badge）。
- [ ] `QT_QPA_PLATFORM=offscreen timeout 2s ./build/src/FFChan` → `EXIT=124`，无 QML 警告。
- [ ] `python3 tools/lint/run_lint.py --all --jobs 4` 全绿（qmllint/qmlformat/i18n/qrc）。
- [ ] 手工冒烟：6 页切换动画 460ms 无闪、拖放路由（代码/文档/图片/媒体）、字幕 3 态切换、
      裁剪框旋转 15°、抠图关/开、图片导出、代码截图分页导出、队列暂停/取消/重试、FFmpeg 下载向导双轨。

### 17.3 规模验收

```bash
find qml -name '*.qml' -newer /tmp/baseline.txt -print0 | xargs -0 wc -l | sort -n | tail -20
# 目标：无任何 .qml > 400 行（HomePage 211、BatchFileStrip 297 等既有小文件保持不动）
```

---

## 18. 附：不建议做的「省事」做法

1. **不要**把整块 UI 塞进一个 `Loader { sourceComponent: ... }` 以减少文件数 —— 会改变对象创建时机，
   `findChild`/`mapToItem`/首帧时序全部受影响。
2. **不要**为了少写 alias 而把 `page` 直接传给 `Window` 级对象或 `Popup` 的 `parent` —— `Popup` 是
   独立窗口，`page` 传进去没问题，但 `parent` 链会断。
3. **不要**把 `SubtitleColorField` 内联组件提成公共组件再在 `.qrc` 里登记 —— 它只服务字幕样式编辑器，
   跟着 `ConvertSubtitleStyleEditor.qml` 走最省事（内联组件在 QML 6 里不需要 qrc 单独登记）。
4. **不要**顺手「修正」`masterVolumeMuted: volumeSlider.value <= -59.5` 之类的阈值、或
   `applySubtitleSubDefaults()` 的 `max(12, min(mainSize-1, round(mainSize*0.8)))` 与
   `subtitleAutoSubMarginV() = main.marginV + main.fontSize + 2` 规则
   —— 测试精确断言副轨 `fontSize=19`、`marginV=46`（主轨 24/20）。
5. **不要**在拆分时统一格式化整份文件（`qmlformat -i`）—— 会产生巨量无关 diff，
   淹没真正的行为风险，且 `git blame` 全毁。
