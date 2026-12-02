# FFChan QML / GUI 冒烟测试报告（task-3）

- 日期：2026-12-02 02:40（Asia/Shanghai）
- 仓库：`/media/Coding/FFChan`，HEAD `b22795a` + 工作树未提交改动（含他人并行编辑）
- 被测快照：`build-tests/`（Debug、ccache、Qt 6.12.1、GCC 16.2.1、Linux x86_64）
- 关键 QML 快照时间：`ConvertPage.qml` 01:05、`MainWindow.qml` 01:55、`QueueFlyout.qml` 02:03、`Wizard.qml` 01:44（用户改动，未触碰）
- 测试环境：无物理 GPU（OpenGL 走 llvmpipe）、无声卡（PulseAudio/PipeWire 不可用）
- X 隔离：所有 GUI 交互只使用自建 `Xvfb :97`，未使用 `:1`/Wayland；测试进程显式
  `DISPLAY=:97 QT_QPA_PLATFORM=xcb QT_FORCE_STDERR_LOGGING=1`，并清除
  `DBUS_SESSION_BUS_ADDRESS`、`WAYLAND_DISPLAY`、`XDG_CURRENT_DESKTOP`，设 `QT_QPA_PLATFORMTHEME=none`。

> 本次工作只写入 `tests/gui/tst_qml_smoke.cpp`、`tests/e2e/gui_screenshots.sh`、
> `.agents/findings-qml-gui.md`、`.agents/screenshots/`。没有修改 `src/`、`qml/`、
> `CMakeLists.txt`、`Makefile`、`.vscode`，也没有修改用户正在编辑的 `qml/Wizard.qml`。

---

## 1. 交付物

| 文件 | 说明 |
| --- | --- |
| [`tests/gui/tst_qml_smoke.cpp`](../tests/gui/tst_qml_smoke.cpp) | Qt Test + `QQmlApplicationEngine` 真实 QML 冒烟测试（12 个槽，含向导与极端参数） |
| [`tests/e2e/gui_screenshots.sh`](../tests/e2e/gui_screenshots.sh) | 自建 Xvfb + xdotool + import 的真实 GUI 截图/交互脚本（默认 software 后端，可 `FFCHAN_GUI_QUICK_BACKEND=opengl`） |
| `.agents/screenshots/` | 45 张证据截图：18 张 Xvfb 真实程序、20 张离屏冒烟（含 Wizard）、7 张 OpenGL 补充验证 |

### 冒烟测试覆盖的用例

1. `initTestCase`：用与 `src/app/Loader.cpp` 完全一致的上下文属性/图片 provider 加载
   `qrc:/qml/MainWindow.qml`：`i18n`、`sysfetch`、`settings`、`theme`、`ffmpeg`、
   `imageService`、`docService`、`taskQueue`、`appVersion`，以及 `imgpreview` 和
   QtAwesome 的 `fa` provider；并复刻 `settingChanged` → translator/theme/ffmpeg 的联动。
   工作目录切到临时目录，`initializeSettings()` + `QSettings::setPath()` 均隔离到临时目录。
2. `mainWindow_loadsWithoutQmlErrors`：窗口 1180×730，初始 tab=0，QML 告警为 0。
3. `tabs_allFiveNavigate`：0..4 五个 tab 逐一切换（Home/Convert/Pictures/Documents/Settings），
   每次截图并断言无新增 QML 告警。
4. `convertPage_loadsMediaFixture`：`requestLoadInputFile(sample_h264.mp4)` 后断言
   `mediaInfo.valid/hasVideo/hasAudio`、`duration≈4.0s`、`h264/aac`、640×360、
   `inputPath`、`validationError==""`、输出建议 `<stem>_out.mp4`、当前容器 `mp4`、
   `selectedVideoCodecId()=="libx264"`、`selectedAudioCodecId()=="aac"`、codec 列表非空、
   `currentArgs()` 非空且未真正入队/转码（`taskQueue.activeCount==0`）。
5. `picturesPage_loadsImageFixture`：加载 `sample_image.png` 后 `imageService.sourceWidth>0`、
   `lastSuccess==true`、`inputPath`/`outputPath` 正确、`isAnimated==false`。
6. `documentsPage_loadsMarkdownFixture`：加载 `sample.md` 后 `targetFormats` 非空、
   `previewText` 含 “FFChan Test Document”、`outputPath` 建议存在。
7. `themeAndLanguage_switchWithoutQmlErrors`：暗/亮/跟随系统、主题色 `#5c6bc0`、
   `en` ↔ `zh_CN` 往返切换，断言无 QML 告警。
