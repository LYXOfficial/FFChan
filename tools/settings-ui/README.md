# 设置页 UI 统一（样本）

本目录保存「设置页 UI 组织统一」这次改动的**样张与重拍脚本**。产品规则写在根目录
[`AGENTS.md`](../../AGENTS.md) §4「设置页」。

## 1. 样张（`samples/`）

| 文件 | 说明 |
|---|---|
| `before-blueprint-light.png` | 改造前：卡片平铺、内边距/字号/分隔线/控件宽度各不相同 |
| `after-light.png` | 改造后：4 个分组 + 统一卡片骨架，中文浅色（整页 3450px） |
| `after-dark.png` | 改造后：深色主题 |
| `after-en-light.png` | 改造后：英文（长文案换行与省略） |
| `after-narrow-light.png` | 改造后：960px 最小窗口宽度 |
| `comparison.png` | 改造前 / 改造后 并排对比 |
| `detail-checker.png` | 透明背景格子：预览改成直角，避免格子与圆角互相打架 |
| `detail-hw.png` | 硬件加速：状态 chip 贴右缘（与 FFmpeg「就绪」一致） |
| `detail-card-padding.png` | 卡片上下留白对称：18px / 18px，行间 12+分隔线+12 |
| `preview-windows-context-menu.png` | **仅预览**：Linux 上强制显示「Windows 右键菜单」卡片的样子（正式构建在 Linux 仍整卡隐藏） |

## 2. 重新生成

截图跑在私有 Xvfb（默认 `:97`）上，使用临时 `FFCHAN_CONFIG_DIR`，不会读写用户配置，
也不会连真实桌面。`FFCHAN_GUI_BINARY` 可指定要截图的二进制（默认 `build/src/FFChan`）。

```bash
tools/settings-ui/capture.sh after 3450 light          # 中文浅色整页
tools/settings-ui/capture.sh after 2900 dark           # 深色
FFCHAN_CAPTURE_LANG=en tools/settings-ui/capture.sh after 2900 light   # 英文
FFCHAN_CAPTURE_WIDTH=960 tools/settings-ui/capture.sh after-narrow 1600 light
```

## 3. 统一后的结构

```
偏好设置
├─ 外观            SettingsAppearanceCard / SettingsCheckerCard
├─ 引擎与硬件      SettingsFfmpegCard / SettingsDocEngineCard / SettingsHwAccelCard
├─ 任务与输出      SettingsBehaviorCards / SettingsNamingCards
├─ 系统集成        SettingsResidentCards
└─ FFChan 版本条   SettingsAboutCard
```

卡片骨架（`SettingsCard`）：

```
[标题 14 DemiBold] [?]            [状态 chip] [头部按钮]
[说明 11 muted]
────────────────────────────────────────────────
[行：标题+说明 | 控件]                ← 每行自带顶部分隔线
```

- `SettingsRow`：左标题/说明，右控件；`controlWidth: 220`（数字下拉 160）。
- `SettingsStack`：标题在上、控件占满整行（模式卡片、色板、正则输入、chip 流）。
- `SettingsChip`：状态胶囊（ok / accent / danger / muted）。
- `SettingsButton`：设置页统一按钮尺寸（`PillButton` 5/11）。
- `SettingsPalette.js`：`success()` / `danger()`，跟随明暗主题。
- 行间 12px 由卡片 body 的 `spacing` 负责；卡片上下都只留 18px 内边距。

## 4. 校验

```bash
python3 tools/lint/run_lint.py --qml --i18n --qrc --size --jobs 4
QT_QPA_PLATFORM=offscreen timeout 3s ./build/src/FFChan   # 期望 EXIT=124，无 QML 告警
tools/test/build_tests.sh tst_core_utils && tools/test/run_test.sh tst_core_utils
```
