# 设置页、主题与配置真源（settings）

> **职责**：设置页的视觉与交互规范、主题色 / 明暗识别、便携配置路径，以及「YAML 是唯一持久化真源」的读写约定。
> **什么时候读**：加设置项、改主题取色、调整设置页布局，或排查配置读不到 / 写不回。
> **代码入口**：`qml/pages/SettingsPage.qml` + `qml/pages/settings/`、`src/app/settings/`、`src/core/AppPaths.cpp`、`src/core/sysfetch/SystemAppearance.cpp`、`src/core/ThemeManager.cpp`。
> **权威说明**：配置键、默认值与迁移规则见 [CONFIG.md](../../CONFIG.md)。

## 1. 它在整体里的位置

设置页只是 UI，真正状态在内存 `SettingsStore` 与磁盘 `ffchan_config.yaml`。启动链路：`AppPaths` 解析目录 → `initializeSettings()` 读 YAML 进 `SettingsStore` → `SettingsBridge` 暴露 `get()` / `set()` 给 QML；每次 `set()` 规范化后原子写回。

- 上游：设置页控件、托盘 / 悬浮控件卡片、向导。
- 下游：`Loader.cpp` 把 `settingChanged` 分发给语言、主题、FFmpeg、队列并发、历史开关；`AppShell` 自己监听托盘 / 悬浮控件键。
- 主题色另有来源：`Sysfetch::getSystemThemeColor()` 读系统强调色，`ThemeManager` 生成语义色 token。

最小数据流：

1. QML `settings.get(key, default)` → 内存 `SettingsStore`。
2. QML `settings.set(key, value)` → 规范化 → 更新内存 → `QSaveFile` 原子写 YAML → 发 `settingChanged`。
3. 启动时有文件 → 读 YAML；没有 → 进首次向导；损坏 → 备份 `.bad-<ts>` 后重建。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 设置页骨架 / 分组 | `qml/pages/SettingsPage.qml` |
| 统一原语与卡片 | `qml/pages/settings/Settings{Section,Card,Row,Stack,Chip,Button,Divider}.qml` |
| 状态色 | `qml/pages/settings/SettingsPalette.js` |
| 主题色 / 明暗模式 | `src/core/ThemeManager.cpp`、`src/core/sysfetch/SystemAppearance.cpp` |
| 配置路径 / 实例锁目录 | `src/core/AppPaths.cpp` |
| YAML 读写与白名单 | `src/app/settings/SettingsYaml.cpp` |
| 运行期内存存储 | `src/app/settings/SettingsStore.h` |
| 服务层文案 | `src/core/Localization.{h,cpp}`、`translations/services_en.json` |

## 3. 关键设计

### 3.1 便携配置路径（AppPaths）

- 自身文件统一带 `ffchan_` 前缀：`ffchan_config.yaml`、`ffchan_history.json`；旧版 `config.yaml` / `history.json` 会在首次启动时自动改名迁移。
- 运行期设置只驻留内存（`SettingsStore`），YAML 是唯一持久化真源；不再生成或使用 `FFChan.ini` / `FFChan.conf`（旧副本仅在启动清理时被识别备份），也不写 `HKCU\Software\FFChan` 注册表副本。
- 目录解析：`FFCHAN_CONFIG_DIR` 环境变量 → `.AppImage` 所在目录 → 可执行文件目录 → `QStandardPaths::AppConfigLocation`。
- 选择规则：优先选已有配置文件且可写的目录；其次是可迁移的旧 `config.yaml`；再次是第一个可写目录；只读安装（如 `/usr/bin` 或 Windows `Program Files`）才落到用户配置目录。可写性检测必须用真实临时文件创建（`QTemporaryFile`）以及对既有配置文件的替换权限校验，不能只靠 `QFileInfo::isWritable()`（Qt 在 Windows 上默认不查 NTFS ACL，会对 `Program Files` 误报可写）；NSIS 完成页也通过 `explorer.exe` 降权拉起主程序，避免首次以管理员身份把配置写进安装目录。
- AppImage 从任意工作目录启动，配置读写都发生在 `.AppImage` 同目录；解压式便携包则发生在 `FFChan` 可执行文件同目录，因此「当前路径」始终可预期。