8. `queueFlyout_opens`：打开/关闭右上角悬浮队列 Popup，断言 `opened` 状态与无告警。
9. `documentsPage_rightPanelClicksAndHitTest`：见 3.3，回归验证右侧面板真实鼠标命中。
10. `extremeParameters_doNotCrash`：见第 5 节。
11. `wizard_fiveStepFlow`：见第 6 节。
12. `cleanupTestCase`：汇总截图、把最后一个 checkpoint 之后的 QML 告警也计入失败。

---

## 2. 测试结果

### 2.1 官方入口

```bash
tools/test/build_tests.sh --target tst_qml_smoke
tools/test/run_test.sh tst_qml_smoke
```

结果（当前工作树）：

```
Totals: 11 passed, 1 failed, 0 skipped, 0 blacklisted, 27258ms
```

唯一失败是**真实 QML 缺陷 QML-01**（见 3.1）触发了“0 QML error”断言，不是链接或环境问题。
如果 CI 需要绿灯，需要先修 `ConvertPage.qml:195`，或在测试中对已知缺陷做显式豁免；本次按任务要求
“只记录不修 bug”，故意保留红色断言。

### 2.2 GUI 截图脚本

```bash
tests/e2e/gui_screenshots.sh
# 可选：OpenGL/llvmpipe 补充验证
FFCHAN_GUI_QUICK_BACKEND=opengl FFCHAN_GUI_SHOTS=/tmp/glshots tests/e2e/gui_screenshots.sh
```

结果：18 张截图，`EXIT=0`；全程无崩溃/无挂起；程序日志中除 QML-01 外无其他 QML 告警。
脚本启动前检查 `:97` 是否被占用，结束时 kill 应用与 Xvfb、删除临时目录；隔离的 `XDG_CONFIG_HOME`
与临时 `config.yaml` 保证不写仓库和用户配置。

---

## 3. 缺陷与告警

### 3.1 QML-01（真实缺陷，P2/中）：ConvertPage 的 `Shortcut` 使用非 Item 上下文

**告警原文（逐字）：**

```
qrc:/qml/pages/ConvertPage.qml:193:5: QML Shortcut: Window.window only supports types derived from Item
```

**涉及文件/行号：**

- `qml/pages/ConvertPage.qml:193` — `Shortcut { ... }`
- `qml/pages/ConvertPage.qml:195` — `enabled: ... && !(Window.activeFocusItem instanceof TextInput)`

**触发条件：** 媒体已加载、ConvertPage 为当前页时，`enabled` 绑定重新求值，`Shortcut`
本身是 `QtObject` 而非 `Item`，`Window.activeFocusItem` 在无效的 `Window.window` 上下文求解，
Qt 输出上述 warning。

**复现步骤：**

1. 启动程序 → 切到“音视频” → 通过“浏览”加载 `build-tests/test-fixtures/sample_h264.mp4`；
2. 或直接运行 `tools/test/run_test.sh tst_qml_smoke`（`convertPage_loadsMediaFixture` 必现）。

**影响与严重级别：**

- 每次加载媒体触发一次 QML 运行时告警；冒烟测试因“0 QML error”断言失败。
- `enabled` 绑定中的输入框保护失效：其意图是“焦点在 TextInput 时不抢 Space”，但该保护不生效；
  实测 Space 播放/暂停本身可用（OpenGL 下播放到 `00:01.5`，首帧见 `gui-gl-05`），未见崩溃。
- 级别 P2（真实缺陷、非阻塞）：需要在 `Item` 派生对象上取 `Window.activeFocusItem`，
  或显式判断 `Window.window` 是否为空；建议修复者处理，本次未改。

### 3.2 GUI-01（真实轻微缺陷，P3）：QueueFlyout 的“点击外部关闭”不生效

**位置：**

- `qml/components/QueueFlyout.qml:26` — `closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent`
- `qml/MainWindow.qml:440-443` — `QueueFlyout { ... parent: Overlay.overlay ... }`

**复现：**

1. 点击右上角“队列”按钮打开悬浮面板（`gui-11-queue-flyout.png`）；
2. 在窗口任意其他位置点击，例如 `(600,500)`（`gui-12-queue-after-outside-click.png`）；
3. 面板仍保持打开；再次点击右上角队列按钮才关闭（`gui-13-queue-flyout-closed.png`）。
   software 后端下两张图逐像素相同（`compare -metric AE = 0`）；OpenGL 下前后仅 35 个像素差异
   （悬停/抗锯齿），面板未关闭。

