# FFChan 配置说明

> 这份文档说明 FFChan 的配置文件放在哪、里面有什么、怎么手动改，以及配置损坏或旧版本残留怎么找回。
> 只想了解软件怎么用，请看 [使用手册 MANUAL.md](./MANUAL.md)；想改代码，实现细节见 [docs/arch/settings.md](./docs/arch/settings.md)。

FFChan 只有一个可编辑的持久化配置真源：`ffchan_config.yaml`。程序运行期间设置只保存在内存里，每次修改立即原子写回该 YAML；不再产生 `FFChan.ini` / `FFChan.conf`，也不写注册表副本（旧版本留下的副本只在启动时识别并备份一次，见第四节）。

---

## 一、配置文件有哪些

### `ffchan_config.yaml`（唯一持久化配置）

- **可以手动编辑，但请在 FFChan 退出后修改**：程序每次改设置都会整个重写该文件，运行中手改可能被覆盖。
- **只认已知键**：未知键不会报错，但会在下一次保存时被丢弃。
- **不要删顶层 `app: FFChan`**：这是 FFChan 的归属标记，用来识别旧版 `config.yaml`，也是配置会被自动迁移的前提。
- **删除该文件 = 恢复出厂设置**：下一次启动会重新进入首次启动向导。
- **文件损坏会自动备份**：YAML 解析失败或根不是映射时，启动会把原文件改名为 `ffchan_config.yaml.bad-<yyyyMMdd-HHmmss>`，再生成一份默认配置，不会带着半截配置运行。

常见键段（手动改时按需查）：

| 键段 | 内容 |
|---|---|
| `theme` | `color`（主题强调色）、`mode`（明暗模式） |
| `language` | 界面语言 |
| `ffmpeg-path` / `ffmpeg` | FFmpeg 路径、`hwaccel`、`vaapi-device`、`user-choice` |
| `history.enabled` | 是否保存任务历史 |
| `queue.concurrency` | 音视频并行任务数（1–8） |
| `output.*` | 输出命名规则（`name-regex` / `name-replace`）与默认导出位置（`location`） |
| `doc.*` | 文档引擎与转换参数（见下） |
| `tray.*` / `widget.*` | 托盘、关闭到托盘、悬浮控件；macOS 的开机自启写入 `~/Library/LaunchAgents/com.ffchan.FFChan.plist` |
| `shell.context-menu` | 是否写入系统右键菜单（macOS 无此能力，忽略该键） |
| `shell.open-with` | 是否注册到系统「打开方式」；macOS 默认 `true`，关闭后启动约 2 秒移除 LaunchServices 登记 |
| `checker.*` | 透明背景棋盘格颜色 |
| `overwrite.warn` / `open.*` / `font.*` | 覆盖提醒、打开行为、字体 |

`output.location`：默认导出位置。留空 = 与源文件同目录；以 `/` 或 `~` 开头 = 绝对路径；其它值 = 源文件目录下的子目录（自动创建，拒绝 `..` 越界）。Windows 下 `C:\...` 这样的绝对路径也可以。设置页的「输出命名与位置」会把这个规则实时示例出来。

`doc` 段细分：

- `engine-priority`：`auto` / `office` / `linux-wps` / `wine-office` / `libreoffice` / `pandoc` / `native`。
- `conversion-timeout`：`0` 表示按文件大小自动缩放；其它值为每次引擎尝试的固定超时秒数，范围 0–3600，设置页以 30 秒为步进。
- 各引擎手动路径：`libreoffice-path` / `pandoc-path` / `wine-prefix` / `wine-bin` / `linux-wps-path`。

### `ffchan_history.json`（任务历史，默认关闭）

- 默认关闭（`history.enabled=false`），关闭时不读、不写。
- 开启后与 `ffchan_config.yaml` 放在同一目录；任务变化后约 400 ms 防抖保存，退出时再存一次，原子写入。
- 启动时读回历史；排队 / 运行中 / 暂停 / 冲突等未完成任务一律标记为「已中断」，不会自动重跑。
- **关闭开关不会删除历史文件**：只是停止继续读写，文件留在磁盘上；重新开启会读回已有历史并与当前会话任务合并。
- 历史条数与单条日志体积都有上限。

### 不会出现的文件

- 运行期不再生成或使用 `FFChan.ini`、`FFChan.conf`（旧文件只会在启动清理时被识别并备份，见第四节）。
- 不再向 `HKCU\Software\FFChan` 写入设置。Windows 上仍会**只读**系统注册表来识别强调色 / 明暗模式，这与 FFChan 自身配置无关。

---

## 二、配置目录在哪

按以下顺序选择（改代码时对应 `AppPaths::resolveDataDirectory()`）：

1. `FFCHAN_CONFIG_DIR` 环境变量（最高优先级；目录不存在会自动创建）；
2. `.AppImage` 所在目录（`APPIMAGE` 环境变量指向的文件旁边）；
3. `FFChan` 可执行文件所在目录；
4. 系统用户配置目录（Linux 通常是 `~/.config/FFChan/FFChan`，Windows 通常是 `%LOCALAPPDATA%\FFChan\FFChan`，macOS 通常是 `~/Library/Preferences/FFChan/FFChan`）。

候选目录内的取舍规则：