### 3.2 设置页结构

- 页面固定「分组 → 卡片 → 行」三级：**外观 / 引擎与硬件 / 任务与输出 / 系统集成**，末尾一条 About 条。
- 新增设置项挂进现有分组，不要再往页面平铺新卡片。
- 统一原语都在 `qml/pages/settings/`，优先组合：
  - 结构：`SettingsSection`（分组标题 + 卡片列）、`SettingsCard`（标题 / 说明 / 状态 chip / 头部按钮 + 行）、`SettingsRow`（左标题 + 说明、右控件）、`SettingsStack`（标题在上、内容整行）。
  - 控件与颜色：`SettingsChip`、`SettingsButton`、`SettingsDivider`、`SettingsPalette.js`（success / danger，别再写字面量绿 / 红）。
- 行分隔线由**每行自己的顶部分隔线**绘制，所以行可按平台 / 状态显隐而不留悬空横线；不要再引入 `last` 之类的尾部特例，也不要在卡片上另画尾部横线。

### 3.3 设置页尺寸与对齐

- 控件列宽：下拉框 / 输入框 `controlWidth: 220`，数字下拉 160，开关与按钮不设宽度（靠右缘自然对齐）。
- 左右两列的拉伸只给标签列——嵌套 `RowLayout` 默认会抢拉伸，控件列必须显式 `Layout.fillWidth: false`。
- 卡片内边距统一 18（上下对称）；行间留白 12（由卡片 body 的 `spacing` 提供，行自身只留上方 12）；卡片间距 12；分组间距 28。
- 不要在卡片里单独覆盖 `contentPadding`；状态色只用 `SettingsPalette.js`。
- 样张：`tools/settings-ui/samples/`；`tools/settings-ui/capture.sh` 可在私有 Xvfb 上重拍（浅色 / 深色 / 英文 / 960 窄窗）。

### 3.4 主题色与明暗识别

- 色板第一个圆点是**系统色**（`sysfetch.getSystemThemeColor()`），与预设色重复时会从预设里去重，避免出现两个勾；首次启动默认主题色取系统色，默认语言为 `zh_CN`。
- `main.cpp` 在创建 `QApplication` 前，若 `QT_QPA_PLATFORMTHEME` 为空，则 KDE 设为 `kde`，其余桌面设为 `xdgdesktopportal`，否则读到的是 Qt 默认蓝 `#308cc6`。
- Linux 取色顺序：
  1. `kdeglobals` 的 `AccentColor`（注意 QSettings 中 `[General]` 段的键不带 `General/` 前缀）；
  2. `QPalette::Accent`（排除 Qt 默认蓝）；
  3. GNOME `gsettings accent-color`；
  4. `~/.config/gtk-{4,3}.0/gtk.css` 的 `@define-color`；
  5. `Colors:Selection/BackgroundNormal`；
  6. `Highlight`。
- 启动时 `Sysfetch::captureInitialSystemAppearance()` 必须在 `ThemeManager::applyPalette()` 调用 `QGuiApplication::setPalette()` 之前快照一次未覆盖的系统 `QPalette::Accent` / `Highlight`，避免设置页后续读取系统色时读回软件自己写进去的当前主题色。
- Windows 取色顺序：优先直读注册表 `Explorer\Accent\AccentColorMenu`（`0xAABBGGRR`）→ `DWM\AccentColor`（`0xAABBGGRR`）→ `DWM\ColorizationColor`（`0xAARRGGBB`，仅旧系统）→ 启动快照的 `QPalette::Accent` / `Highlight`。
- `FaIcon.qml` 通过 `FaIconRegistry`（`faIcons`）直接以 GPU 距离场 `Text` 渲染 FontAwesome 字形，切明暗模式或主题色时只改 GPU uniform，避免经 `image://fa/` 在主线程同步重绘上百张 `QPixmap` 导致卡顿。
- 明暗识别：优先 `QStyleHints::colorScheme()`；未知时依次尝试：
  1. GNOME `color-scheme`；
  2. `GTK_THEME`；
  3. 各 DE 的 `gtk-theme` gsettings；
  4. `gtk-*/settings.ini`；
  5. 最后才按窗口背景亮度推断。