**原因：** `Popup` 的 parent 是覆盖整窗的 `Overlay.overlay`，点击“面板外部”仍发生在 parent 内部，
`CloseOnPressOutsideParent` 永远不会触发。

**影响：** 面板会一直遮挡右侧内容（尤其在 Convert/Settings 页右上区域），需再点按钮关闭；不影响功能，
级别 P3。未改代码。

### 3.3 GUI-02（非缺陷，自动化坐标误报）：DocumentsPage 右侧面板点击

**结论：** 右侧面板（目标格式、输出路径输入框、导出按钮）在真实鼠标下**可点击**，不是产品缺陷。
之前手工 xdotool 使用截图硬编码坐标 `(1110,221)`，因主题/字体度量导致内容下移约 40–70px，
实际点到了“目标格式”标签上方，因此误判。

**QML 冒烟测试内的固定复现（`smoke-08-documents-right-panel-clicks.png`）：**

1. 通过可视树找到 `PillButton("PNG")`，用 `mapToScene(中心)` 得到窗口坐标 `QPointF(903,252)`；
2. `childAt` 链：
   `QQuickRootItem > QQuickControl > QQuickContentItem > QQuickDropArea`；
   其中 `QQuickDropArea` 是 `qml/MainWindow.qml:454-456` 的全窗拖放区（z:100），
   但 `acceptedMouseButtons=0x0`，不参与鼠标点击；
3. `QTest::mousePress` 后 `QQuickWindow::mouseGrabberItem()` 返回 `QQuickMouseArea`
   （PillButton 内部 MouseArea），release 后 `docsPage.targetIndex` 由 0 变为 PNG 下标；
4. 输出路径输入框中心 `(978.5,658)` 的 press grabber 为 `AppTextField_QMLTYPE_*`，
   Ctrl+A + 键盘输入 后 `outputPath` 变为 `_ui_probe`。

因此该用例保留为**回归测试**（若未来全窗 Item 变成可接收鼠标，grabber 断言会失败）。
自动化请一律用 `mapToScene` 真实坐标，不要用截图坐标。

### 3.4 环境限制（非缺陷）：software 后端下 MultiEffect / VideoOutput

| 现象 | software 后端（ctest / 默认 GUI 脚本） | OpenGL（Xvfb + llvmpipe） |
| --- | --- | --- |
| 右上角悬浮队列按钮 | 完全不可见（只有可点击区域） | 正常显示药丸按钮 + 阴影（`gui-gl-00-home.png`） |
| 队列面板背景 | 背景面消失，只剩文字浮在页面上（`gui-11`） | 正常圆角卡片 + 阴影（`gui-gl-11`） |
| 视频预览 | 黑屏（`smoke-02`、`gui-05`） | 正常首帧（`gui-gl-05`），Space 可播放 |
| 原因 | `QQuickWindow` software 渲染不支持 `MultiEffect`/`VideoOutput` 的 RHI 绘制 | — |

`AGENTS.md` 已把“software 下 VideoOutput 黑屏”列为预期；本报告把“MultiEffect 不渲染”
也归为**环境限制**，但提示：若产品在无 GPU 环境回退到 software，右上角队列入口会不可见，
属于可考虑加固的降级体验，不是本次 QML 布局/绑定缺陷。

### 3.5 环境限制（非缺陷）：无音频设备 / 无真实 GPU

GUI/测试日志中的环境噪声：

```
Failed to open VDPAU backend libvdpau_nvidia.so: 无法打开共享目标文件: 没有那个文件或目录
qt.multimedia.pipewire.registry: Failed to connect to pipewire instance "主机已关闭"
PulseAudioService: pa_context_connect() failed
No audio device detected
```

- 实时混音试听、音频设备枚举未在本环境验证（无 PulseAudio 设备）。
- 硬编探测显示 `h264_vaapi`/`hevc_vaapi`（来自 ffmpeg 编码器探测），但本机无物理 GPU，
  未执行真实硬编转码；`ConvertPage` 的默认输出参数与探测 UI 正常。

### 3.6 工具链风险（已规避，非产品缺陷）：QFileDialog 走 portal 弹到真实桌面