- 已存在 `ffchan_config.yaml` 的目录优先，且必须可写；
- 其次选择存在可识别旧版 `config.yaml` 的目录，并在启动时迁移为 `ffchan_config.yaml`；
- 否则选择第一个可写的候选目录；
- 全部不可写（例如安装到 `/usr/bin`）时回退到系统配置目录。

**当前工作目录（从哪个文件夹启动）不在候选中**：从任意文件夹启动 FFChan 都不会把配置写到那个文件夹里。

- AppImage 从任意工作目录启动时，配置读写发生在 `.AppImage` 同目录；
- 解压式便携包则发生在 `FFChan` 可执行文件同目录；
- 只读安装位置（系统包安装到 `/usr`）回退到用户配置目录。

`FFCHAN_CONFIG_DIR` 的相对路径是唯一与启动目录有关的情况：相对值会在启动时按当时的工作目录转成绝对路径并固定下来，之后进程再切换工作目录也不影响配置位置。需要完全可控时请直接给绝对路径。

---

## 三、手动修改配置

1. 完全退出 FFChan（包括托盘里的常驻进程）。
2. 用文本编辑器打开 `ffchan_config.yaml`，只改你知道含义的键。
3. 保存后重新启动。程序会按新值加载；不认识的键会被丢弃。

想恢复默认：直接删除 `ffchan_config.yaml`，下次启动会重新弹首次向导。只想恢复某一项：把对应键删掉，重启后该项回到默认值。

> 新增设置项属于开发工作：需要在 YAML 的加载与保存两处同时登记，详见 [docs/arch/settings.md](./docs/arch/settings.md)。普通用户不需要手动补键。

---

## 四、损坏、备份与旧格式清理

### 当前配置损坏

原文件会被改名为 `ffchan_config.yaml.bad-<yyyyMMdd-HHmmss>`，程序生成一份默认配置继续运行。

找回方法：退出 FFChan，打开 `.bad-*` 备份，把需要的内容对照写回 `ffchan_config.yaml`（或直接改名回 `ffchan_config.yaml`，但会丢掉损坏后新产生的设置）。

### 旧版 `config.yaml` / `history.json`

只有内容确实属于 FFChan（带 `app: FFChan` 标记或 FFChan 专属键）时，才会在同目录自动改名为 `ffchan_config.yaml` / `ffchan_history.json`；其他工具的 `config.yaml` 保持不动。

### 旧版 QSettings 文件

YAML 之前的版本用 QSettings 保存设置，启动时会清理这些冗余副本：

- Linux：`~/.config/FFChan/FFChan.conf`、`~/.config/FFChan/FFChan.ini`；
- Windows：`%APPDATA%\FFChan\FFChan.conf`、`%APPDATA%\FFChan\FFChan.ini`。

只有文件为空，或含 `[General]` 段及 FFChan 常用键（如 `ffmpeg-path` / `language`）时才会被认作旧设置；备份为 `<原文件名>.legacy-<yyyyMMdd-HHmmss>.bak` 后删除原文件（例如 `FFChan.ini.legacy-20261205-174500.bak`）。

找回旧 QSettings 值：

```bash
# Linux
ls -l ~/.config/FFChan/*.legacy-*.bak
```

```powershell
# Windows
Get-ChildItem "$env:APPDATA\FFChan\*.legacy-*.bak"
```

这些是旧 QSettings 格式，**不能直接改名成 YAML**。打开备份按 `[段]` / `键` 对照写入 `ffchan_config.yaml`（例如 `[General]` 下的 `ffmpeg-path` 对应顶层 `ffmpeg-path:`，`[theme]` 下的 `color` 对应 `theme:` 下的 `color:`）。

### 旧 Windows 注册表

`HKCU\Software\FFChan` 下的旧设置子组与键会在启动时逐项删除并 `sync()`（保留系统集成用的 `Shell`、`Capabilities` 与安装器语言记忆 `Installer`），**不会**自动导出备份。正常情况下不需要恢复：YAML 才是唯一真源，旧注册表值只是镜像。如需保留，请在旧版本上先执行：

```powershell
reg export HKCU\Software\FFChan ffchan-registry.bak
# 需要时
reg import ffchan-registry.bak
```

> 旧格式清理只在真实配置路径上执行；自动化测试使用临时路径，不会碰开发者的用户目录。

---

## 五、打包与便携包（发布者）

发布包内**不应**出现 `ffchan_config.yaml`、`ffchan_history.json`、`*.legacy-*.bak` 或 `*.bad-*`：

- Windows 打包脚本 `packaging/windows/package.ps1` 在 staging 开始时清理 `$DistDir` 下的这两个扁平文件，防止有人先在该目录运行过 `FFChan.exe` 后残留配置被带进 ZIP（否则用户首次启动会跳过向导、继承打包机路径）。这是防呆，不是打包内容。
- Linux `packaging/linux/build-appimage.sh` 每次都从空的 AppDir 重新部署，配置只会在运行 AppImage 时生成在 `.AppImage` 同目录，不会进入 AppImage；`--self-test` 成功后会删除自检生成的配置。

---

## 六、开发者参考

- 目录解析与旧格式清理：[`src/core/AppPaths.cpp`](src/core/AppPaths.cpp)
- 内存存储与读写：[`src/app/Settings.cpp`](src/app/Settings.cpp)
- YAML 键白名单与落盘：[`src/app/settings/SettingsYaml.cpp`](src/app/settings/SettingsYaml.cpp)
- 配置与设置页的设计约定：[docs/arch/settings.md](./docs/arch/settings.md)