- 已保存的 `theme/color` 不会被系统色覆盖：调试系统色时需删除 `ffchan_config.yaml` 与 `~/.config/FFChan/`。

### 3.5 配置真源

- 配置只有一个持久化真源 `ffchan_config.yaml`；运行期只驻留内存（`SettingsStore`，`src/app/settings/SettingsStore.h`），每次修改用 `QSaveFile` 原子写回。
- **不要**再引入 `FFChan.ini` / `FFChan.conf` / 注册表设置副本。
- 键白名单在 `src/app/settings/SettingsYaml.cpp`（`loadYaml` / `saveYaml`），新增设置项必须同时在两处登记。
- 键语义、默认值、损坏备份（`.bad-<ts>`）与旧格式迁移见 [CONFIG.md](../../CONFIG.md)。

### 3.6 文案与硬件加速标签

- 服务层文案（C++ 里返回的消息）走 `src/core/Localization.{h,cpp}` + `translations/services_en.json`（中文是源语言，故无 zh 文件）。
- 界面文案仍走 `en.json` / `zh_CN.json`，`tools/i18n_add.py` 只处理界面两份。
- `ffmpeg.hwAccelModes()` 只提供稳定的 id；QML 用 `qml/components/HwAccelLabels.js` 映射到 `settings.hwApi.*` 文案（Wizard、LinuxFFmpegWizardDialog、SettingsPage 共用），不要在 C++ 里写死英文展示文案。

## 4. 硬性规则（违反会坏）

- **新增键必须同时登记 `loadYaml` 和 `saveYaml`**：只登记一处会导致重启后丢值，或写出去读不回。
- **不要再引入 ini / conf / 注册表副本**：多真源会互相覆盖，用户改一个地方另一个地方不生效。
- **行分隔线只能由行自己画**：在卡片上补尾部横线，行一隐藏就留下悬空线。
- **控件列必须 `Layout.fillWidth: false`**：嵌套布局默认抢拉伸，下拉框会被拉成整行宽。
- **状态色只用 `SettingsPalette.js`**：字面量绿 / 红在深色主题下对比度不足。
- **不要在卡片里覆盖 `contentPadding`**：18 px 是跨卡片统一基线，改一个卡片会让整页节奏乱。
- **系统色调试前先删配置**：`theme/color` 已保存时系统色永远不会覆盖它，会误判「取色失效」。
- **`QT_QPA_PLATFORMTHEME` 不能留空**：留空时 Qt 读默认蓝 `#308cc6`，看起来像取色失败。
- **C++ 不写死硬件加速展示文案**：QML 侧 `HwAccelLabels.js` 是唯一映射点，写死会导致切换语言后不刷新。

## 5. 常见改动怎么做

1. **加一个设置项**：在对应 `Settings*Card.qml` 加 `SettingsRow` → 选合适 `controlWidth` → `settings.set()` / `settings.get()` → `SettingsYaml.cpp` 的加载与保存两处登记 → 需要实时生效就在 `Loader.cpp` 分发 `settingChanged`。
2. **改主题取色**：`SystemAppearance.cpp` 的对应平台分支 → 保持顺序与 `#308cc6` 排除 → 删配置在 KDE / GNOME / Windows 各看一次。
3. **加设置页原语**：优先组合现有 `SettingsSection` / `SettingsCard` / `SettingsRow`；确实不够再在 `qml/pages/settings/` 新增，并同步 `capture.sh` 样张。
4. **改服务层文案**：`Localization.cpp` 的中文源文本 + `translations/services_en.json` 英文；界面文案仍走两份 JSON。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟（隔离环境）：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"`，期望 `EXIT=124`。
- 设置页样张：`tools/settings-ui/capture.sh` 重拍浅色 / 深色 / 英文 / 960 窄窗，和 `tools/settings-ui/samples/` 对比。
- 配置：改一项后重启确认值保留；手动写坏 YAML 确认生成 `.bad-<ts>` 且能重建；换 `FFCHAN_CONFIG_DIR` 确认便携目录生效。
- 主题：在 KDE / GNOME / Windows 各看一次系统色与明暗切换；确认已保存色不被系统色覆盖。