并发改动后的 `src/main.cpp` 会在 Linux 设置 `QT_QPA_PLATFORMTHEME=xdgdesktopportal`；如果测试进程
继承了真实 `DBUS_SESSION_BUS_ADDRESS`，`QFileDialog` 会经 xdg-desktop-portal 在用户桌面弹出选择器。
`tests/e2e/gui_screenshots.sh` 已统一隔离（`env -u` 清 DBus/Wayland/XDG_CURRENT_DESKTOP、
`QT_QPA_PLATFORMTHEME=none`、`DISPLAY=:97`），重跑验证三个 Browse 对话框都作为 Xvfb 内的
Qt 内置窗口出现（xwininfo 可见 620×430 子窗口），并成功加载 media/image/markdown。
另外发现：Qt 内置 `QFileDialog` 忽略 `xdotool key --window ... Return` 合成事件，自动化需使用
XTEST（不带 `--window`）按键。

> 透明度说明：在加入 `QSettings::setPath` 隔离之前，早期测试运行可能在
> `~/.config/FFChan/FFChan.conf` 写入默认值（文件时间 02:31）。最新测试已用临时
> `QSettings` 路径 + 临时 cwd 完全隔离，后续运行不会写用户配置；没有删除该文件以免误删用户数据。

---

## 4. 手动 GUI 覆盖（Xvfb `:97` + xcb）

| 项目 | 操作 | 结果 | 证据 |
| --- | --- | --- | --- |
| 左侧 5 个导航 | 真实 xdotool 点击 | 全部切换成功 | `gui-00`…`gui-04` |
| 媒体加载 | Convert“浏览” → Qt 对话框 → sample_h264.mp4 | 元数据、时长、输出建议、命令预览正确；software 下画面黑屏（环境） | `gui-05`、`gui-gl-05` |
| 图片加载 | Pictures“浏览” → sample_image.png | 640×480 预览、格式/尺寸/输出路径正常 | `gui-06` |
| 文档加载 | Documents“浏览” → sample.md | 文本预览、目标格式、输出路径正常 | `gui-07` |
| 主题切换 | 设置页暗/亮卡片、右下角快速切换 | 即时生效 | `gui-08`、`gui-09` |
| 语言切换 | 设置页语言下拉 `Up/Return` | en ↔ zh_CN 生效，界面文字切换 | `gui-10` |
| 悬浮队列 | 右上角按钮打开/关闭；点击外部 | 打开/关闭正常；外部点击不关闭（GUI-01） | `gui-11`…`gui-13` |
| 最小窗口 | `xdotool windowsize 960x620` | 四个页面布局稳定；右侧检查器纵向可滚动（`PicturesPage.qml:1054` ScrollView），无重叠/裁切异常 | `gui-14`…`gui-17` |
| 稳定性 | 全部流程后进程存活 | 无崩溃、无卡死、无新增 QML 告警（除 QML-01） | 脚本 `EXIT=0` |

---

## 5. 极端参数 UI 容错（`extremeParameters_doNotCrash`，通过）

- 输出路径为空：`currentArgs()` 返回空列表，不生成非法命令。
- 裁剪范围 `startSec=-3600`、`endSec=1e12`：`effectiveDuration()` 仍返回正数，无崩溃。
- 自定义分辨率 0 / 负数 / `999999`：`resolvedTargetSize()` 与 `currentArgs()` 正常返回，无崩溃。
- 非法帧率 `abc` / `-1e9` / `1e12` / 空串：`resolvedFps()` 与 `currentArgs()` 均不崩溃。
- 裁剪越界（W/H `999999`、X/Y `-123`）：`currentArgs()` 正常构造参数。
- `studioMode` 0/1/2 快速切换、图片 `cropW=0`/`cropH=-1`/`cropX=-2`/`zoom=0`/`zoom=1e9`：
  `buildOptions()`/`resetViewToFit()` 均不崩溃。
- Documents 全部目标格式逐一设置并校验输出后缀；10 次快速切 tab、5 次快速开关队列、
  4 次快速切换明暗主题：窗口仍可见、引擎根对象存在。
- 截图：`smoke-09-extreme-parameters.png`。

---

## 6. Wizard 5 步冒烟（`wizard_fiveStepFlow`，通过）

使用第二个 `QQmlApplicationEngine` + 同一套上下文属性加载 `qrc:/qml/Wizard.qml`
（用户未提交改动文件，只读不写）：

- 初始 `step=0`、`lastStep=4`，窗口 520×520；
- 依次展示 step 0..4（欢迎/语言 → 主题 → FFmpeg 路径 → 硬件加速 → 完成），
  每步截图 `smoke-10-wizard-step0.png` … `smoke-10-wizard-step4.png`，全程无 QML 告警；
- 调用 `finishWizard()`：`mainWin` 在 8s 内变为非空，创建的 MainWindow 可见
  （`smoke-10-wizard-finished-mainwindow.png`），验证了 AGENTS.md 中“必须把
  `Qt.createComponent()` 创建的窗口保存到 `mainWin`”的防 GC 约束；
