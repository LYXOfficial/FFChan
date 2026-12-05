# 设置页、主题与配置真源

范围：`qml/pages/SettingsPage.qml` + `qml/pages/settings/`、`src/app/settings/`、`src/core/AppPaths.cpp`、`src/core/sysfetch/`、`ThemeManager`。
配置键与默认值的权威说明见 [`docs/CONFIG.md`](../CONFIG.md)。

## 便携配置路径（AppPaths）

- 自身文件统一带 `ffchan_` 前缀：`ffchan_config.yaml`、`ffchan_history.json`；旧版 `config.yaml` / `history.json` 会在首次启动时自动改名迁移。运行期设置只驻留内存（`SettingsStore`），YAML 是唯一持久化真源；不再生成或使用 `FFChan.ini` / `FFChan.conf`（旧副本仅在启动清理时被识别备份），也不写 `HKCU\Software\FFChan` 注册表副本。
- 目录解析顺序（`src/core/AppPaths.cpp`）：`FFCHAN_CONFIG_DIR` 环境变量 → `.AppImage` 所在目录 → 可执行文件目录 → `QStandardPaths::AppConfigLocation`；优先选择已存在配置文件的目录，其次选择第一个可写目录。
- AppImage 从任意工作目录启动时，配置读写都发生在 `.AppImage` 同目录；解压式便携包则发生在 `FFChan` 可执行文件同目录，因此「当前路径」始终是可预期的。

## 设置页（SettingsPage + settings/）

- 页面固定「分组 → 卡片 → 行」三级：**外观 / 引擎与硬件 / 任务与输出 / 系统集成**，末尾一条 About 条。新增设置项挂进现有分组，不要再往页面平铺新卡片。
- 统一原语都在 `qml/pages/settings/`：`SettingsSection`（分组标题 + 卡片列）、`SettingsCard`（标题 / 说明 / 状态 chip / 头部按钮 + 行）、`SettingsRow`（左标题+说明、右控件）、`SettingsStack`（标题在上、内容整行）、`SettingsChip`、`SettingsButton`、`SettingsDivider`、`SettingsPalette.js`（success/danger，别再写字面量绿/红）。
- 行分隔线由**每行自己的顶部分隔线**绘制，因此行可按平台/状态显隐而不留悬空横线；不要再引入 `last` 之类的尾部特例，也不要在卡片上另画尾部横线。
- 控件列宽：下拉框 / 输入框 `controlWidth: 220`，数字下拉 160，开关与按钮不设宽度（靠右缘自然对齐）。左右两列的拉伸只给标签列——嵌套 `RowLayout` 默认会抢拉伸，控件列必须显式 `Layout.fillWidth: false`。
- 卡片内边距统一 18（上下对称）、行间留白 12（由卡片 body 的 `spacing` 提供，行自身只留上方 12）、卡片间距 12、分组间距 28；不要在卡片里单独覆盖 `contentPadding`。状态色只用 `SettingsPalette.js`。
- 样张：`tools/settings-ui/samples/`；`tools/settings-ui/capture.sh` 可在私有 Xvfb 上重拍（浅色 / 深色 / 英文 / 960 窄窗）。

## 主题色与明暗识别

- 色板第一个圆点是**系统色**（`sysfetch.getSystemThemeColor()`），与预设色重复时会从预设里去重，避免出现两个勾；首次启动默认主题色取系统色，默认语言为 `zh_CN`。
- `main.cpp` 在创建 `QApplication` 前，若 `QT_QPA_PLATFORMTHEME` 为空，则 KDE 设为 `kde`，其余桌面设为 `xdgdesktopportal`，否则读到的是 Qt 默认蓝 `#308cc6`。
- Linux 取色顺序：`kdeglobals` 的 `AccentColor`（注意 QSettings 中 `[General]` 段的键不带 `General/` 前缀）→ `QPalette::Accent`（排除 Qt 默认蓝）→ GNOME `gsettings accent-color` → `~/.config/gtk-{4,3}.0/gtk.css` 的 `@define-color` → `Colors:Selection/BackgroundNormal` → `Highlight`。
- Windows 取色顺序：`QPalette::Accent` → `Explorer\Accent\AccentColorMenu`（`0xAABBGGRR`）→ `DWM\ColorizationColor`（`0xAARRGGBB`，仅旧系统）→ `Highlight`。
- 明暗识别：优先 `QStyleHints::colorScheme()`；未知时依次尝试 GNOME `color-scheme`、`GTK_THEME`、各 DE 的 `gtk-theme` gsettings、`gtk-*/settings.ini`，最后才按窗口背景亮度推断。
- 已保存的 `theme/color` 不会被系统色覆盖：调试系统色时需删除 `ffchan_config.yaml` 与 `~/.config/FFChan/`。
- `src/app/settings/SettingsYaml.cpp` 的 `loadYaml` / `saveYaml` 对键做了白名单（`SettingsStore` 只驻留内存），新增设置项必须同时在两处登记；键语义与默认值见 [`docs/CONFIG.md`](../CONFIG.md)。
- **硬件加速接口标签**：`ffmpeg.hwAccelModes()` 只提供稳定的 id；QML 用 `qml/components/HwAccelLabels.js` 映射到 `settings.hwApi.*` 文案（Wizard、LinuxFFmpegWizardDialog、SettingsPage 共用），不要在 C++ 里写死英文展示文案。

## 配置真源（CONFIG.md + app/settings）

- 配置只有一个持久化真源 `ffchan_config.yaml`；运行期只驻留内存（`SettingsStore`，`src/app/settings/SettingsStore.h`），每次修改用 `QSaveFile` 原子写回。**不要**再引入 `FFChan.ini` / `FFChan.conf` / 注册表设置副本。
- 键白名单在 `src/app/settings/SettingsYaml.cpp`（`loadYaml` / `saveYaml`），新增设置项必须同时在两处登记；键语义、默认值、损坏备份（`.bad-<ts>`）与旧格式迁移见 [`docs/CONFIG.md`](../CONFIG.md)。
- 服务层文案（C++ 里返回的消息）走 `src/core/Localization.{h,cpp}` + `translations/services_en.json`（中文是源语言，故无 zh 文件）；界面文案仍走 `en.json` / `zh_CN.json`，`tools/i18n_add.py` 只处理界面两份。