- 覆盖限制：硬件加速步骤的“下一步”按钮 `enabled: ffmpegOk` 只按属性推进，未通过真实点击验证
  禁用态；本环境 ffmpeg 可用，`ffmpegOk` 为 true。

---

## 7. 截图清单（`.agents/screenshots/`）

### 7.1 Xvfb 真实程序（software，18 张）

- `gui-00-home.png` 首页
- `gui-01-convert-empty.png` … `gui-04-settings.png` 五个页面
- `gui-05-convert-media.png` 媒体已加载（software 视频区域黑屏）
- `gui-06-pictures-image.png` 图片已加载
- `gui-07-documents-markdown.png` Markdown 已加载
- `gui-08-settings-dark.png` / `gui-09-settings-light.png` 暗/亮主题
- `gui-10-settings-language.png` 语言切到 English
- `gui-11-queue-flyout.png` 队列面板打开
- `gui-12-queue-after-outside-click.png` 点击外部后仍打开（GUI-01）
- `gui-13-queue-flyout-closed.png` 再次点按钮后关闭
- `gui-14-min-settings.png` … `gui-17-min-documents.png` 960×620 最小窗口

### 7.2 离屏冒烟（offscreen + software，20 张）

- `smoke-00-home-initial.png`
- `smoke-01-tab0-home.png` … `smoke-01-tab4-settings.png`
- `smoke-02-convert-media-loaded.png`（software 黑屏，环境限制）
- `smoke-03-pictures-image-loaded.png`
- `smoke-04-documents-loaded.png`
- `smoke-05-settings-dark.png` / `smoke-06-settings-after-switch.png`
- `smoke-07-queue-flyout-open.png`（software 下背景缺失，环境限制）
- `smoke-08-documents-right-panel-clicks.png`（GUI-02 回归证据）
- `smoke-09-extreme-parameters.png`
- `smoke-10-wizard-step0.png` … `smoke-10-wizard-step4.png`
- `smoke-10-wizard-finished-mainwindow.png`

### 7.3 OpenGL / llvmpipe 补充验证（7 张）

- `gui-gl-00-home.png`：队列按钮正常（有阴影）
- `gui-gl-05-convert-media.png`：视频首帧正常
- `gui-gl-08-settings-dark.png`
- `gui-gl-11-queue-flyout.png` / `gui-gl-12-queue-after-outside-click.png`（GUI-01 复现）
- `gui-gl-16-min-pictures.png` / `gui-gl-17-min-documents.png`

---

## 8. 复现命令

```bash
# 1) 编译并运行 QML 冒烟（预期 11 passed / 1 failed，失败项即 QML-01）
tools/test/build_tests.sh --target tst_qml_smoke
QT_FORCE_STDERR_LOGGING=1 tools/test/run_test.sh tst_qml_smoke

# 2) 真实 GUI 截图（自建 Xvfb :97，自动隔离 DBus/Wayland/portal）
tests/e2e/gui_screenshots.sh

# 3) OpenGL 补充验证（验证 MultiEffect/视频不是产品缺陷）
FFCHAN_GUI_QUICK_BACKEND=opengl FFCHAN_GUI_SHOTS=/tmp/glshots \
  tests/e2e/gui_screenshots.sh
```

环境固定项：ctest 使用 `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
QT_FORCE_STDERR_LOGGING=1`；GUI 脚本使用 `DISPLAY=:97 QT_QPA_PLATFORM=xcb
QT_QPA_PLATFORMTHEME=none QT_FORCE_STDERR_LOGGING=1` 并 `unset DBUS_SESSION_BUS_ADDRESS
WAYLAND_DISPLAY XDG_CURRENT_DESKTOP`。

---

## 9. 结论

1. **1 个真实 QML 运行时缺陷**：ConvertPage `Shortcut` 的 `Window.activeFocusItem` 上下文错误
   （QML-01，P2），导致冒烟测试唯一失败；
2. **1 个真实轻微 UX 缺陷**：QueueFlyout 点击外部不关闭（GUI-01，P3）；
3. **DocumentsPage 右侧无法点击为误报**（GUI-02，自动化坐标问题），已改为真实 scene 坐标点击的回归测试；
4. 其余观察到的问题均可归类为**无 GPU / 无声卡 / software 后端 / xdg-desktop-portal** 的环境限制；
5. Wizard 5 步流程、极端参数容错、5 页导航、三工作台加载、主题/语言切换均通过，无崩溃。
